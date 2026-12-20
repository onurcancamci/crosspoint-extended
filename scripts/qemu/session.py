#!/usr/bin/env python3
"""Per-session QEMU daemon for the CrossPoint X4 Pro harness."""
import argparse
import base64
import errno
import json
import os
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
import zlib
from collections import deque
from datetime import datetime, timezone
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import sd_image  # noqa: E402

PANEL_W = 480
PANEL_H = 800
PHYS_W = 800
PHYS_H = 480
GRAY_BYTES = PHYS_W * PHYS_H


def _write_png(path: Path, width: int, height: int, rows: bytes) -> None:
    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(rows, 6))
    png += chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def gray_to_portrait_png(gray: bytes, out: Path) -> None:
    if len(gray) != GRAY_BYTES:
        raise RuntimeError(f"unexpected panel dump length {len(gray)}")
    rows = bytearray()
    for y in range(PANEL_H):
        rows.append(0)  # filter type none
        # Logical portrait (x,y) -> panel (phyX=y, phyY=479-x)
        # physical dump row index = phyY, column = phyX
        start = y
        # Build row by sampling strided gray bytes; 480 pixels per row.
        row = bytearray(PANEL_W)
        for x in range(PANEL_W):
            row[x] = gray[(PHYS_H - 1 - x) * PHYS_W + y]
        rows.extend(row)
    _write_png(out, PANEL_W, PANEL_H, bytes(rows))


def find_qemu() -> tuple[str, str]:
    env_bin = os.environ.get("CROSSPOINT_QEMU_BIN")
    candidates = []
    if env_bin:
        candidates.append(Path(env_bin))
    candidates.append(REPO_ROOT / ".cache" / "qemu" / "current" / "bin" / "qemu-system-xtensa")
    which = shutil.which("qemu-system-xtensa")
    if which:
        candidates.append(Path(which))
    for c in candidates:
        if c.is_file() and os.access(c, os.X_OK):
            share_env = os.environ.get("CROSSPOINT_QEMU_SHARE")
            if share_env:
                share = Path(share_env)
            else:
                share = c.parent.parent / "share" / "qemu"
                if not (share / "esp32s3_rev0_rom.bin").is_file():
                    for alt in [
                        c.parent.parent / "pc-bios",
                        REPO_ROOT / ".cache" / "qemu" / "current" / "share" / "qemu",
                        Path("/tmp/qemu-espressif/pc-bios"),
                    ]:
                        if (alt / "esp32s3_rev0_rom.bin").is_file():
                            share = alt
                            break
            return str(c), str(share)
    raise RuntimeError("qemu-system-xtensa not found; run `python3 scripts/qemu/setup_qemu.py`")


def find_flash() -> Path:
    env = os.environ.get("CROSSPOINT_QEMU_FLASH")
    p = Path(env) if env else REPO_ROOT / ".cache" / "qemu" / "firmware-merged.bin"
    if not p.is_file():
        raise RuntimeError(f"flash image not found: {p}; run `pio run -e qemu_x4pro` and `python3 scripts/qemu/build_image.py`")
    return p


class SessionDaemon:
    def __init__(self, args):
        self.args = args
        self.session_id = args.session
        self.state_dir = Path(args.state_dir)
        self.sock_dir = Path(args.sock_dir)
        self.registry_dir = Path(args.registry_dir)
        self.meta_path = self.registry_dir / f"{self.session_id}.json"
        self.daemon_sock = self.sock_dir / "daemon.sock"
        self.ctrl_sock = self.sock_dir / "ctrl.sock"
        self.state_dir.mkdir(parents=True, exist_ok=True)
        self.sock_dir.mkdir(parents=True, exist_ok=True)
        self.registry_dir.mkdir(parents=True, exist_ok=True)
        self.sd_path = self.state_dir / "sd.img"
        self.serial_log = self.state_dir / "serial.log"
        self.qemu_log = self.state_dir / "qemu-stderr.log"
        self.proc = None
        self.qemu_bin, self.qemu_share = find_qemu()
        self.flash_path = find_flash()
        self.template_path = Path(args.image) if args.image else sd_image.ensure_template(REPO_ROOT)
        self.ctrl_file = None
        self.ctrl_lock = threading.Lock()
        self.proc_lock = threading.Lock()
        self.lines = deque(maxlen=40000)
        self.lines_cond = threading.Condition()
        self.log_write_buf = []
        self.home_seen = False
        self.home_painted = False
        self.home_line_seen = False
        self.home_start_seq = None
        self.panic_lines = []
        self.last_panic = None
        self.last_heap = None
        self.stop_event = threading.Event()
        self.alive = False
        self.current_app = None
        self._serial_thread = None

    # ---- QEMU process lifecycle -----------------------------------------
    def _install_sd(self, restore=False):
        if restore or not self.sd_path.is_file():
            if self.sd_path.exists():
                self.sd_path.unlink()
            shutil.copyfile(self.template_path, self.sd_path)

    def start_qemu(self, restore_sd=False):
        with self.proc_lock:
            if self.proc is not None and self.proc.poll() is None:
                return
            self._install_sd(restore_sd)
            for p in (self.ctrl_sock,):
                try:
                    p.unlink()
                except FileNotFoundError:
                    pass
            self.home_seen = self.home_painted = self.home_line_seen = False
            self.home_start_seq = None
            self.panic_lines = []
            self.last_panic = None
            self.current_app = None
            self.lines.clear()
            if self.serial_log.exists():
                self.serial_log.write_bytes(b"")
            env = os.environ.copy()
            cmd = [
                self.qemu_bin, "-machine", "crosspoint-x4pro", "-m", "8M",
                "-drive", f"file={self.flash_path},if=mtd,format=raw",
                "-drive", f"file={self.sd_path},if=sd,format=raw",
                "-display", "none",
                "-serial", "stdio",
                "-monitor", "none",
                "-chardev", f"socket,id=x4proctrl,path={self.ctrl_sock},server=on,wait=off",
                "-L", self.qemu_share,
            ]
            if getattr(self.args, "cache_mode", "strict") == "fast":
                cmd += ["-global", "driver=esp32s3.icache,property=strict-cache,value=off"]
            self.qemu_log.parent.mkdir(parents=True, exist_ok=True)
            self._qemu_err = open(self.qemu_log, "wb")
            self.proc = subprocess.Popen(
                cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self._qemu_err,
                cwd=str(REPO_ROOT), env=env, bufsize=0,
            )
            self.alive = True
            self._serial_thread = threading.Thread(target=self._serial_reader, daemon=True)
            self._serial_thread.start()
            self._connect_ctrl(timeout=10.0)

    def _connect_ctrl(self, timeout=10.0):
        deadline = time.time() + timeout
        while time.time() < deadline:
            if self.proc is None or self.proc.poll() is not None:
                raise RuntimeError("QEMU exited before control socket became ready")
            if self.ctrl_sock.exists():
                try:
                    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                    s.settimeout(2.0)
                    s.connect(str(self.ctrl_sock))
                    self.ctrl_file = s.makefile("rwb", buffering=0)
                    if self.ctrl_request("PING").get("ok"):
                        return
                except Exception:
                    pass
            time.sleep(0.02)
        raise RuntimeError("timed out connecting to QEMU control socket")

    def stop_qemu(self):
        with self.proc_lock:
            p = self.proc
            self.proc = None
            self.alive = False
        if p is not None:
            try:
                if p.poll() is None:
                    p.terminate()
                    try:
                        p.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        p.kill()
                        p.wait(timeout=3)
            except Exception:
                pass
        if getattr(self, "_qemu_err", None):
            try:
                self._qemu_err.close()
            except Exception:
                pass
            self._qemu_err = None
        if self.ctrl_file:
            try:
                self.ctrl_file.close()
            except Exception:
                pass
            self.ctrl_file = None

    def _serial_reader(self):
        proc = self.proc
        if proc is None or proc.stdout is None:
            return
        buf = b""
        try:
            while True:
                chunk = os.read(proc.stdout.fileno(), 4096)
                if not chunk:
                    break
                with open(self.serial_log, "ab") as f:
                    f.write(chunk)
                buf += chunk
                while b"\n" in buf:
                    raw, buf = buf.split(b"\n", 1)
                    line = raw.decode("utf-8", "replace").rstrip("\r")
                    self._handle_line(line)
        except Exception:
            pass
        finally:
            with self.lines_cond:
                self.lines_cond.notify_all()

    def _handle_line(self, line: str):
        lower = line.lower()
        with self.lines_cond:
            self.lines.append(line)
            if "entering activity: home" in lower:
                self.home_seen = True
            if self.home_seen and ("gf x" in lower or "time =" in lower) and "[gfx]" in lower:
                self.home_painted = True
            if "[mem_json]" in lower:
                m = line.split("MEM_JSON:", 1)
                if len(m) == 2:
                    try:
                        self.last_heap = json.loads(m[1])
                    except Exception:
                        pass
            if any(k in lower for k in ("guru meditation error", "panic'ed", "backtrace:", "abort() at", "assert failed")):
                self.panic_lines.append(line)
                if len(self.panic_lines) > 50:
                    self.panic_lines.pop(0)
                self.last_panic = "\n".join(self.panic_lines)
            m = re.search(r"\[APP\] Loading /Apps/([^\s/]+)\.bin", line)
            if m:
                self.current_app = m.group(1)
            elif "Exiting activity: AppHost" in line:
                self.current_app = None
            self.lines_cond.notify_all()

    # ---- QEMU control socket --------------------------------------------
    def ctrl_request(self, command: str) -> dict:
        with self.ctrl_lock:
            if self.proc is None or self.proc.poll() is not None or self.ctrl_file is None:
                raise RuntimeError("QEMU is not running")
            try:
                self.ctrl_file.write((command + "\n").encode())
                line = self.ctrl_file.readline()
                if not line:
                    raise RuntimeError("QEMU control socket closed")
                return json.loads(line.decode())
            except Exception as e:
                raise RuntimeError(f"QEMU control request failed: {e}")

    def _status_panel(self) -> dict:
        try:
            return self.ctrl_request("STATUS")
        except Exception:
            return {"refresh_seq": 0, "mode": "none", "changed_rect": [0, 0, 0, 0], "panel": [PHYS_W, PHYS_H]}

    def cmd_status(self) -> dict:
        alive = self.proc is not None and self.proc.poll() is None
        panel = self._status_panel()
        panic = self.last_panic
        if not alive:
            status = "panicked" if panic else "stopped"
        elif panic:
            status = "panicked"
        elif self.home_painted:
            status = "running"
        else:
            status = "booting"
        if self.current_app and status == "running":
            status = "app_running"
        qemu_rc = self.proc.poll() if self.proc is not None else None
        if qemu_rc is not None and qemu_rc != 0 and not panic:
            # capture QEMU stderr tail if useful
            panic = f"QEMU exited with code {qemu_rc}"
        return {
            "ok": True,
            "session": self.session_id,
            "status": status,
            "qemu_alive": alive,
            "last_panic": panic,
            "refresh_seq": panel.get("refresh_seq", 0),
            "mode": panel.get("mode", "none"),
            "changed_rect": panel.get("changed_rect", [0, 0, 0, 0]),
            "screen": {"width": PANEL_W, "height": PANEL_H},
            "panel": {"width": PHYS_W, "height": PHYS_H},
            "current_app": self.current_app,
            "heap": self.last_heap,
            "state_dir": str(self.state_dir),
            "cache_mode": getattr(self.args, "cache_mode", "strict"),
        }

    def cmd_wait_home(self, timeout_ms=30000) -> dict:
        deadline = time.time() + timeout_ms / 1000.0
        while time.time() < deadline:
            if self.proc is None or self.proc.poll() is not None:
                st = self.cmd_status()
                st["ok"] = False
                st["error"] = "QEMU exited while booting"
                return st
            if self.last_panic:
                st = self.cmd_status()
                st["ok"] = False
                st["error"] = "guest panicked while booting"
                return st
            if self.home_seen and self.home_painted:
                panel = self._status_panel()
                if panel.get("refresh_seq", 0) >= 2:
                    return self.cmd_status()
            time.sleep(0.02)
        st = self.cmd_status()
        st["ok"] = False
        st["error"] = "timed out waiting for firmware Home"
        return st

    def cmd_wait_refresh(self, after, timeout_ms) -> dict:
        deadline = time.time() + timeout_ms / 1000.0
        if after is None:
            after = self._status_panel().get("refresh_seq", 0)
        while time.time() < deadline:
            if self.proc is None or self.proc.poll() is not None:
                raise RuntimeError("QEMU exited while waiting for refresh")
            panel = self._status_panel()
            seq = panel.get("refresh_seq", 0)
            if seq > after:
                return {
                    "ok": True,
                    "seq": seq,
                    "mode": panel.get("mode"),
                    "changed_rect": panel.get("changed_rect"),
                }
            time.sleep(0.004)
        raise RuntimeError(f"timed out waiting for refresh after {after}")

    def _qemu_frame_dump(self) -> tuple[dict, dict]:
        tmp_prefix = self.state_dir / f"frame-{int(time.time()*1000)}"
        res = self.ctrl_request(f"FRAME {tmp_prefix}")
        files = {}
        for suffix in ("gray", "code", "bw", "red"):
            p = Path(f"{tmp_prefix}.{suffix}")
            files[suffix] = p
        return res, files

    def cmd_screenshot(self, out: str | None, raw: bool = False, upload: bool = False,
                       caption: str | None = None, label: str | None = None) -> dict:
        res, files = self._qemu_frame_dump()
        gray = files["gray"].read_bytes()
        seq = res.get("refresh_seq", 0)
        if out:
            out_path = Path(out).expanduser()
            if not out_path.is_absolute():
                out_path = Path.cwd() / out_path
        else:
            out_path = self.state_dir / "shots" / f"shot-{seq:04d}.png"
        gray_to_portrait_png(gray, out_path)
        result = {
            "ok": True,
            "path": str(out_path.resolve()),
            "refresh_seq": seq,
            "mode": res.get("mode"),
            "changed_rect": res.get("changed_rect"),
            "width": PANEL_W,
            "height": PANEL_H,
            "gray_levels": [0, 89, 204, 255],
        }
        if raw:
            raw_paths = {}
            for suffix, label_name in (("bw", "bw"), ("red", "msb"), ("code", "code"), ("gray", "physical_gray")):
                dst = Path(str(out_path) + "." + suffix)
                shutil.copyfile(files[suffix], dst)
                raw_paths[label_name] = str(dst.resolve())
            result["raw"] = raw_paths
        for p in files.values():
            try:
                p.unlink()
            except FileNotFoundError:
                pass
        if upload:
            try:
                import upload as upload_mod
                result["upload"] = upload_mod.upload_screenshot(str(out_path.resolve()), caption=caption, label=label)
            except Exception as e:
                result["upload_error"] = str(e)
                result["ok"] = False
        return result

    def cmd_touch(self, x: int, y: int, action: str) -> dict:
        if action == "up":
            return self.ctrl_request(f"TOUCH {x} {y} up")
        return self.ctrl_request(f"TOUCH {x} {y} down")

    def cmd_tap(self, x: int, y: int, hold_ms: int = 200) -> dict:
        self.cmd_touch(x, y, "down")
        time.sleep(max(0, hold_ms) / 1000.0)
        self.cmd_touch(x, y, "up")
        return {"ok": True}

    def cmd_swipe(self, x1: int, y1: int, x2: int, y2: int, duration_ms: int = 300) -> dict:
        duration_ms = max(40, duration_ms)
        steps = max(2, min(30, duration_ms // 15))
        self.cmd_touch(x1, y1, "down")
        step_delay = duration_ms / 1000.0 / steps
        for i in range(1, steps + 1):
            t = i / steps
            x = int(round(x1 + (x2 - x1) * t))
            y = int(round(y1 + (y2 - y1) * t))
            self.cmd_touch(x, y, "down")
            time.sleep(step_delay)
        self.cmd_touch(x2, y2, "up")
        return {"ok": True}

    def cmd_key(self, name: str, action: str) -> dict:
        name = name.lower()
        if action not in ("down", "up", "click"):
            raise RuntimeError("key action must be down, up or click")
        if action == "click":
            self.ctrl_request(f"KEY {name} down")
            time.sleep(0.15)
            self.ctrl_request(f"KEY {name} up")
        else:
            self.ctrl_request(f"KEY {name} {action}")
        return {"ok": True}

    def cmd_logs(self, tail: int | None = None, grep: str | None = None) -> dict:
        with self.lines_cond:
            lines = list(self.lines)
        if grep:
            try:
                rx = re.compile(grep)
                lines = [ln for ln in lines if rx.search(ln)]
            except re.error:
                lines = [ln for ln in lines if grep in ln]
        if tail and tail > 0:
            lines = lines[-tail:]
        return {"ok": True, "lines": lines, "count": len(lines)}

    def cmd_mem(self) -> dict:
        # Ask firmware for a fresh heap snapshot over UART0.
        with self.lines_cond:
            start_len = len(self.lines)
        if self.proc is None or self.proc.stdin is None or self.proc.poll() is not None:
            raise RuntimeError("QEMU is not running")
        try:
            self.proc.stdin.write(b"CMD:MEM\n")
            self.proc.stdin.flush()
        except Exception as e:
            raise RuntimeError(f"failed to send CMD:MEM: {e}")
        deadline = time.time() + 1.0
        data = None
        while time.time() < deadline:
            with self.lines_cond:
                for line in list(self.lines)[start_len:]:
                    if "MEM_JSON:" in line:
                        try:
                            data = json.loads(line.split("MEM_JSON:", 1)[1])
                            break
                        except Exception:
                            pass
            if data:
                break
            time.sleep(0.01)
        if data is None and self.last_heap:
            data = self.last_heap
        if data is None:
            raise RuntimeError("no MEM_JSON response from firmware")
        self.last_heap = data
        return {"ok": True, **data}

    def cmd_serial(self, line: str, timeout_ms: int = 1000) -> dict:
        if self.proc is None or self.proc.stdin is None or self.proc.poll() is not None:
            raise RuntimeError("QEMU is not running")
        with self.lines_cond:
            start_len = len(self.lines)
        try:
            self.proc.stdin.write((line.rstrip("\n") + "\n").encode())
            self.proc.stdin.flush()
        except Exception as e:
            raise RuntimeError(f"failed to send serial line: {e}")
        deadline = time.time() + max(0, timeout_ms) / 1000.0
        while time.time() < deadline:
            with self.lines_cond:
                if len(self.lines) > start_len:
                    return {"ok": True, "lines": list(self.lines)[start_len:]}
            time.sleep(0.005)
        with self.lines_cond:
            return {"ok": True, "lines": list(self.lines)[start_len:]}

    def cmd_periph(self, kind: str, value: str) -> dict:
        if kind == "battery":
            return self.ctrl_request(f"PERIPH battery {int(value)}")
        if kind == "usb":
            v = "on" if str(value).lower() in ("on", "1", "true") else "off"
            return self.ctrl_request(f"PERIPH usb {v}")
        if kind == "time":
            # accept unix epoch or ISO-8601 UTC
            try:
                epoch = int(float(value))
            except ValueError:
                v = value.replace("Z", "+00:00")
                dt = datetime.fromisoformat(v)
                if dt.tzinfo is None:
                    dt = dt.replace(tzinfo=timezone.utc)
                epoch = int(dt.timestamp())
            return self.ctrl_request(f"PERIPH time {epoch}")
        raise RuntimeError("unknown peripheral; use battery, usb or time")

    def _restart_with_sd_change(self, fn, wait_home=True) -> dict:
        was_alive = self.proc is not None and self.proc.poll() is None
        self.stop_qemu()
        try:
            result = fn()
        finally:
            if was_alive:
                self.start_qemu(restore_sd=False)
        if was_alive and wait_home:
            return self.cmd_wait_home()
        return result or {"ok": True}

    def cmd_sd(self, request: dict) -> dict:
        op = request.get("op")
        path = request.get("path", "/")
        was_alive = self.proc is not None and self.proc.poll() is None
        self.stop_qemu()
        try:
            if op == "ls":
                out = sd_image.ls(self.sd_path, path)
                result = {"ok": True, "output": out, "path": path}
            elif op == "cat":
                data = sd_image.cat(self.sd_path, path)
                try:
                    text = data.decode("utf-8")
                    result = {"ok": True, "text": text, "path": path, "size": len(data)}
                except UnicodeDecodeError:
                    result = {"ok": True, "base64": base64.b64encode(data).decode(), "path": path, "size": len(data)}
            elif op == "get":
                data = sd_image.get_file(self.sd_path, path)
                out = request.get("out")
                if not out:
                    raise RuntimeError("sd get requires --out PATH")
                outp = Path(out).expanduser()
                outp.parent.mkdir(parents=True, exist_ok=True)
                outp.write_bytes(data)
                result = {"ok": True, "path": path, "out": str(outp.resolve()), "size": len(data)}
            elif op == "put":
                host = Path(request["host"]).expanduser()
                if not host.is_file():
                    raise RuntimeError(f"host file not found: {host}")
                sd_image.put_file(self.sd_path, path, host.read_bytes())
                result = {"ok": True, "path": path, "size": host.stat().st_size}
            elif op == "install-app":
                host = Path(request["host"]).expanduser()
                if not host.is_file():
                    raise RuntimeError(f"app file not found: {host}")
                name = request.get("name") or host.name
                if not name.endswith(".bin"):
                    name += ".bin"
                try:
                    sd_image.mkdir(self.sd_path, "/Apps")
                except Exception:
                    pass
                sd_image.put_file(self.sd_path, f"/Apps/{name}", host.read_bytes())
                result = {"ok": True, "path": f"/Apps/{name}", "size": host.stat().st_size}
            elif op == "rm":
                sd_image.rm(self.sd_path, path)
                result = {"ok": True, "path": path}
            else:
                raise RuntimeError(f"unknown sd op {op}")
        finally:
            if was_alive:
                self.start_qemu(restore_sd=False)
        if was_alive:
            # Wait for a clean boot so a subsequent command has a stable UI.
            st = self.cmd_wait_home()
            if not st.get("ok"):
                result["restart_status"] = st
        return result

    def cmd_reset(self, restore_sd: bool = False) -> dict:
        self.stop_qemu()
        self.start_qemu(restore_sd=restore_sd)
        st = self.cmd_wait_home()
        if not st.get("ok"):
            return st
        return self.cmd_status()

    def cmd_simple(self, request: dict) -> dict:
        cmd = request.get("cmd")
        if cmd == "status":
            return self.cmd_status()
        if cmd == "wait_home":
            return self.cmd_wait_home(int(request.get("timeout_ms", 30000)))
        if cmd == "wait_refresh":
            return self.cmd_wait_refresh(request.get("after"), int(request.get("timeout_ms", 5000)))
        if cmd == "screenshot":
            return self.cmd_screenshot(request.get("out"), bool(request.get("raw")),
                                       bool(request.get("upload")), request.get("caption"), request.get("label"))
        if cmd == "touch":
            return self.cmd_touch(int(request["x"]), int(request["y"]), str(request.get("action", "down")))
        if cmd == "tap":
            return self.cmd_tap(int(request["x"]), int(request["y"]), int(request.get("hold_ms", 200)))
        if cmd == "swipe":
            return self.cmd_swipe(int(request["x1"]), int(request["y1"]), int(request["x2"]),
                                  int(request["y2"]), int(request.get("duration_ms", 300)))
        if cmd == "key":
            return self.cmd_key(str(request["name"]), str(request.get("action", "click")))
        if cmd == "logs":
            return self.cmd_logs(request.get("tail"), request.get("grep"))
        if cmd == "mem":
            return self.cmd_mem()
        if cmd == "serial":
            return self.cmd_serial(str(request["line"]), int(request.get("timeout_ms", 1000)))
        if cmd == "periph":
            return self.cmd_periph(str(request["kind"]), str(request["value"]))
        if cmd == "install-app":
            return self.cmd_sd({"op": "install-app", "host": request["host"], "name": request.get("name")})
        if cmd == "sd":
            return self.cmd_sd(request)
        if cmd == "reset":
            return self.cmd_reset(bool(request.get("restore_sd", False)))
        if cmd == "stop":
            self.stop_event.set()
            self.stop_qemu()
            return {"ok": True, "stopped": True, "session": self.session_id}
        if cmd == "ping":
            return {"ok": True, "session": self.session_id}
        raise RuntimeError(f"unknown command {cmd}")

    # ---- daemon server ---------------------------------------------------
    def _client_thread(self, conn):
        try:
            f = conn.makefile("rwb", buffering=0)
            line = f.readline()
            if not line:
                return
            try:
                request = json.loads(line.decode())
                response = self.cmd_simple(request)
            except Exception as e:
                response = {"ok": False, "error": str(e)}
            f.write((json.dumps(response) + "\n").encode())
        except Exception:
            pass
        finally:
            try:
                conn.close()
            except Exception:
                pass

    def run(self):
        self.start_qemu()
        try:
            self.daemon_sock.unlink()
        except FileNotFoundError:
            pass
        srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        srv.bind(str(self.daemon_sock))
        srv.listen(16)
        srv.settimeout(0.2)
        meta = {
            "id": self.session_id,
            "pid": os.getpid(),
            "state_dir": str(self.state_dir),
            "sock_dir": str(self.sock_dir),
            "daemon_sock": str(self.daemon_sock),
            "ctrl_sock": str(self.ctrl_sock),
            "started_at": time.time(),
            "qemu_bin": self.qemu_bin,
            "flash": str(self.flash_path),
        }
        self.meta_path.write_text(json.dumps(meta, indent=2))
        try:
            while not self.stop_event.is_set():
                try:
                    conn, _ = srv.accept()
                except socket.timeout:
                    continue
                except OSError:
                    break
                threading.Thread(target=self._client_thread, args=(conn,), daemon=True).start()
        finally:
            self.stop_qemu()
            try:
                srv.close()
            except Exception:
                pass
            for p in (self.daemon_sock, self.ctrl_sock, self.meta_path):
                try:
                    p.unlink()
                except FileNotFoundError:
                    pass
            try:
                os.rmdir(self.sock_dir)
            except OSError:
                pass


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--serve", action="store_true")
    ap.add_argument("--session", required=True)
    ap.add_argument("--state-dir", required=True)
    ap.add_argument("--sock-dir", required=True)
    ap.add_argument("--registry-dir", required=True)
    ap.add_argument("--image", default=None)
    ap.add_argument("--cache-mode", choices=["strict", "fast"], default="strict")
    args = ap.parse_args(argv)
    if not args.serve:
        ap.error("--serve is required")
    daemon = SessionDaemon(args)

    def _sig(_signum, _frame):
        daemon.stop_event.set()

    signal.signal(signal.SIGTERM, _sig)
    signal.signal(signal.SIGINT, _sig)
    try:
        daemon.run()
    except Exception as e:
        print(f"session {args.session} failed: {e}", file=sys.stderr)
        try:
            daemon.stop_qemu()
        except Exception:
            pass
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

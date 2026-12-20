#!/usr/bin/env python3
"""CLI for the CrossPoint X4 Pro QEMU agent harness.

Every command prints a JSON object on stdout and exits non-zero on error.
"""
import argparse
import json
import os
import shutil
import socket
import subprocess
import sys
import time
import uuid
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import sd_image  # noqa: E402

REGISTRY_DIR = Path(os.environ.get("CROSSPOINT_QEMU_REGISTRY", Path.home() / ".cache" / "crosspoint-qemu" / "sessions"))
STATE_ROOT = Path(os.environ.get("CROSSPOINT_QEMU_STATE_ROOT", Path.home() / ".cache" / "crosspoint-qemu" / "state"))


class SessionClient:
    def __init__(self, session_id: str):
        self.session_id = session_id
        meta_path = REGISTRY_DIR / f"{session_id}.json"
        if not meta_path.is_file():
            raise RuntimeError(f"session {session_id} not found")
        self.meta = json.loads(meta_path.read_text())
        self.sock_path = self.meta["daemon_sock"]

    def request(self, payload: dict, timeout: float = 60.0) -> dict:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(timeout)
        try:
            s.connect(self.sock_path)
            s.sendall((json.dumps(payload) + "\n").encode())
            f = s.makefile("rb")
            line = f.readline()
            if not line:
                raise RuntimeError("empty response from session daemon")
            return json.loads(line.decode())
        finally:
            s.close()


def live_sessions():
    if not REGISTRY_DIR.is_dir():
        return []
    out = []
    for p in sorted(REGISTRY_DIR.glob("*.json")):
        try:
            meta = json.loads(p.read_text())
            sock = meta["daemon_sock"]
            if not Path(sock).exists():
                continue
            # Check daemon responds.
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            s.settimeout(0.5)
            s.connect(sock)
            s.sendall(b'{"cmd":"ping"}\n')
            line = s.makefile("rb").readline()
            s.close()
            if line:
                out.append(meta)
            else:
                continue
        except Exception:
            try:
                p.unlink()
            except Exception:
                pass
            continue
    return out


def resolve_session(explicit: str | None) -> str:
    if explicit:
        return explicit
    env = os.environ.get("CROSSPOINT_QEMU_SESSION")
    if env:
        return env
    sessions = live_sessions()
    if len(sessions) == 1:
        return sessions[0]["id"]
    if not sessions:
        raise RuntimeError("no active QEMU session; run `harness.py start` first")
    raise RuntimeError("multiple sessions active; pass --session ID or set CROSSPOINT_QEMU_SESSION")


def session_request(session_id: str, payload: dict, timeout: float = 60.0) -> dict:
    client = SessionClient(session_id)
    return client.request(payload, timeout=timeout)


def emit(obj: dict, ok_key: str = "ok") -> int:
    print(json.dumps(obj))
    if obj.get("ok") is False or obj.get(ok_key) is False:
        return 1
    return 0


def cmd_start(args) -> int:
    session_id = args.session or ("s" + uuid.uuid4().hex[:8])
    REGISTRY_DIR.mkdir(parents=True, exist_ok=True)
    state_root = Path(args.state_dir).expanduser() if args.state_dir else (STATE_ROOT / session_id)
    state_root.mkdir(parents=True, exist_ok=True)
    sock_dir = Path("/tmp") / f"x4q-{session_id}"
    sock_dir.mkdir(parents=True, exist_ok=True)
    if args.image:
        image = Path(args.image).expanduser().resolve()
        if not image.is_file():
            return emit({"ok": False, "error": f"image not found: {image}"})
    else:
        apps_dir = REPO_ROOT / "build" / "apps"
        image = sd_image.ensure_template(REPO_ROOT, apps_dir=apps_dir if apps_dir.is_dir() else None)
    daemon_log = state_root / "daemon.log"
    cmd = [
        sys.executable, str(HERE / "session.py"), "--serve",
        "--session", session_id,
        "--state-dir", str(state_root),
        "--sock-dir", str(sock_dir),
        "--registry-dir", str(REGISTRY_DIR),
        "--image", str(image),
        "--cache-mode", args.cache_mode,
    ]
    with open(daemon_log, "ab") as logf:
        proc = subprocess.Popen(cmd, stdout=logf, stderr=logf, start_new_session=True, cwd=str(REPO_ROOT))
    meta_path = REGISTRY_DIR / f"{session_id}.json"
    daemon_sock = sock_dir / "daemon.sock"
    deadline = time.time() + 15.0
    while time.time() < deadline:
        if proc.poll() is not None:
            return emit({"ok": False, "error": "session daemon exited", "log": str(daemon_log), "returncode": proc.returncode})
        if daemon_sock.exists():
            break
        time.sleep(0.05)
    else:
        return emit({"ok": False, "error": "timed out waiting for session daemon"})
    try:
        res = session_request(session_id, {"cmd": "wait_home", "timeout_ms": args.boot_timeout},
                              timeout=max(30.0, args.boot_timeout / 1000.0 + 10))
    except Exception as e:
        return emit({"ok": False, "error": f"start failed: {e}", "session": session_id})
    res["session"] = session_id
    res["daemon_pid"] = proc.pid
    res["state_dir"] = str(state_root)
    if res.get("ok") is False:
        return emit(res)
    return emit(res)


def cmd_stop(args) -> int:
    sid = resolve_session(args.session)
    try:
        res = session_request(sid, {"cmd": "stop"}, timeout=10)
    except Exception as e:
        return emit({"ok": False, "error": str(e), "session": sid})
    # Wait for daemon socket/meta to disappear.
    deadline = time.time() + 5
    meta = REGISTRY_DIR / f"{sid}.json"
    while time.time() < deadline and meta.exists():
        time.sleep(0.05)
    try:
        meta.unlink()
    except FileNotFoundError:
        pass
    return emit(res)


def cmd_list(args) -> int:
    sessions = live_sessions()
    print(json.dumps({"ok": True, "sessions": [{k: m.get(k) for k in ("id", "pid", "state_dir", "started_at")} for m in sessions]}))
    return 0


def forward(session_id: str, payload: dict, timeout: float = 60.0) -> int:
    try:
        res = session_request(session_id, payload, timeout=timeout)
    except Exception as e:
        return emit({"ok": False, "error": str(e)})
    return emit(res)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--session", "-s", default=None, help="session id (or CROSSPOINT_QEMU_SESSION)")
    sub = ap.add_subparsers(dest="command", required=True)

    p = sub.add_parser("start")
    p.add_argument("--image", default=None, help="template SD image")
    p.add_argument("--state-dir", default=None)
    p.add_argument("--headless", action="store_true", default=True)
    p.add_argument("--display", choices=["none", "sdl"], default="none")
    p.add_argument("--cache-mode", choices=["strict", "fast"], default="strict",
                   help="PSRAM cache coherence: strict models esp_cache_msync (default); fast is coherent RAM")
    p.add_argument("--boot-timeout", type=int, default=30000, help="milliseconds")
    p.set_defaults(func=cmd_start)

    p = sub.add_parser("stop"); p.set_defaults(func=cmd_stop)
    p = sub.add_parser("list"); p.set_defaults(func=cmd_list)

    p = sub.add_parser("status"); p.set_defaults(func=lambda a: forward(resolve_session(a.session), {"cmd": "status"}))
    p = sub.add_parser("reset")
    p.add_argument("--restore-sd", action="store_true")
    p.set_defaults(func=lambda a: forward(resolve_session(a.session), {"cmd": "reset", "restore_sd": a.restore_sd}, timeout=60))

    p = sub.add_parser("tap")
    p.add_argument("x", type=int); p.add_argument("y", type=int)
    p.add_argument("--hold-ms", type=int, default=200)
    p.set_defaults(func=lambda a: forward(resolve_session(a.session), {"cmd": "tap", "x": a.x, "y": a.y, "hold_ms": a.hold_ms}))

    p = sub.add_parser("swipe")
    p.add_argument("x1", type=int); p.add_argument("y1", type=int)
    p.add_argument("x2", type=int); p.add_argument("y2", type=int)
    p.add_argument("--duration-ms", type=int, default=300)
    p.set_defaults(func=lambda a: forward(resolve_session(a.session), {"cmd": "swipe", "x1": a.x1, "y1": a.y1, "x2": a.x2, "y2": a.y2, "duration_ms": a.duration_ms}))

    p = sub.add_parser("key")
    p.add_argument("name")
    p.add_argument("action", nargs="?", choices=["up", "down", "click"], default="click")
    p.set_defaults(func=lambda a: forward(resolve_session(a.session), {"cmd": "key", "name": a.name, "action": a.action}))

    p = sub.add_parser("wait_refresh")
    p.add_argument("--after", type=int, default=None)
    p.add_argument("--timeout", type=int, default=5000, help="milliseconds")
    p.set_defaults(func=lambda a: forward(resolve_session(a.session), {"cmd": "wait_refresh", "after": a.after, "timeout_ms": a.timeout}, timeout=max(10, a.timeout / 1000.0 + 5)))

    def do_screenshot(a):
        payload = {"cmd": "screenshot", "out": a.out, "raw": a.raw, "upload": False}
        try:
            res = session_request(resolve_session(a.session), payload, timeout=30)
        except Exception as e:
            return emit({"ok": False, "error": str(e)})
        if a.upload and res.get("ok"):
            try:
                import upload as upload_mod
                res["upload"] = upload_mod.upload_screenshot(res["path"], caption=a.caption, label=a.label)
            except Exception as e:
                res["upload_error"] = str(e)
                res["ok"] = False
        return emit(res)

    for name in ("screenshot", "shot"):
        p = sub.add_parser(name)
        p.add_argument("--out", default=None)
        p.add_argument("--raw", action="store_true")
        p.add_argument("--upload", action="store_true")
        p.add_argument("--caption", default=None)
        p.add_argument("--label", default=None)
        p.set_defaults(func=do_screenshot)

    p = sub.add_parser("logs")
    p.add_argument("--tail", type=int, default=None)
    p.add_argument("--grep", default=None)
    p.set_defaults(func=lambda a: forward(resolve_session(a.session), {"cmd": "logs", "tail": a.tail, "grep": a.grep}))

    p = sub.add_parser("mem"); p.set_defaults(func=lambda a: forward(resolve_session(a.session), {"cmd": "mem"}, timeout=10))

    p = sub.add_parser("serial")
    p.add_argument("line")
    p.add_argument("--timeout", type=int, default=1000, help="milliseconds")
    p.set_defaults(func=lambda a: forward(resolve_session(a.session), {"cmd": "serial", "line": a.line, "timeout_ms": a.timeout}, timeout=max(5, a.timeout / 1000.0 + 5)))

    p = sub.add_parser("install-app")
    p.add_argument("path")
    p.add_argument("--name", default=None)
    p.set_defaults(func=lambda a: forward(resolve_session(a.session), {"cmd": "install-app", "host": str(Path(a.path).expanduser().resolve()), "name": a.name}, timeout=90))

    p = sub.add_parser("sd")
    sdsub = p.add_subparsers(dest="sd_op", required=True)
    p_ls = sdsub.add_parser("ls"); p_ls.add_argument("path", nargs="?", default="/")
    p_cat = sdsub.add_parser("cat"); p_cat.add_argument("path")
    p_put = sdsub.add_parser("put"); p_put.add_argument("host"); p_put.add_argument("path")
    p_get = sdsub.add_parser("get"); p_get.add_argument("path"); p_get.add_argument("--out", required=True)
    p_rm = sdsub.add_parser("rm"); p_rm.add_argument("path")

    def do_sd(a):
        payload = {"cmd": "sd", "op": a.sd_op}
        if a.sd_op == "ls":
            payload["path"] = a.path
        elif a.sd_op in ("cat", "rm"):
            payload["path"] = a.path
        elif a.sd_op == "put":
            payload["host"] = str(Path(a.host).expanduser().resolve()); payload["path"] = a.path
        elif a.sd_op == "get":
            payload["path"] = a.path; payload["out"] = a.out
        return forward(resolve_session(a.session), payload, timeout=90)
    p.set_defaults(func=do_sd)

    p = sub.add_parser("periph")
    psub = p.add_subparsers(dest="periph_kind", required=True)
    p_b = psub.add_parser("battery")
    p_b.add_argument("--percent", type=int, required=False)
    p_b.add_argument("value", nargs="?", type=int)
    p_u = psub.add_parser("usb"); p_u.add_argument("state", choices=["on", "off"])
    p_t = psub.add_parser("time"); p_t.add_argument("value")

    def do_periph(a):
        if a.periph_kind == "battery":
            v = a.percent if a.percent is not None else a.value
            if v is None:
                return emit({"ok": False, "error": "--percent N or positional N required"})
            return forward(resolve_session(a.session), {"cmd": "periph", "kind": "battery", "value": v})
        if a.periph_kind == "usb":
            return forward(resolve_session(a.session), {"cmd": "periph", "kind": "usb", "value": a.state})
        return forward(resolve_session(a.session), {"cmd": "periph", "kind": "time", "value": a.value})
    p.set_defaults(func=do_periph)

    args = ap.parse_args(argv)
    try:
        return args.func(args)
    except Exception as e:
        return emit({"ok": False, "error": str(e)})


if __name__ == "__main__":
    raise SystemExit(main())

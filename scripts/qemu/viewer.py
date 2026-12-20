#!/usr/bin/env python3
"""Optional Tk viewer for a live QEMU X4 Pro session.

Requires python3-tk. Mouse clicks and drags are sent as touch input in
screenshot coordinates (480x800); arrow keys map to the side keys, Escape to
the touch Back gesture, and space/Enter to the Home key.
"""
import argparse
import json
import socket
import sys
import tkinter as tk
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import harness  # noqa: E402


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--session", "-s", default=None)
    ap.add_argument("--scale", type=float, default=1.0)
    args = ap.parse_args(argv)
    sid = harness.resolve_session(args.session)
    client = harness.SessionClient(sid)

    root = tk.Tk()
    root.title(f"CrossPoint X4 Pro — {sid}")
    scale = max(0.25, min(2.0, args.scale))
    w, h = int(480 * scale), int(800 * scale)
    canvas = tk.Canvas(root, width=w, height=h, highlightthickness=0, bg="white")
    canvas.pack()
    state = {"img": None, "photo": None, "down": False, "last_seq": -1}

    def refresh():
        try:
            out = Path(client.meta["state_dir"]) / "viewer.png"
            res = client.request({"cmd": "screenshot", "out": str(out)}, timeout=5)
            if res.get("ok"):
                img = tk.PhotoImage(file=res["path"])
                if scale != 1.0:
                    img = img.zoom(max(1, int(scale)))
                state["photo"] = img
                canvas.delete("all")
                canvas.create_image(0, 0, anchor="nw", image=img)
        except Exception as e:
            root.title(f"CrossPoint X4 Pro — {sid} (disconnected: {e})")
        root.after(250, refresh)

    def send_touch(x, y, action):
        try:
            client.request({"cmd": "tap" if action == "tap" else "tap", "x": x, "y": y, "hold_ms": 1})
        except Exception:
            pass

    def to_logical(event):
        return int(event.x / scale), int(event.y / scale)

    def on_press(event):
        x, y = to_logical(event)
        try:
            client.request({"cmd": "touch", "x": x, "y": y, "action": "down"}, timeout=3)
        except Exception:
            pass

    def on_move(event):
        x, y = to_logical(event)
        try:
            client.request({"cmd": "touch", "x": x, "y": y, "action": "down"}, timeout=3)
        except Exception:
            pass

    def on_release(event):
        x, y = to_logical(event)
        try:
            client.request({"cmd": "touch", "x": x, "y": y, "action": "up"}, timeout=3)
        except Exception:
            pass

    def key(name):
        try:
            client.request({"cmd": "key", "name": name, "action": "click"}, timeout=3)
        except Exception:
            pass

    canvas.bind("<ButtonPress-1>", on_press)
    canvas.bind("<B1-Motion>", on_move)
    canvas.bind("<ButtonRelease-1>", on_release)
    root.bind("<Up>", lambda e: key("up"))
    root.bind("<Down>", lambda e: key("down"))
    root.bind("<space>", lambda e: key("home"))
    root.bind("<Return>", lambda e: key("home"))
    root.bind("<Escape>", lambda e: key("home"))
    root.protocol("WM_DELETE_WINDOW", root.destroy)
    root.after(100, refresh)
    root.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Optional Aglio artifact upload helper for the QEMU harness.

The harness itself is board-agnostic. When `--upload` is requested, this module
attaches the PNG through the local Aglio MCP endpoint configured for the current
agent session (/workspace/.aglio/pi/mcp.json) if available.

Environment overrides:
  AGLIO_CARD_NUMBER   card number to attach to
  AGLIO_MCP_CONFIG    path to the mcp.json file (default /workspace/.aglio/pi/mcp.json)
"""
import argparse
import base64
import json
import os
import shutil
import sys
import urllib.request
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]


def _mcp_url_and_token():
    cfg_path = Path(os.environ.get("AGLIO_MCP_CONFIG", "/workspace/.aglio/pi/mcp.json"))
    if not cfg_path.is_file():
        raise RuntimeError(f"Aglio MCP config not found: {cfg_path}")
    cfg = json.loads(cfg_path.read_text())
    server = cfg.get("mcpServers", {}).get("aglio")
    if not server:
        raise RuntimeError("no aglio server in MCP config")
    return server["url"], server.get("headers", {})


def _post_json(url: str, headers: dict, payload: dict) -> dict:
    data = json.dumps(payload).encode()
    h = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
    h.update(headers)
    req = urllib.request.Request(url, data=data, headers=h, method="POST")
    with urllib.request.urlopen(req, timeout=30) as resp:
        body = resp.read()
        ctype = resp.headers.get("Content-Type", "")
    if "text/event-stream" in ctype:
        # Parse the last `data:` JSON line from an SSE response.
        result = None
        for line in body.decode().splitlines():
            if line.startswith("data:"):
                try:
                    result = json.loads(line[5:].strip())
                except json.JSONDecodeError:
                    pass
        if result is None:
            raise RuntimeError("empty SSE response from Aglio MCP")
        return result
    return json.loads(body.decode())


def attach_file(card_number: int, path: str, label: str | None = None, kind: str = "image") -> dict:
    url, headers = _mcp_url_and_token()
    payload_path = Path(path)
    mcp_headers = dict(headers)
    # Streamable HTTP MCP handshake.
    init = _post_json(url, mcp_headers, {
        "jsonrpc": "2.0", "id": 1, "method": "initialize",
        "params": {"protocolVersion": "2024-11-05", "capabilities": {},
                   "clientInfo": {"name": "crosspoint-qemu-harness", "version": "1.0"}},
    })
    session_id = init.get("result", {}).get("sessionId")
    if session_id:
        mcp_headers["Mcp-Session-Id"] = session_id
    # Some MCP HTTP servers require notifications/initialized before tools/call.
    try:
        _post_json(url, mcp_headers, {"jsonrpc": "2.0", "method": "notifications/initialized"})
    except Exception:
        pass
    result = _post_json(url, mcp_headers, {
        "jsonrpc": "2.0", "id": 2, "method": "tools/call",
        "params": {"name": "artifact_attach", "arguments": {
            "number": card_number,
            "path": str(payload_path.resolve()),
            "kind": kind,
            **({"label": label} if label else {}),
        }},
    })
    if "error" in result:
        raise RuntimeError(str(result["error"]))
    return result.get("result", result)


def upload_screenshot(path: str, caption: str | None = None, label: str | None = None) -> dict:
    card = os.environ.get("AGLIO_CARD_NUMBER")
    if not card:
        raise RuntimeError("AGLIO_CARD_NUMBER not set; leave --upload off or set it to the board card number")
    src = Path(path).resolve()
    try:
        src.relative_to(REPO_ROOT.resolve())
        artifact = src
    except ValueError:
        # Aglio only accepts artifacts inside the workspace. Copy the capture
        # into the ignored cache directory before attaching it.
        dst_dir = REPO_ROOT / ".cache" / "qemu" / "uploads"
        dst_dir.mkdir(parents=True, exist_ok=True)
        artifact = dst_dir / src.name
        shutil.copyfile(src, artifact)
    return attach_file(int(card), str(artifact), label=label or caption, kind="image")


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("path")
    ap.add_argument("--card", type=int, default=None)
    ap.add_argument("--label", default=None)
    ap.add_argument("--kind", default="image")
    args = ap.parse_args(argv)
    if args.card is None:
        card = os.environ.get("AGLIO_CARD_NUMBER")
        if not card:
            raise SystemExit("error: pass --card or set AGLIO_CARD_NUMBER")
        card = int(card)
    result = attach_file(card, args.path, label=args.label, kind=args.kind)
    print(json.dumps(result))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

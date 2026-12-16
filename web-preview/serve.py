#!/usr/bin/env python3
"""Serve a browser-preview directory with the COOP/COEP headers it needs.

    python3 web-preview/serve.py 8099
    python3 web-preview/serve.py 8099 --dir /path/to/published/web-preview

Browse http://127.0.0.1:8099/ (not localhost: Chrome resolves localhost to
IPv6 first while this binds IPv4).
"""

import argparse
import http.server
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        ".js": "text/javascript",
        ".wasm": "application/wasm",
        ".data": "application/octet-stream",
        ".json": "application/json",
    }
    root = ROOT

    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(self.root), **kwargs)

    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def log_message(self, fmt, *args):
        sys.stderr.write("%s - %s\n" % (self.address_string(), fmt % args))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", nargs="?", type=int, default=8099)
    parser.add_argument(
        "--dir",
        default=str(ROOT),
        help="directory to serve (default: web-preview/)",
    )
    args = parser.parse_args()
    Handler.root = pathlib.Path(args.dir).resolve()
    server = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    print(f"Serving {Handler.root} at http://127.0.0.1:{args.port}/")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()

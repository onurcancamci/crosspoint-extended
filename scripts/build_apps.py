#!/usr/bin/env python3
"""Build every CrossPoint SD-card app under apps/.

Usage:
    python3 scripts/build_apps.py [--apps-dir apps] [--output-dir build/apps]

App folders without C/C++ sources (documentation/placeholder folders) are
skipped. Each built app is written to <output-dir>/<folder-name>.bin.
"""

import argparse
import os
import subprocess
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD_APP = os.path.join(REPO_ROOT, "scripts", "build_app.py")


def has_sources(app_dir):
    for root, dirs, names in os.walk(app_dir):
        dirs[:] = [d for d in dirs if d not in ("build", ".git")]
        if any(name.endswith((".c", ".cc", ".cpp")) for name in names):
            return True
    return False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apps-dir", default=os.path.join(REPO_ROOT, "apps"), help="directory containing app folders")
    parser.add_argument("--output-dir", default=os.path.join(REPO_ROOT, "build", "apps"), help="output directory")
    args = parser.parse_args()

    apps_dir = os.path.abspath(args.apps_dir)
    output_dir = os.path.abspath(args.output_dir)
    if not os.path.isdir(apps_dir):
        raise SystemExit(f"error: apps directory not found: {apps_dir}")

    app_dirs = sorted(
        os.path.join(apps_dir, name)
        for name in os.listdir(apps_dir)
        if not name.startswith(".") and os.path.isdir(os.path.join(apps_dir, name))
    )
    built = []
    for app_dir in app_dirs:
        if not has_sources(app_dir):
            continue
        name = os.path.basename(app_dir)
        output = os.path.join(output_dir, f"{name}.bin")
        subprocess.run([sys.executable, BUILD_APP, app_dir, "--output", output], check=True)
        built.append(output)

    if not built:
        raise SystemExit(f"error: no apps with C/C++ sources found in {apps_dir}")
    print(f"Built {len(built)} app(s) in {output_dir}: " + ", ".join(os.path.basename(path) for path in built))


if __name__ == "__main__":
    main()

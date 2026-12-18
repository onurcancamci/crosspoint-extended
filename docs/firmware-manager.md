# Firmware artifacts and local S3 manager

Built X4 Pro firmware images and browser previews are stored together under the
fixed S3 prefix `firmwares/`:

```text
firmwares/
  firmware/
    <version>/
      crosspoint-<version>-x4pro.bin        app-only SD/OTA image
      crosspoint-<version>-x4pro-full.bin   full USB first-install image
      provenance.json                       version, commit, date and SHA-256 checksums
  web-preview/
    index.html
    manifest.json
    <build-id>/...
    latest/...
```

## Local firmware manager

`scripts/firmware_manager.py` is a small local-only Python + boto3 server with
an embedded browser UI. It shows one row per firmware version or web-preview
build (newest first) under `firmwares/firmware/` and
`firmwares/web-preview/`. Web-preview rows use the descriptive display title
from `manifest.json`/`provenance.json`/`commit_subject` rather than the
path-safe build id or `web-<sha>` version, and the `latest/` row shows the
copied build's descriptive title plus the source build id:

- **Run** appears on web-preview rows. It downloads that build into a local
  temporary cache and serves it on the manager's localhost port with the
  required `Cross-Origin-Opener-Policy` / `Cross-Origin-Embedder-Policy`
  headers, so the simulator runs in a new browser tab.
- **App / Full** download the two firmware images for a firmware version.
- **Delete version** removes the whole version/build prefix in S3 after an
  explicit confirmation. Individual file tables are not shown in the UI.

### Run locally

```bash
python3 -m pip install "boto3>=1.35"
export AWS_BUCKET_NAME="..."
export AWS_USER_ID="..."
export AWS_USER_KEY="..."
python3 scripts/firmware_manager.py
```

Open <http://127.0.0.1:8787/>. The server binds to `127.0.0.1` by default; the
port is configurable with `--port` or `FIRMWARE_MANAGER_PORT`.

Optional configuration:

- `--region REGION` or `AWS_REGION` / `AWS_DEFAULT_REGION` overrides bucket
  region auto-discovery.
- `--endpoint-url URL` or `AWS_ENDPOINT_URL` / `S3_ENDPOINT_URL` selects a
  custom S3-compatible endpoint.
- Credentials and bucket are read only from the environment variables above.
  Secret values are never committed, printed, echoed or written to logs.

### Safety scoping and deletes

Every list, read, presigned download and delete is restricted to `firmwares/`.
The server rejects keys or prefixes outside that scope, path traversal
(`..`), control characters and deleting the top-level `firmwares/` namespaces.
Downloads are short-lived presigned URLs (5 minutes).

Deleting a version/build requires an explicit confirmation in the UI, and
the API also rejects destructive requests without `"confirm": true`. The API
still supports deleting an individual object if needed, but the UI only exposes
whole-version deletion.

When a web-preview build directory `firmwares/web-preview/<build-id>/` is
deleted, the manager also removes that build's entry from
`firmwares/web-preview/manifest.json`, so the switcher never links to a missing
build. `firmwares/web-preview/latest/` is a physical copy of the newest build
written at publish time, not a manifest entry:

- Deleting a versioned build leaves `latest/` untouched. The switcher's
  "Latest build" card follows the newest remaining manifest entry.
- `latest/` continues serving the last published copy until the next web
  preview publish or until the `latest/` row is deleted explicitly from the
  manager.

Running `web-preview/latest/` through the manager serves the physical
`latest/` copy, not the newest manifest entry. Cached local preview copies are
invalidated automatically when S3 changes or the prefix is deleted.

## CI publication

`.github/workflows/nightly.yml` keeps publishing both binaries to GitHub
Releases and also uploads them to `firmwares/firmware/<version>/` with
`scripts/publish_firmware_s3.py`. It reads the GitHub repository secrets
`AWS_BUCKET_NAME`, `AWS_USER_ID`, `AWS_USER_KEY` (and optional `AWS_REGION`);
if the required secrets are missing, the step prints a clear warning and skips
the upload instead of assuming Aglio secrets.

The uploader writes only beneath `firmwares/firmware/<version>/`, sets
`Content-Type: application/octet-stream` for binaries and `application/json`
for `provenance.json`, and applies immutable cache headers
(`public, max-age=31536000, immutable`). The provenance file contains the
version, full commit, date and SHA-256 checksums, with no credentials or bucket
names.

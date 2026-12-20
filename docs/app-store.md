# App Store

CrossPoint includes a firmware-built **App Store** for the standalone SD-card apps in
`/Apps/*.bin`. It is a firmware Activity, not an SD-card app: the SD app SDK has no
network API, and the store must manage firmware ABI compatibility and `/Apps/` files.

## UI

**Home → APPS** always shows a pinned **App Store** row before the installed apps. The
row shows an update badge (for example `2 updates`) derived only from the locally cached
catalog and the installed `/Apps` scan. Opening APPS or the App Store never starts Wi-Fi
or fetches anything. Returning to APPS rescans `/Apps` so installs, updates and removals
appear immediately.

The App Store list is built offline from installed apps plus the cached catalog:

- **Check for updates** is pinned at the top. With no cached catalog, a short hint notes
  that checking updates requires Wi-Fi.
- **Update all** appears only when at least one installed app has a newer compatible
  catalog version. It asks for one confirmation and updates eligible apps in list order.
- Merged app rows show the app name and a concise status: `Update: v1 -> v2`, `Installed`,
  `Up to date`, `Install v1`, or `Requires ABI N`. Duplicate installed files sharing the
  same metadata id are grouped into one row and compared using the highest installed
  version. Unmanaged files with unreadable or invalid ELF metadata are listed by filename.
- Selecting a row opens an action popup with the applicable actions: **Install** or
  **Update**, **Uninstall**, **Delete app + data**, or **Delete file** for unmanaged
  entries. Install, Update, Update all, Uninstall, and Delete app + data each require an
  explicit confirmation.

### Network lifecycle (manual only)

Update checking is manual only: there are no background, boot-time, periodic or automatic
checks, and no custom catalog URL or install-from-URL UI.

Check for updates, Install, Update, and Update all are explicit user actions. If Wi-Fi is
not connected, the store sets `WiFi.mode(WIFI_STA)` and launches the standard
`WifiSelectionActivity`. Cancelling or failing Wi-Fi selection stays in the store with the
existing list and cache unchanged and shows a notice; if no Wi-Fi session was started the
store turns Wi-Fi off. Leaving the store after a Wi-Fi session follows the other
CrossPoint network activities: when Wi-Fi mode is not null, `onExit()` disconnects,
waits briefly, and calls `silentRestart()` to clear TLS/LWIP heap fragmentation.

Before starting TLS, rebuildable SD-font caches are released and the transfer is refused
with a memory error when `ESP.getFreeHeap() < HttpDownloader::MIN_TLS_FREE_HEAP` or
`ESP.getMaxAllocHeap() < HttpDownloader::MIN_TLS_MAX_ALLOC`. Transfers show progress, keep
the device awake only while checking/downloading, pump input so Back cancels and the Home
gesture cancels and leaves for Home, and repaint at bounded intervals. Redirects are never
downgraded from HTTPS to HTTP.

## Catalog

The firmware fetches the catalog from:

`https://github.com/onurcancamci/crosspoint-extended/releases/latest/download/apps.json`

The URL is the overridable build-time macro `APP_STORE_CATALOG_URL`.

### Schema version 1

```json
{
  "schema": 1,
  "apps": [
    {
      "id": "calculator",
      "name": "Calculator",
      "version": 1,
      "required_abi": 2,
      "size": 12345,
      "sha256": "<64 hex chars>",
      "download_url": "https://github.com/onurcancamci/crosspoint-extended/releases/download/<tag>/calculator-abi2-1.bin"
    }
  ]
}
```

Validation rules:

- The root must be an object with `schema == 1` and an `apps` array; otherwise the whole
  catalog is rejected. Unknown extra fields are ignored.
- Catalog bodies are limited to 64 KiB and at most 64 entries.
- `id`: 1–31 bytes of `[A-Za-z0-9._-]`, not `.` or `..`.
- `name`: non-empty and at most 47 UTF-8 bytes.
- `version`: integer 1–65535.
- `required_abi`: integer greater than 0.
- `size`: integer greater than 0 and at most `appruntime::kMaxAppFileBytes` (4 MiB).
- `sha256`: exactly 64 hex characters (normalized to lowercase in the cache).
- `download_url`: absolute `https://` URL.
- An invalid entry is skipped and logged without invalidating other entries. Duplicate
  `id`s keep the first entry and skip later ones.

Nightly releases generate `apps.json` from the validated staged app assets and attach it to
the same GitHub Release as the firmware and app `.bin` assets. The generator reads each
app's `.crosspoint_app` metadata, computes the exact file size and SHA-256, and builds the
release asset URL from the release tag.

## Cache

The last successfully validated catalog is stored at `/.crosspoint/app-store.json` in the
same schema v1 (invalid entries dropped). It is written atomically through
`/.crosspoint/app-store.json.tmp` and `Storage.replaceFile()`, only after a fetch, parse
and validation all succeed. Failed checks keep the previous cache.

Opening APPS or the App Store parses the cache with the same bounds and validation rules.
A missing or invalid cache is ignored (an invalid cache file is removed) and never triggers
network work. The catalog fetch downloads to a temporary SD file, closes the HTTP session,
then parses the file with a bounded streaming parser; the temporary file is removed
afterwards.

## Install and update transaction

1. After confirmation and the standard Wi-Fi connection flow, the catalog `download_url` is
   downloaded to `/Apps/.appstore-<id>.tmp` (the downloader stages a sibling `.part` file).
   Stale `.appstore-*` files left by an interrupted transfer are removed on store entry.
2. After TLS closes, the store verifies:
   - the actual file size equals catalog `size` and is within `kMaxAppFileBytes`;
   - the SHA-256 matches the catalog value;
   - a bounded ELF metadata parse succeeds and metadata `id`, `version`, and
     `required_abi` exactly match the catalog entry;
   - `required_abi <= appruntime::kHostAbiVersion`.
3. Any failure or cancellation removes the temporary/part file and leaves existing binaries
   and saves untouched, with an error shown.
4. On success `/Apps` is ensured and `/Apps/<id>.bin` is atomically replaced via
   `Storage.replaceFile()`. Other `/Apps/*.bin` files whose metadata id matches the
   installed id are then removed so duplicates collapse to the canonical path; cleanup
   failures are logged without undoing the successful install.
5. Install and update never modify `/.crosspoint/apps/<id>/`. The `/Apps` listing is
   rescanned and the rows are rebuilt.
6. Update all runs the same sequence in list order and stops on the first failure or
   cancellation, keeping completed updates and reporting which app failed.

## Manage and uninstall

- **Uninstall** removes every `/Apps/*.bin` carrying the matching metadata id (for an
  unmanaged entry, only that file). `/.crosspoint/apps/<id>/` is preserved.
- **Delete app + data** performs the Uninstall removal and recursively removes
  `/.crosspoint/apps/<id>/` only. The id is validated as a safe single path component and
  the store refuses to remove anything outside that prefix. Unscoped ABI v2 apps may have
  written data elsewhere through the unscoped storage API; the store cannot know about
  those files and does not attempt to delete them.
- App data is never deleted as part of an update or plain uninstall. Partial deletion
  failures keep the store usable and are reported.

The cache format and path are documented in [`docs/file-formats.md`](file-formats.md).

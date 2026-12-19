#!/usr/bin/env python3
"""Unit and dry-run tests for the S3 prebuilt artifact cache."""

from __future__ import annotations

import contextlib
import io
import json
import pathlib
import shutil
import sys
import tarfile
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPTS = REPO_ROOT / "scripts"
if str(SCRIPTS) not in sys.path:
    sys.path.insert(0, str(SCRIPTS))

import prebuilt_cache as cache  # noqa: E402
import publish_prebuilt_s3 as publisher  # noqa: E402


def write(root: pathlib.Path, rel: str, data: str | bytes = "x") -> pathlib.Path:
    path = root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    if isinstance(data, str):
        path.write_text(data)
    else:
        path.write_bytes(data)
    return path


def make_repo(root: pathlib.Path) -> None:
    write(root, "platformio.ini", "[crosspoint]\nversion = 2.1.0\n")
    write(root, "platformio.sim.ini", "[env:simulator]\n")
    write(root, "partitions.csv", "nvs,data,nvs,0x9000,0x5000,\n")
    write(root, "boards/x4pro.json", "{}")
    write(root, "src/main.cpp", "int main() { return 0; }\n")
    write(root, "include/a.h", "#define A 1\n")
    write(root, "lib/foo/foo.cpp", "int foo() { return 1; }\n")
    write(root, "sdk/runtime/cp_app_support.cpp", "int cp() { return 1; }\n")
    write(root, "freeink-sdk/inc/sdk.h", "#pragma once\n")
    write(root, "apps/tally/tally.c", "int tally(void) { return 1; }\n")
    write(root, "web-preview/build/build.py", "print('build')\n")
    write(root, "web-preview/build/stubs/x.h", "#pragma once\n")
    write(root, "web-preview/emulator.js", "// emulator\n")
    write(root, "docs/guide.md", "guide\n")
    write(root, "test/test_x.py", "pass\n")
    write(root, "README.md", "readme\n")
    write(root, "scripts/build_html.py", "print('html')\n")
    write(root, "scripts/build_app.py", "print('app')\n")


def make_build_artifacts(root: pathlib.Path) -> None:
    make_repo(root)
    write(root, ".pio/build/project.checksum", "checksum-value")
    write(root, ".pio/build/x4pro-gh_release/firmware.bin", b"app-firmware")
    write(root, ".pio/build/x4pro-gh_release/firmware.factory.bin", b"full-firmware")
    write(root, ".pio/build/simulator_x4_pro/program", b"sim-program")
    write(root, ".pio/build/simulator_x4_pro/src/foo.o", b"firmware-object")
    write(root, ".pio/build/simulator_x4_pro/sim_apps/calculator/Calc.o", b"app-object")
    write(
        root,
        ".pio/build/simulator_x4_pro/src/activities/apps/SimulatorTallyApp.o",
        b"tally-object",
    )
    write(root, ".pio/libdeps/simulator_x4_pro/simulator/src/foo.cpp", "// simulator\n")
    write(root, ".cache/.sconsign313.dblite", b"sconsign")
    objects = root / "web-preview/build/.build/obj"
    objects.mkdir(parents=True, exist_ok=True)
    keys = cache.compute_keys(root)
    for name, source, kind in (
        ("main", "src/main.cpp", "firmware"),
        ("stub", "web-preview/build/stubs/x.h", "firmware"),
        ("ChessApp", "apps/chess/ChessApp.cpp", "app"),
        ("SimulatorTallyApp", "src/activities/apps/SimulatorTallyApp.c", "app"),
    ):
        (objects / f"{name}.o").write_bytes(f"object-{name}".encode())
        meta = {
            "schema": 1,
            "kind": kind,
            "source": source,
            "fingerprint": "f" * 64,
            "preview_key": keys.preview_key,
        }
        if kind == "app":
            meta["apps_key"] = keys.apps_key
        (objects / f"{name}.meta").write_text(
            json.dumps(meta, sort_keys=True) + "\n"
        )
    write(root, "web-preview/emulator/firmware.js", "// js\n")
    write(root, "web-preview/emulator/firmware.wasm", b"wasm")
    write(root, "web-preview/emulator/firmware.data", b"data")
    write(
        root,
        "web-preview/emulator/provenance.json",
        json.dumps(
            {"preview_key": keys.preview_key, "apps_key": keys.apps_key},
            sort_keys=True,
        )
        + "\n",
    )
    write(root, "web-preview/emulator/apps/apps.json", "{}\n")
    write(root, "web-preview/emulator/apps/tally.bin", b"tally")
    write(root, "build/apps/tally.bin", b"tally")


def make_local_bucket(
    root: pathlib.Path,
    bucket_root: pathlib.Path,
    *,
    run_publisher: bool = False,
) -> dict:
    keys = cache.compute_keys(root)
    build_id = "20261219T210000Z-abc1234"
    prefix = f"{cache.PREBUILT_PREFIX}/{keys.firmware_key}/{build_id}"
    package = bucket_root / prefix
    write(package, "firmware/crosspoint-2.1.0-x4pro.bin", b"cached-app")
    write(package, "firmware/crosspoint-2.1.0-x4pro-full.bin", b"cached-full")
    write(package, "firmware/provenance.json", '{"version":"2.1.0"}\n')
    sim_tar = package / "simulator/simulator_x4_pro-build.tar.zst"
    sim_files = root / "build" / "sim-src"
    write(sim_files, "program", b"cached-program")
    write(sim_files, "src/foo.o", b"cached-fw-obj")
    cache.create_tar_zst(
        sim_tar,
        [
            (
                root / "build" / "sim-src",
                ".pio/build/simulator_x4_pro",
            )
        ],
    )
    web_tar = package / "web-preview/web-preview-objects.tar.zst"
    web_files = root / "build" / "web-src"
    write(web_files, "web-preview/build/.build/obj/fw.o", b"cached-web-obj")
    write(
        web_files,
        "web-preview/build/.build/obj/fw.meta",
        json.dumps(
            {
                "schema": 1,
                "kind": "firmware",
                "source": "src/main.cpp",
                "fingerprint": "f" * 64,
                "preview_key": keys.preview_key,
            }
        ),
    )
    write(web_files, "web-preview/emulator/firmware.js", "// cached\n")
    write(web_files, "web-preview/emulator/firmware.wasm", b"wasm")
    write(web_files, "web-preview/emulator/firmware.data", b"data")
    write(web_files, "web-preview/emulator/provenance.json", "{}\n")
    write(web_files, "web-preview/emulator/apps/apps.json", "{}\n")
    cache.create_tar_zst(
        web_tar,
        [
            (web_files / "web-preview/build/.build/obj", "web-preview/build/.build/obj"),
            (web_files / "web-preview/emulator", "web-preview/emulator"),
        ],
    )
    shutil.rmtree(sim_files)
    shutil.rmtree(web_files)

    artifacts = {}
    for name, rel in (
        ("firmware.app", "firmware/crosspoint-2.1.0-x4pro.bin"),
        ("firmware.full", "firmware/crosspoint-2.1.0-x4pro-full.bin"),
        ("firmware.provenance", "firmware/provenance.json"),
        ("simulator.tree", "simulator/simulator_x4_pro-build.tar.zst"),
        ("web-preview.objects", "web-preview/web-preview-objects.tar.zst"),
    ):
        path = package / rel
        artifacts[name] = {
            "key": f"{prefix}/{rel}",
            "size": path.stat().st_size,
            "sha256": cache.sha256_file(path),
        }
    manifest = {
        "schema": 1,
        "firmware_key": keys.firmware_key,
        "preview_key": keys.preview_key,
        "apps_key": keys.apps_key,
        "build_id": build_id,
        "source": {
            "commit": "abc1234",
            "version": "2.1.0",
            "timestamp": "2026-12-19T21:00:00Z",
            "branch": "main",
            "title": "test",
        },
        "artifacts": artifacts,
    }
    manifest_path = package / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    manifest_key = f"{prefix}/manifest.json"
    latest = {
        "schema": 1,
        "firmware_key": keys.firmware_key,
        "preview_key": keys.preview_key,
        "apps_key": keys.apps_key,
        "build_id": build_id,
        "manifest_key": manifest_key,
        "manifest_size": manifest_path.stat().st_size,
        "manifest_sha256": cache.sha256_file(manifest_path),
        "checksums": {
            "manifest.json": f"sha256:{cache.sha256_file(manifest_path)}"
        },
        "source": manifest["source"],
    }
    write(bucket_root, cache.LATEST_KEY, json.dumps(latest, indent=2, sort_keys=True) + "\n")
    return {"prefix": prefix, "manifest": manifest, "latest": latest, "keys": keys}


class KeyComputationTests(unittest.TestCase):
    def test_key_sensitivity(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            make_repo(root)
            base = cache.compute_keys(root)
            self.assertRegex(base.firmware_key, cache.SHA256_RE)
            self.assertRegex(base.preview_key, cache.SHA256_RE)
            self.assertRegex(base.apps_key, cache.SHA256_RE)

            write(root, "apps/tally/tally.c", "int tally(void) { return 2; }\n")
            app_changed = cache.compute_keys(root)
            self.assertEqual(app_changed.firmware_key, base.firmware_key)
            self.assertEqual(app_changed.preview_key, base.preview_key)
            self.assertNotEqual(app_changed.apps_key, base.apps_key)

            write(root, "src/main.cpp", "int main() { return 1; }\n")
            firmware_changed = cache.compute_keys(root)
            self.assertNotEqual(firmware_changed.firmware_key, base.firmware_key)
            self.assertNotEqual(firmware_changed.preview_key, base.preview_key)
            self.assertEqual(firmware_changed.apps_key, app_changed.apps_key)

            write(root, "include/a.h", "#define A 2\n")
            header_changed = cache.compute_keys(root)
            self.assertNotEqual(header_changed.firmware_key, firmware_changed.firmware_key)
            self.assertNotEqual(header_changed.preview_key, firmware_changed.preview_key)

            write(root, "web-preview/build/build.py", "print('build2')\n")
            preview_changed = cache.compute_keys(root)
            self.assertEqual(preview_changed.firmware_key, header_changed.firmware_key)
            self.assertNotEqual(preview_changed.preview_key, header_changed.preview_key)
            self.assertEqual(preview_changed.apps_key, header_changed.apps_key)

            write(root, "docs/guide.md", "docs changed\n")
            write(root, "test/test_x.py", "# changed\n")
            write(root, "README.md", "readme changed\n")
            docs_changed = cache.compute_keys(root)
            self.assertEqual(docs_changed, preview_changed)


class ValidationTests(unittest.TestCase):
    def test_unsafe_keys_rejected(self) -> None:
        for bad in (
            "firmwares/prebuilt/../secret",
            "firmwares/prebuilt//x",
            "/firmwares/prebuilt/x",
            "firmwares/prebuilt/x/..",
            "firmwares/prebuilt/x\\y",
            "firmwares/prebuilt/x/\x01",
            "firmwares/firmware/2.1.0/x",
            "firmwares/prebuilt/",
            "",
        ):
            with self.subTest(key=bad):
                with self.assertRaises(cache.PrebuiltError):
                    cache.validate_prebuilt_key(bad)
        for bad_id in ("../bad", "a/b", "..", "bad id", ""):
            with self.subTest(build_id=bad_id):
                with self.assertRaises(cache.PrebuiltError):
                    cache.validate_build_id(bad_id)

    def test_latest_rejects_traversal_manifest_key(self) -> None:
        latest = {
            "schema": 1,
            "firmware_key": "a" * 64,
            "preview_key": "b" * 64,
            "apps_key": "c" * 64,
            "build_id": "20261219T210000Z-abc1234",
            "manifest_key": "firmwares/prebuilt/../manifest.json",
            "manifest_size": 1,
            "manifest_sha256": "d" * 64,
            "source": {},
        }
        with self.assertRaises(cache.PrebuiltError):
            cache.validate_latest(latest)


class TarSafetyTests(unittest.TestCase):
    def test_archive_roundtrip_and_safe_extraction(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "src"
            write(src, ".pio/build/simulator_x4_pro/program", b"program")
            archive = root / "build.tar.zst"
            cache.create_tar_zst(
                archive,
                [(src / ".pio/build/simulator_x4_pro", ".pio/build/simulator_x4_pro")],
            )
            self.assertIn(
                ".pio/build/simulator_x4_pro/program",
                cache.list_tar_zst_members(archive),
            )
            dest = root / "dest"
            extracted = cache.safe_extract_tar(archive, dest)
            self.assertEqual(extracted, [".pio/build/simulator_x4_pro/program"])
            self.assertEqual(
                (dest / ".pio/build/simulator_x4_pro/program").read_bytes(),
                b"program",
            )

    def test_rejects_traversal_absolute_symlink_and_disallowed_paths(self) -> None:
        cases = [
            ("../evil", tarfile.REGTYPE, b"evil", ""),
            ("/tmp/evil", tarfile.REGTYPE, b"evil", ""),
            ("src/main.cpp", tarfile.REGTYPE, b"evil", ""),
            (".pio/build/simulator_x4_pro/link", tarfile.SYMTYPE, b"", "/etc/passwd"),
        ]
        for name, member_type, payload, linkname in cases:
            with tempfile.TemporaryDirectory() as tmp:
                root = pathlib.Path(tmp)
                raw = root / "bad.tar"
                with tarfile.open(raw, "w") as tar:
                    info = tarfile.TarInfo(name)
                    info.type = member_type
                    info.linkname = linkname
                    if member_type == tarfile.REGTYPE:
                        info.size = len(payload)
                        tar.addfile(info, io.BytesIO(payload))
                    else:
                        tar.addfile(info)
                archive = root / "bad.tar.zst"
                cache.compress_zstd(raw, archive)
                with self.subTest(name=name):
                    with self.assertRaises(cache.PrebuiltError):
                        cache.safe_extract_tar(archive, root / "dest")
                    self.assertFalse((root.parent / "evil").exists())


class PublishDryRunTests(unittest.TestCase):
    def test_dry_run_layout_manifest_and_ordering(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp) / "repo"
            stage = pathlib.Path(tmp) / "stage"
            make_build_artifacts(root)
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                code = publisher.main(
                    [
                        "--root",
                        str(root),
                        "--version",
                        "2.1.0",
                        "--commit",
                        "abcdef1234567890",
                        "--timestamp",
                        "2026-12-19T21:00:00Z",
                        "--title",
                        "Test build",
                        "--git-ref",
                        "refs/heads/main",
                        "--stage-dir",
                        str(stage),
                        "--dry-run",
                        "--latest",
                    ]
                )
            self.assertEqual(code, 0)
            stdout = output.getvalue()
            keys = cache.compute_keys(root)
            build_id = "20261219T210000Z-abcdef1"
            package = (
                stage
                / "firmwares"
                / "prebuilt"
                / keys.firmware_key
                / build_id
            )
            manifest = json.loads((package / "manifest.json").read_text())
            self.assertEqual(manifest["firmware_key"], keys.firmware_key)
            self.assertEqual(manifest["preview_key"], keys.preview_key)
            self.assertEqual(manifest["apps_key"], keys.apps_key)
            self.assertEqual(manifest["source"]["version"], "2.1.0")
            self.assertEqual(manifest["source"]["commit"], "abcdef1234567890")
            self.assertEqual(manifest["source"]["title"], "Test build")
            for name in (
                "firmware.app",
                "firmware.full",
                "firmware.provenance",
                "simulator.tree",
                "web-preview.objects",
            ):
                entry = manifest["artifacts"][name]
                self.assertTrue(entry["key"].startswith(f"firmwares/prebuilt/{keys.firmware_key}/{build_id}/"))
                self.assertEqual(
                    entry["sha256"],
                    cache.sha256_file(stage / entry["key"]),
                )
            self.assertTrue((package / "firmware/crosspoint-2.1.0-x4pro.bin").is_file())
            self.assertTrue(
                (package / "firmware/crosspoint-2.1.0-x4pro-full.bin").is_file()
            )
            self.assertTrue((package / "firmware/provenance.json").is_file())
            latest = json.loads((stage / cache.LATEST_KEY).read_text())
            self.assertEqual(latest["build_id"], build_id)
            self.assertEqual(
                latest["manifest_key"],
                f"firmwares/prebuilt/{keys.firmware_key}/{build_id}/manifest.json",
            )
            self.assertEqual(
                latest["manifest_sha256"],
                cache.sha256_file(package / "manifest.json"),
            )
            self.assertTrue((stage / latest["manifest_key"]).is_file())

            sim_members = cache.list_tar_zst_members(
                package / "simulator/simulator_x4_pro-build.tar.zst"
            )
            self.assertIn(".pio/build/simulator_x4_pro/program", sim_members)
            self.assertIn(".pio/build/simulator_x4_pro/src/foo.o", sim_members)
            self.assertIn(".pio/libdeps/simulator_x4_pro/simulator/src/foo.cpp", sim_members)
            self.assertIn(".pio/build/project.checksum", sim_members)
            self.assertIn(".cache/.sconsign313.dblite", sim_members)
            self.assertFalse(any("/sim_apps/" in m for m in sim_members))
            self.assertNotIn(
                ".pio/build/simulator_x4_pro/src/activities/apps/SimulatorTallyApp.o",
                sim_members,
            )

            web_members = cache.list_tar_zst_members(
                package / "web-preview/web-preview-objects.tar.zst"
            )
            self.assertIn("web-preview/build/.build/obj/main.o", web_members)
            self.assertIn("web-preview/build/.build/obj/main.meta", web_members)
            self.assertIn("web-preview/emulator/firmware.js", web_members)
            self.assertIn("web-preview/emulator/apps/apps.json", web_members)
            self.assertNotIn("web-preview/build/.build/obj/ChessApp.o", web_members)
            self.assertNotIn("web-preview/build/.build/obj/SimulatorTallyApp.o", web_members)

            latest_marker = f"would update {cache.LATEST_KEY} last"
            self.assertIn(latest_marker, stdout)
            self.assertLess(
                stdout.index(manifest["artifacts"]["web-preview.objects"]["key"]),
                stdout.index(latest_marker),
            )
            self.assertLess(
                stdout.index(manifest["artifacts"]["simulator.tree"]["key"]),
                stdout.index(latest_marker),
            )

            # Non-main refs must never stage/update latest.json.
            stage2 = pathlib.Path(tmp) / "stage2"
            err = io.StringIO()
            with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
                code2 = publisher.main(
                    [
                        "--root",
                        str(root),
                        "--version",
                        "2.1.0",
                        "--commit",
                        "abcdef1234567890",
                        "--timestamp",
                        "2026-12-19T21:00:00Z",
                        "--git-ref",
                        "refs/heads/aglio/card-39",
                        "--stage-dir",
                        str(stage2),
                        "--dry-run",
                        "--latest",
                    ]
                )
            self.assertNotEqual(code2, 0)
            self.assertIn("non-main", err.getvalue())
            self.assertFalse((stage2 / cache.LATEST_KEY).is_file())

    def test_upload_ordering_objects_before_pointer(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp) / "repo"
            stage = pathlib.Path(tmp) / "stage"
            make_build_artifacts(root)
            with contextlib.redirect_stdout(io.StringIO()):
                package = publisher.stage_package(
                    root=root,
                    version="2.1.0",
                    commit="abc1234",
                    timestamp="2026-12-19T21:00:00Z",
                    build_id="20261219T210000Z-abc1234",
                    stage_root=stage,
                )

            class FakeS3:
                def __init__(self) -> None:
                    self.puts: list[str] = []

                def put_object(self, **kwargs):
                    self.puts.append(kwargs["Key"])
                    return {}

            fake = FakeS3()
            uploaded = publisher.publish_package(
                package,
                s3=fake,
                bucket="secret-bucket",
                update_latest=True,
                log=lambda *_: None,
            )
            self.assertEqual(uploaded[-1], cache.LATEST_KEY)
            self.assertEqual(fake.puts[-1], cache.LATEST_KEY)
            self.assertTrue(all(k.startswith("firmwares/prebuilt/") for k in fake.puts))
            self.assertEqual(len([k for k in fake.puts if not k.endswith("latest.json")]), len(package.upload_keys))


class RestoreTests(unittest.TestCase):
    def test_download_all_is_idempotent_and_restores_ignored_paths(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp) / "repo"
            bucket = pathlib.Path(tmp) / "bucket"
            make_repo(root)
            make_local_bucket(root, bucket)
            logs: list[str] = []
            self.assertEqual(
                cache.download_cache(
                    profile="all", root=root, local_bucket=bucket, log=logs.append
                ),
                0,
            )
            self.assertTrue(
                (root / "build/prebuilt/firmware/crosspoint-2.1.0-x4pro.bin").is_file()
            )
            self.assertTrue((root / "build/prebuilt/firmware/.prebuilt-cache.json").is_file())
            self.assertEqual(
                (root / ".pio/build/simulator_x4_pro/program").read_bytes(),
                b"cached-program",
            )
            self.assertTrue((root / ".pio/build/simulator_x4_pro/.prebuilt-cache.json").is_file())
            self.assertEqual(
                (root / "web-preview/build/.build/obj/fw.o").read_bytes(),
                b"cached-web-obj",
            )
            self.assertTrue((root / "web-preview/emulator/firmware.js").is_file())
            self.assertTrue((root / "web-preview/build/.build/cache.json").is_file())

            logs.clear()
            self.assertEqual(
                cache.download_cache(
                    profile="all", root=root, local_bucket=bucket, log=logs.append
                ),
                0,
            )
            joined = "\n".join(logs)
            self.assertIn("firmware already restored", joined)
            self.assertIn("simulator build tree already restored", joined)
            self.assertIn("web-preview objects already restored", joined)

    def test_checksum_mismatch_rejected_before_extract(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp) / "repo"
            bucket = pathlib.Path(tmp) / "bucket"
            make_repo(root)
            info = make_local_bucket(root, bucket)
            # Corrupt the downloaded firmware object after manifest checksums.
            (bucket / info["manifest"]["artifacts"]["firmware.app"]["key"]).write_bytes(
                b"xxxxxxxxxx"
            )
            logs: list[str] = []
            code = cache.download_cache(
                profile="firmware", root=root, local_bucket=bucket, log=logs.append
            )
            self.assertEqual(code, 3)
            self.assertIn("checksum mismatch", "\n".join(logs))
            self.assertFalse((root / "build/prebuilt/firmware/crosspoint-2.1.0-x4pro.bin").exists())

    def test_missing_latest_and_firmware_key_mismatch_refuse_restore(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp) / "repo"
            bucket = pathlib.Path(tmp) / "bucket"
            make_repo(root)
            logs: list[str] = []
            code = cache.download_cache(
                profile="firmware", root=root, local_bucket=bucket, log=logs.append
            )
            self.assertEqual(code, 3)
            self.assertIn("fallback full-build commands", "\n".join(logs))

            make_local_bucket(root, bucket)
            write(root, "src/main.cpp", "int main() { return 99; }\n")
            logs.clear()
            code = cache.download_cache(
                profile="all", root=root, local_bucket=bucket, log=logs.append
            )
            self.assertEqual(code, 3)
            text = "\n".join(logs)
            self.assertIn("firmware-key mismatch", text)
            self.assertIn("pio run -e simulator_x4_pro", text)
            self.assertFalse((root / "build/prebuilt/firmware").exists())
            self.assertFalse((root / ".pio/build/simulator_x4_pro").exists())

    def test_preview_key_mismatch_refuses_preview_but_not_simulator(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp) / "repo"
            bucket = pathlib.Path(tmp) / "bucket"
            make_repo(root)
            make_local_bucket(root, bucket)
            write(root, "web-preview/build/build.py", "print('changed')\n")
            logs: list[str] = []
            code = cache.download_cache(
                profile="web-preview", root=root, local_bucket=bucket, log=logs.append
            )
            self.assertEqual(code, 3)
            self.assertIn("preview-key mismatch", "\n".join(logs))
            self.assertFalse((root / "web-preview/build/.build/obj/fw.o").exists())

            logs.clear()
            code = cache.download_cache(
                profile="simulator", root=root, local_bucket=bucket, log=logs.append
            )
            self.assertEqual(code, 0)
            self.assertTrue((root / ".pio/build/simulator_x4_pro/program").is_file())


if __name__ == "__main__":
    unittest.main()

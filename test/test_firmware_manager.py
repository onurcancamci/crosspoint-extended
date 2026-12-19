"""Firmware manager and preview title regression checks."""

import importlib.util
import json
import os
from pathlib import Path
import struct
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


def load_module(name, relative_path):
    spec = importlib.util.spec_from_file_location(name, ROOT / relative_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


manager = load_module("firmware_manager", "scripts/firmware_manager.py")
build = load_module("web_preview_build", "web-preview/build/build.py")
publish = load_module("web_preview_publish", "web-preview/publish.py")


def preview_object(build_id, size=10, modified="2026-12-18T10:00:00Z"):
    return {
        "key": f"firmwares/web-preview/{build_id}/index.html",
        "size": size,
        "last_modified": modified,
        "etag": "etag",
    }


class FirmwareManagerTitleTest(unittest.TestCase):
    def test_descriptive_manifest_title_wins(self):
        build_id = "20261218T105158Z-b23b399"
        manifest = {
            "builds": [
                {
                    "build_id": build_id,
                    "title": "Vendor full Toybox framework into app SDK (#19)",
                    "version": "web-b23b399",
                    "git_sha": "b23b399c3286ad9f092738f7e8625019837c5da7",
                    "short_sha": "b23b399",
                    "built_at": "2026-12-18T10:51:58Z",
                }
            ]
        }
        groups = manager.build_groups([preview_object(build_id)], manifest)
        group = next(item for item in groups if item["kind"] == "web-preview")
        self.assertEqual(group["title"], "Vendor full Toybox framework into app SDK (#19)")

    def test_legacy_version_title_uses_provenance_or_commit_subject(self):
        build_id = "20261216T192216Z-09b8d69"
        manifest = {
            "builds": [
                {
                    "build_id": build_id,
                    "title": "web-09b8d69",
                    "version": "web-09b8d69",
                    "commit_subject": "Run bundled Tally in simulator and browser preview",
                    "short_sha": "09b8d69",
                    "built_at": "2026-12-16T19:22:16Z",
                }
            ]
        }
        groups = manager.build_groups([preview_object(build_id)], manifest)
        group = next(item for item in groups if item["kind"] == "web-preview")
        self.assertEqual(group["title"], "Run bundled Tally in simulator and browser preview")

    def test_latest_row_uses_copied_build_title_and_source(self):
        build_id = "20261218T105158Z-b23b399"
        objects = [
            preview_object(build_id),
            {
                "key": "firmwares/web-preview/latest/index.html",
                "size": 10,
                "last_modified": "2026-12-18T10:56:24Z",
                "etag": "etag",
            },
        ]
        manifest = {
            "builds": [
                {
                    "build_id": build_id,
                    "title": "Vendor full Toybox framework into app SDK (#19)",
                    "version": "web-b23b399",
                    "short_sha": "b23b399",
                    "built_at": "2026-12-18T10:51:58Z",
                }
            ]
        }
        groups = manager.build_groups(
            objects,
            manifest,
            latest_provenance={"build_id": build_id, "title": "main", "version": "web-b23b399"},
        )
        latest = next(item for item in groups if item["kind"] == "web-preview-latest")
        self.assertEqual(latest["title"], "Vendor full Toybox framework into app SDK (#19)")
        self.assertEqual(latest["source_build_id"], build_id)
        self.assertNotEqual(latest["title"], "latest")


class PreviewTitleTest(unittest.TestCase):
    def test_branch_title_is_used_for_card_branches(self):
        self.assertEqual(
            build.preview_title(
                None,
                "web-09b8d69",
                branch="aglio/card-26-firmware-versions-name-issue",
                subject="ignored",
            ),
            "aglio/card-26-firmware-versions-name-issue",
        )

    def test_main_or_detached_uses_commit_subject(self):
        self.assertEqual(
            build.preview_title(None, "web-b23b399", branch="main", subject="Vendor Toybox framework"),
            "Vendor Toybox framework",
        )
        self.assertEqual(
            build.preview_title(None, "web-b23b399", branch="HEAD", subject="Vendor Toybox framework"),
            "Vendor Toybox framework",
        )

    def test_explicit_title_override_wins(self):
        old = os.environ.get("WEB_PREVIEW_TITLE")
        try:
            os.environ["WEB_PREVIEW_TITLE"] = "Card 26 preview"
            self.assertEqual(
                build.preview_title(None, "web-b23b399", branch="main", subject="ignored"),
                "Card 26 preview",
            )
            self.assertEqual(
                build.preview_title("CLI title", "web-b23b399", branch="main", subject="ignored"),
                "CLI title",
            )
        finally:
            if old is None:
                os.environ.pop("WEB_PREVIEW_TITLE", None)
            else:
                os.environ["WEB_PREVIEW_TITLE"] = old

    def test_publish_title_rejects_generic_codes(self):
        self.assertEqual(publish.meaningful_title("main", build_id="b", version="web-b23b399"), "")
        self.assertEqual(publish.meaningful_title("web-b23b399", build_id="b", version="web-b23b399"), "")
        self.assertEqual(
            publish.meaningful_title("Vendor Toybox framework", build_id="b", version="web-b23b399"),
            "Vendor Toybox framework",
        )




def app_fixture_bytes(app_id="tally", name="Tally", version=1, required_abi=2):
    """Build a minimal Xtensa ET_REL ELF carrying .crosspoint_app metadata."""
    section_names = b"\0.crosspoint_app\0.shstrtab\0"
    metadata = struct.pack(
        "<IHHI32s48s",
        0x50415043,
        92,
        version,
        required_abi,
        app_id.encode("ascii"),
        name.encode("utf-8"),
    )
    metadata_offset = 52
    shstrtab_offset = metadata_offset + len(metadata)
    section_table_offset = shstrtab_offset + len(section_names)

    header = bytearray(52)
    header[:16] = b"\x7fELF" + bytes((1, 1, 1, 0)) + bytes(8)
    struct.pack_into(
        "<HHIIIIIHHHHHH",
        header,
        16,
        1,  # ET_REL
        94,  # EM_XTENSA
        1,
        0,
        0,
        section_table_offset,
        0,
        52,
        0,
        0,
        40,
        3,
        2,  # .shstrtab is section 2
    )
    sections = b"".join(
        (
            bytes(40),
            struct.pack(
                "<IIIIIIIIII",
                section_names.index(b".crosspoint_app"),
                1,  # SHT_PROGBITS
                0,
                0,
                metadata_offset,
                len(metadata),
                0,
                0,
                4,
                0,
            ),
            struct.pack(
                "<IIIIIIIIII",
                section_names.index(b".shstrtab"),
                3,  # SHT_STRTAB
                0,
                0,
                shstrtab_offset,
                len(section_names),
                0,
                0,
                1,
                0,
            ),
        )
    )
    return bytes(header) + metadata + section_names + sections


class PreviewAppsTest(unittest.TestCase):
    def test_stage_apps_reads_metadata_and_writes_manifest(self):
        with tempfile.TemporaryDirectory() as tmp:
            apps_dir = Path(tmp) / "apps"
            apps_dir.mkdir()
            source = apps_dir / "tally.bin"
            source.write_bytes(app_fixture_bytes())
            out_dir = Path(tmp) / "out"
            entries = build.stage_apps(apps_dir, out_dir)
            self.assertEqual(len(entries), 1)
            entry = entries[0]
            self.assertEqual(entry["id"], "tally")
            self.assertEqual(entry["name"], "Tally")
            self.assertEqual(entry["version"], 1)
            self.assertEqual(entry["required_abi"], 2)
            self.assertEqual(entry["file"], "tally.bin")
            self.assertEqual(entry["size"], source.stat().st_size)
            self.assertTrue((out_dir / "tally.bin").is_file())
            manifest = json.loads((out_dir / "apps.json").read_text())
            self.assertEqual(manifest["schema"], 1)
            self.assertEqual(manifest["apps"], entries)

    def test_stage_apps_rejects_non_app_and_duplicate_ids(self):
        with tempfile.TemporaryDirectory() as tmp:
            apps = Path(tmp) / "apps"
            apps.mkdir()
            (apps / "broken.bin").write_bytes(b"not an elf")
            with self.assertRaises(SystemExit):
                build.stage_apps(apps, Path(tmp) / "out")
            (apps / "broken.bin").unlink()
            fixture = app_fixture_bytes()
            (apps / "a.bin").write_bytes(fixture)
            (apps / "b.bin").write_bytes(fixture)
            with self.assertRaises(SystemExit):
                build.stage_apps(apps, Path(tmp) / "out")

    def test_publish_copy_build_includes_apps_assets(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "source"
            source.mkdir()
            for name in ("index.html", "emulator.js", "sdcard.js", "apps.js"):
                (source / name).write_text(name)
            emulator = root / "emulator"
            (emulator / "apps").mkdir(parents=True)
            for name in ("firmware.js", "firmware.wasm", "firmware.data", "provenance.json"):
                (emulator / name).write_text(name)
            (emulator / "apps" / "apps.json").write_text('{"schema": 1, "apps": []}')
            (emulator / "apps" / "tally.bin").write_bytes(b"app")
            destination = root / "published"
            old_emulator = publish.EMULATOR
            publish.EMULATOR = emulator
            try:
                publish.copy_build(source, destination)
            finally:
                publish.EMULATOR = old_emulator
            self.assertEqual((destination / "apps.js").read_text(), "apps.js")
            self.assertEqual(
                (destination / "emulator" / "apps" / "apps.json").read_text(),
                '{"schema": 1, "apps": []}',
            )
            self.assertEqual((destination / "emulator" / "apps" / "tally.bin").read_bytes(), b"app")


if __name__ == "__main__":
    unittest.main()

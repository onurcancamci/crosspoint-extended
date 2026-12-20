"""App Store catalog generator tests against staged app metadata."""

import hashlib
import importlib.util
import json
import struct
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
SCRIPT_PATH = REPO_ROOT / "scripts" / "generate_app_catalog.py"
SPEC = importlib.util.spec_from_file_location("generate_app_catalog", SCRIPT_PATH)
generate_app_catalog = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(generate_app_catalog)

META_MAGIC = 0x50415043
META_WIRE_SIZE = 92


def make_fake_app(app_id, name, version, required_abi, padding=b""):
    """Build a minimal ELF32 Xtensa ET_REL object with .crosspoint_app metadata."""
    id_bytes = app_id.encode("ascii") + b"\0"
    name_bytes = name.encode("utf-8") + b"\0"
    metadata = struct.pack(
        "<IHHI32s48s",
        META_MAGIC,
        META_WIRE_SIZE,
        version,
        required_abi,
        id_bytes.ljust(32, b"\0"),
        name_bytes.ljust(48, b"\0"),
    )
    if padding:
        metadata += padding

    shstrtab = b"\0.shstrtab\0.crosspoint_app\0"
    shstr_name_off = 1
    meta_name_off = shstrtab.index(b".crosspoint_app")

    ehdr_size = 52
    shoff = ehdr_size
    shnum = 3
    shstrtab_off = shoff + shnum * 40
    meta_off = shstrtab_off + len(shstrtab)
    total_size = meta_off + len(metadata)

    buf = bytearray(total_size)
    # ELF32 little-endian header.
    buf[0:4] = b"\x7fELF"
    buf[4] = 1  # ELFCLASS32
    buf[5] = 1  # ELFDATA2LSB
    buf[6] = 1
    struct.pack_into("<HHIIIIIHHHHHH", buf, 16, 1, 94, 1, 0, 0, shoff, 0, ehdr_size, 0, 0, 40, shnum, 1)

    # Section 0: NULL. Section 1: .shstrtab. Section 2: .crosspoint_app.
    struct.pack_into(
        "<IIIIIIIIII", buf, shoff + 40, shstr_name_off, 3, 0, 0, shstrtab_off, len(shstrtab), 0, 0, 1, 0
    )
    struct.pack_into(
        "<IIIIIIIIII", buf, shoff + 80, meta_name_off, 1, 2, 0, meta_off, len(metadata), 0, 0, 4, 1
    )
    buf[shstrtab_off : shstrtab_off + len(shstrtab)] = shstrtab
    buf[meta_off : meta_off + len(metadata)] = metadata
    return bytes(buf)


APP_SPECS = {
    "tally": ("Tally", 1, 2),
    "calculator": ("Calculator", 1, 2),
    "chess": ("Chess", 2, 2),
    "sudoku": ("Sudoku", 1, 2),
    "backgammon": ("Backgammon", 1, 2),
}


class AppCatalogGeneratorTest(unittest.TestCase):
    def test_generates_entries_for_all_required_release_apps(self):
        required_apps = generate_app_catalog.validate_release_apps.REQUIRED_APPS
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            assets = root / "assets"
            assets.mkdir()
            written = {}
            for app_id in required_apps:
                name, version, abi = APP_SPECS.get(app_id, (app_id.title(), 1, 2))
                asset_name = f"{app_id}-abi{abi}-{version}.bin"
                raw = make_fake_app(app_id, name, version, abi, padding=bytes([len(app_id)]) * (40 + len(app_id)))
                (assets / asset_name).write_bytes(raw)
                written[app_id] = (asset_name, raw, name, version, abi)

            catalog = generate_app_catalog.generate_catalog(assets, "1.0.42", "onurcancamci/crosspoint-extended")
            self.assertEqual(catalog["schema"], 1)
            self.assertEqual(len(catalog["apps"]), len(required_apps))
            by_id = {entry["id"]: entry for entry in catalog["apps"]}
            self.assertEqual(set(by_id), set(required_apps))

            for app_id, (asset_name, raw, name, version, abi) in written.items():
                entry = by_id[app_id]
                self.assertEqual(entry["name"], name)
                self.assertEqual(entry["version"], version)
                self.assertEqual(entry["required_abi"], abi)
                self.assertEqual(entry["size"], len(raw))
                self.assertEqual(entry["sha256"], hashlib.sha256(raw).hexdigest())
                self.assertEqual(
                    entry["download_url"],
                    "https://github.com/onurcancamci/crosspoint-extended/releases/download/1.0.42/"
                    + asset_name,
                )
                self.assertTrue(entry["download_url"].startswith("https://"))
                generate_app_catalog.validate_entry(entry, 4 * 1024 * 1024)

            output = root / "apps.json"
            output.write_text(json.dumps(catalog), encoding="utf-8")
            self.assertEqual(json.loads(output.read_text(encoding="utf-8")), catalog)

    def test_rejects_duplicate_ids(self):
        with tempfile.TemporaryDirectory() as tmp:
            assets = Path(tmp)
            raw = make_fake_app("calculator", "Calculator", 1, 2)
            (assets / "calculator-abi2-1.bin").write_bytes(raw)
            (assets / "calculator-duplicate-abi2-1.bin").write_bytes(raw)
            with self.assertRaises(ValueError):
                generate_app_catalog.generate_catalog(assets, "1.0.42")


if __name__ == "__main__":
    unittest.main()

"""Run with python tools/test_check_kit056.py SDK_PATH."""
import base64
from contextlib import redirect_stdout
from hashlib import sha256
from io import StringIO
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

from check_kit056 import audit

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(sys.argv.pop(1)).resolve()))
from tooling import projects as pr
from tooling.machines.layout import layout_document


class BackupCheck(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.song = self.root / "backup.xy"
        self.song.write_bytes(b"synthetic project binding")
        self.side = self.song.with_suffix(".oxy")
        self.original = self.root / "old.json"
        self.saved = {"choir": {"engine": 130, "page": 90}, "conductor": {"engine": 224, "page": 170},
                      "tapechar": {"effect": 11, "page": 21}, "scalechord": {"player": 15, "page": 220}}
        self.target = {"fmchoir": {"engine": 125, "page": 251}, "fmconductor": {"engine": 75, "page": 252},
                       "tapechar": {"effect": 28, "page": 21}, "scalechord": self.saved["scalechord"]}
        self.save()
        self.build()

    def save(self):
        self.side.write_bytes(pr.companion(self.song.read_bytes(), self.saved))
        self.original.write_text(json.dumps(layout_document(self.saved)), encoding="utf-8")

    def build(self, linked=None):
        report = {"target": pr.config()["id"], "linked": list(self.target) if linked is None else linked}
        (self.root / "verification.json").write_text(json.dumps(report), encoding="utf-8")
        (self.root / "layout.json").write_text(json.dumps(layout_document(self.target)), encoding="utf-8")

    def report(self, original=True):
        before = {p: p.read_bytes() for p in self.root.rglob("*") if p.is_file()}
        text = StringIO()
        try:
            with redirect_stdout(text):
                code = audit(pr, self.song, self.root, self.original if original else None)
            return code, text.getvalue()
        finally:
            self.assertEqual(before, {p: p.read_bytes() for p in self.root.rglob("*") if p.is_file()})

    def test_renamed_and_remapped(self):
        code, text = self.report()
        self.assertEqual(code, 1)
        self.assertEqual(text.count("falls back to Prism"), 2)
        self.assertIn("tapechar (effect 11) maps to effect 28", text)
        self.assertIn("scalechord retains player 15", text)

    def test_same_name_collision_and_unlinked_reservation(self):
        self.target["choir"] = self.saved["choir"]
        self.build(["choir", "fmconductor"])
        _, text = self.report()
        self.assertIn("not the Kit 056 port", text)
        self.assertIn("Destination lacks fmchoir", text)
        self.assertIn("falls back to no effect", text)
        self.assertIn("player 15 changed or is missing", text)

    def test_conductor_song_record(self):
        _, text = self.report()
        self.assertIn("No readable Conductor", text)
        for version, size in [(2, 188), (3, 188), (4, 200), (4, 188), (5, 200)]:
            with self.subTest(version=version, size=size):
                record = (0x434E4430 + version).to_bytes(4, "little") + bytes(size - 4)
                self.side.write_bytes(pr.companion(self.song.read_bytes(), self.saved, kept={"conductor": record}))
                code, text = self.report()
                self.assertEqual(code, 1)
                self.assertIn("before closing", text)
                if (version, size) in [(4, 188), (5, 200)]:
                    self.assertIn("Unknown Conductor", text)
                else:
                    self.assertIn(f"{size}-byte Conductor record", text)

    def test_bad_companion(self):
        self.song.write_bytes(b"different project")
        with self.assertRaises(ValueError):
            self.report()
        self.side.unlink()
        with self.assertRaises(ValueError):
            self.report()

    def test_conflicting_layouts(self):
        self.original.write_text(json.dumps(layout_document(self.target)), encoding="utf-8")
        with self.assertRaises(ValueError):
            self.report()
        self.build(["unknown"])
        with self.assertRaises(ValueError):
            self.report(False)

    def test_duplicate_number(self):
        self.saved["conductor"] = self.saved["choir"]
        self.save()
        self.assertEqual(self.report()[1].count("falls back to Prism"), 2)
        self.target["fmchoir"] = self.target["fmconductor"]
        self.build()
        with self.assertRaises(ValueError):
            self.report()

    def test_reserved_numbers(self):
        for name, key, number in (("tapechar", "effect", 0), ("scalechord", "player", 0),
                                  ("fmchoir", "engine", 18), ("fmconductor", "page", 0)):
            with self.subTest(key=key):
                valid = self.target[name][key]
                self.target[name][key] = number
                self.build()
                with self.assertRaises(ValueError):
                    self.report()
                self.target[name][key] = valid
        self.target["unused"] = {"effect": 0, "page": 21}
        self.build(["fmchoir", "fmconductor", "tapechar", "scalechord"])
        self.assertIn("maps to effect 28", self.report()[1])

    def test_fixed_owner(self):
        self.target["tapechar"] = {"effect": 1, "page": 21}
        self.build()
        with self.assertRaises(ValueError):
            self.report()
        self.target["ringmod"] = self.target.pop("tapechar")
        self.build()
        self.assertIn("falls back to no effect", self.report()[1])

    def test_player_part(self):
        doc = pr.parse(self.side.read_bytes())
        doc["sections"][pr.PARTS] = {"version": 1, "players": {"bytes": 1, "crc32": "00000000"}}
        self.side.write_bytes(pr.canonical(doc))
        self.assertIn("file is missing", self.report()[1])
        part = pr.part_path(self.song)
        part.write_bytes(b"x")
        self.assertIn("file is stale", self.report()[1])
        part.write_bytes(bytes(256 * 1024 + 1))
        with self.assertRaises(ValueError):
            self.report()

    def native_files(self):
        target = pr.config()["id"]
        binary = b"test module"
        module = b"test object"
        os_data = b"test candidate"
        report = {"target": target, "linked": list(self.target), "elf_sha256": sha256(module).hexdigest(),
                  "module_sha256": sha256(binary).hexdigest()}
        files = {"analysis/module.elf": module, "analysis/module.bin": binary, "candidate/os.ldr": os_data,
                 "analysis/compile-report.json": json.dumps(report).encode()}
        for name, data in files.items():
            path = self.root / name
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(data)
        manifest = {"target": target, "files": {k: sha256(v).hexdigest() for k, v in files.items()}}
        (self.root / "manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
        verification = {"target": target, "linked": list(self.target), "os_sha256": sha256(os_data).hexdigest(),
                        "fresh_source_rebuild_matches": True, "original_entry_preserved": True}
        (self.root / "verification.json").write_text(json.dumps(verification), encoding="utf-8")
        symbols = {}
        for name, row in self.target.items():
            for key, value in row.items():
                suffix = {"effect": "fx", "page": "fx_page"}.get(key, key) if "effect" in row else key
                symbols[name + "_" + suffix + "_id"] = {"value": value}
        return symbols

    def test_compiled_assignments(self):
        symbols = self.native_files()
        with patch("tooling.formats.elf32", return_value=({}, symbols)):
            self.assertIn("retains player 15", self.report()[1])
            for key in ("fmchoir_engine_id", "fmconductor_page_id", "tapechar_fx_id",
                        "tapechar_fx_page_id", "scalechord_player_id"):
                with self.subTest(key=key):
                    symbols[key]["value"] += 1
                    with self.assertRaisesRegex(ValueError, "compiled numbers"):
                        self.report()
                    symbols[key]["value"] -= 1

    def test_mixed_build_files(self):
        self.native_files()
        for name in ("analysis/module.elf", "analysis/module.bin", "analysis/compile-report.json", "candidate/os.ldr"):
            with self.subTest(file=name):
                path = self.root / name
                original = path.read_bytes()
                path.write_bytes(original + b"changed")
                with self.assertRaisesRegex(ValueError, "manifest"):
                    self.report()
                path.write_bytes(original)

    def test_player_state_must_have_a_known_owner(self):
        self.saved = {"tapechar": self.saved["tapechar"], "scalechord": self.saved["scalechord"]}
        self.save()
        doc = pr.parse(self.side.read_bytes())
        entry = {"player": "scalechord", "state": "AQ=="}
        doc["sections"][pr.PLAYERS] = {"version": 1, "tracks": {"2": entry}}
        with patch("tooling.formats.elf32", return_value=({}, self.native_files())):
            self.side.write_bytes(pr.canonical(doc))
            code, text = self.report()
            self.assertEqual(code, 1)
            self.assertIn("Check player capacity", text)
            entry["state"] = base64.b64encode(bytes(4096)).decode()
            self.side.write_bytes(pr.canonical(doc))
            self.assertIn("Check player capacity", self.report()[1])
            entry["player"] = "other"
            self.side.write_bytes(pr.canonical(doc))
            code, text = self.report()
            self.assertEqual(code, 1)
            self.assertIn("Track 3 has state for other", text)
            entry["state"] = "not base64"
            self.side.write_bytes(pr.canonical(doc))
            self.assertIn("cannot read all saved player states", self.report()[1])

    def test_separate_player_state(self):
        self.saved = {"tapechar": self.saved["tapechar"], "scalechord": self.saved["scalechord"]}
        self.save()
        doc = pr.parse(self.side.read_bytes())
        tracks = {"0": {"player": "other", "state": "AQ=="}}
        part = dict(doc, sections={pr.PLAYERS: {"version": 1, "tracks": tracks}})
        raw = pr.canonical(part)
        pr.part_path(self.song).write_bytes(raw)
        doc["sections"][pr.PARTS] = {"version": 1, "players": {"bytes": len(raw), "crc32": "%08x" % zlib.crc32(raw)}}
        self.side.write_bytes(pr.canonical(doc))
        with patch("tooling.formats.elf32", return_value=({}, self.native_files())):
            code, text = self.report()
            self.assertEqual(code, 1)
            self.assertIn("Track 1 has state for other", text)

    def test_inactive_player_copies(self):
        self.saved = {"tapechar": self.saved["tapechar"], "scalechord": self.saved["scalechord"]}
        self.save()
        doc = pr.parse(self.side.read_bytes())
        copy = {"state": "AQIDBA==", "words": "AAABAAAAAgAAAAMAAAAEAAAABQAAAAYAAAAHAAAACAA="}
        section = {"version": 1, "tracks": {}, "kept": {"0": {"probesaved": copy}}}
        with patch("tooling.formats.elf32", return_value=({}, self.native_files())):
            doc["sections"][pr.PLAYERS] = section
            self.side.write_bytes(pr.canonical(doc))
            self.assertIn("inactive player copies", self.report()[1])
            del doc["sections"][pr.PLAYERS]
            raw = pr.canonical(dict(doc, sections={pr.PLAYERS: section}))
            pr.part_path(self.song).write_bytes(raw)
            doc["sections"][pr.PARTS] = {"version": 1, "players": {"bytes": len(raw), "crc32": "%08x" % zlib.crc32(raw)}}
            self.side.write_bytes(pr.canonical(doc))
            code, text = self.report()
            self.assertEqual(code, 1)
            self.assertIn("inactive player copies", text)
            doc["sections"][pr.PARTS] = {"version": 99}
            self.side.write_bytes(pr.canonical(doc))
            self.assertIn("part reference", self.report()[1])

    def test_player_requires_layout(self):
        self.saved = {"tapechar": self.saved["tapechar"], "scalechord": self.saved["scalechord"]}
        self.save()
        self.assertEqual(self.report(False)[0], 1)
        code, text = self.report()
        self.assertEqual(code, 1)
        self.assertIn("Unverified layout", text)
        with patch("tooling.formats.elf32", return_value=({}, self.native_files())):
            self.assertEqual(self.report()[0], 0)


if __name__ == "__main__":
    unittest.main()

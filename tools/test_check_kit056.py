"""Run with python tools/test_check_kit056.py SDK_PATH."""
from contextlib import redirect_stdout
from io import StringIO
import json
from pathlib import Path
import sys
import tempfile
import unittest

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
        before = {p: p.read_bytes() for p in self.root.iterdir()}
        text = StringIO()
        try:
            with redirect_stdout(text):
                code = audit(pr, self.song, self.root, self.original if original else None)
            return code, text.getvalue()
        finally:
            self.assertEqual(before, {p: p.read_bytes() for p in self.root.iterdir()})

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

    def test_player_requires_layout(self):
        self.saved = {"tapechar": self.saved["tapechar"], "scalechord": self.saved["scalechord"]}
        self.save()
        self.assertEqual(self.report(False)[0], 1)
        self.assertEqual(self.report()[0], 0)


if __name__ == "__main__":
    unittest.main()

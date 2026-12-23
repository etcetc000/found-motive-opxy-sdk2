"""Check each folder's attribution and SDK 2 browser notices without building firmware."""
from pathlib import Path
import sys
from types import SimpleNamespace


ROOT = Path(__file__).resolve().parents[1]


def read(path):
    return path.read_text(encoding="utf-8").strip()


def require_notice(text, expected, name):
    if not expected or " ".join(expected.split()) not in " ".join(text.split()):
        raise ValueError(f"{name} is missing notice text from {expected[:45]!r}.")


def check(notices):
    folders = sorted(p.parent for p in (ROOT / "machines").glob("*/machine.json"))
    if not folders:
        raise ValueError("No machines found.")
    studio = read(ROOT / "LICENSES/Sample-Studio-MIT.txt")
    licenses = [read(ROOT / "LICENSE").split("\nScope.")[0], read(ROOT / "LICENSES/Open-XY-MIT.txt")]
    for folder in folders + [ROOT / "extensions/looper"]:
        name = folder.name
        # The kit writer reads licenses from machine roots only. The recorder
        # also carries its own license for separate distribution.
        local = read(folder / "LICENSE")
        if name == "conductor":
            local += "\n" + read(folder / "vendor/LICENSE")
        text = local if name == "looper" else notices([SimpleNamespace(root=folder, name=name)])
        for license_text in licenses:
            for source in (local, text):
                require_notice(source, license_text.splitlines()[2], name)
                require_notice(source, license_text[license_text.index("Permission is hereby"):], name)
        if name in ("guitar", "groovekit"):
            require_notice(text, read(folder / "SAMPLES-LICENSE.txt"), name)
        if name in ("loopview", "looper"):
            require_notice(text, studio, name)
            require_notice(text, "kristapskristaps", name)
        if name == "conductor":
            require_notice(text, read(folder / "LICENSE"), name)
            require_notice(text, read(ROOT / "CREDITS.md").split("## Conductor")[1].split("## Samples")[0], name)
            require_notice(text, "https://creativecommons.org/licenses/by/4.0/", name)
    print(f"Checked browser notices for {len(folders)} machines and the separate recorder license.")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python tools/check_notices.py SDK_PATH")
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(Path(sys.argv[1]).resolve()))
    from tooling.browser_kit import notices
    check(notices)

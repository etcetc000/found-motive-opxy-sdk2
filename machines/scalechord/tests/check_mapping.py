"""Check the encoder table in an SDK 2 native build."""
from pathlib import Path
import re
import sys


def check_mapping(build):
    source = build / "analysis/scalechord/player_object_scalechord.cpp"
    text = source.read_text(encoding="utf-8")
    match = re.search(r'\bscalechord_screen_ready,\s*\{([^}]+)\}', text)
    if not match or [int(n) for n in match[1].split(",")] != [12, 3, 0, 7, 1, 1, 1, 1]:
        raise SystemExit("Check the player mapping. Scale must use the continuous third encoder.")


if __name__ == "__main__":
    check_mapping(Path(sys.argv[1]))

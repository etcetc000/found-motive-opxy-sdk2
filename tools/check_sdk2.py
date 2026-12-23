"""Run the SDK checks for the SDK 2 machines in this checkout."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys


def main(args):
    root = Path(__file__).resolve().parents[1]
    if not args or args[0] in ("--help", "-h"):
        print("Usage: python tools/check_sdk2.py --list | SDK_PATH [SDK test options]")
        return 0 if args else 2
    selected = []
    for path in sorted((root / "machines").glob("*/machine.json")):
        version = json.loads(path.read_text(encoding="utf-8"))["sdk"]
        if re.match(r"\^?2\.", version):
            selected.append(path.parent)
            print("SDK 2", path.parent.name, flush=True)
        elif re.match(r"\^?1\.", version):
            print("Skip SDK 1", path.parent.name, flush=True)
        else:
            raise SystemExit(f"Check the SDK version in {path}")
    if args == ["--list"]:
        return 0
    if not selected:
        raise SystemExit("This branch has no SDK 2 machines.")
    sdk = Path(args[0]).resolve()
    if not (sdk / "sdk.py").is_file():
        raise SystemExit("Specify the Open-XY SDK checkout.")
    command = [sys.executable, str(sdk / "sdk.py"), "test"]
    for folder in selected:
        command.extend(["--machine", str(folder)])
    if os.name == "nt":
        return subprocess.run(command + args[1:], creationflags=subprocess.CREATE_NO_WINDOW).returncode
    os.execv(sys.executable, command + args[1:])


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

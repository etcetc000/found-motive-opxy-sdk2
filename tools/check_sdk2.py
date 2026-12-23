"""Run the SDK checks for the SDK 2 machines in this checkout."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys


def sdk_major(version):
    number = r"(?:0|[1-9][0-9]*)"
    lower = rf"2\.{number}(?:\.{number})?"
    if isinstance(version, str):
        if re.fullmatch(rf"(?:\^{lower}|>={lower} <3)", version):
            return 2
        if re.fullmatch(r"1\.[0-9]+", version):
            return 1
    raise ValueError(f"Unknown SDK version {version!r}")


def main(args):
    root = Path(__file__).resolve().parents[1]
    if not args or args[0] in ("--help", "-h"):
        print("Usage: python tools/check_sdk2.py --list | SDK_PATH [SDK test options]")
        return 0 if args else 2
    selected = []
    manifests = sorted((root / "machines").glob("*/machine.json"))
    if not manifests:
        raise SystemExit("No machine manifests found.")
    for path in manifests:
        try:
            version = sdk_major(json.loads(path.read_text(encoding="utf-8"))["sdk"])
        except (KeyError, ValueError, TypeError) as error:
            raise SystemExit(f"Check {path}. {error}") from error
        if version == 2:
            selected.append(path.parent)
            print("SDK 2", path.parent.name, flush=True)
        elif args != ["--legacy-only"]:
            print("Skip SDK 1", path.parent.name, flush=True)
    if args == ["--legacy-only"]:
        if selected:
            raise SystemExit("Use tools/check_sdk2.py for a branch with SDK 2 machines.")
        # Extensions have no SDK version. Only the Kit 056 control bank uses the old patches.
        path = root / "extensions/looper/extension.json"
        legacy = {"controls": True, "button": 4, "bank": {"row": 0, "rows": [1, 2]}, "tick": True}
        try:
            extension = json.loads(path.read_text(encoding="utf-8"))
            if extension["id"] != "looper" or extension["live_input"] != legacy:
                raise ValueError("Legacy patches require the Kit 056 Looper. Test the SDK 2 extension separately.")
        except (OSError, KeyError, ValueError, TypeError) as error:
            raise SystemExit(f"Check {path}. {error}") from error
        return 0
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

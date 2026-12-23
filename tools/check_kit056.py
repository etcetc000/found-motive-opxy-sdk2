"""Compare a Kit 056 backup with the layout of an SDK 2 build. Read only."""
import argparse
import json
from pathlib import Path
import sys


RENAMED = {"choir": "fmchoir", "conductor": "fmconductor"}


def slot(row):
    return next(key for key in row if key != "page")


def audit(pr, project, destination, original=None):
    path = pr.companion_path(project)
    if not path.is_file():
        raise ValueError("Missing .oxy companion. The loader will use the saved numbers.")
    with path.open("rb") as stream:
        doc = pr.parse(stream.read(pr.LIMIT + 1))
    saved = pr.saved_numbers(doc, project.read_bytes())
    if saved is None:
        raise ValueError("The companion does not apply. Check the project, profile and machines section.")
    # A layout also reserves numbers for machines omitted from this build.
    numbers = pr.read_layout(destination / "layout.json")
    result = json.loads((destination / "verification.json").read_text(encoding="utf-8"))
    if not isinstance(result, dict) or result.get("target") != pr.config()["id"]:
        raise ValueError("Check the destination verification report and profile.")
    linked = result.get("linked")
    if not isinstance(linked, list) or not linked or not all(isinstance(k, str) and k in numbers for k in linked):
        raise ValueError("The linked machines do not match the destination layout.")
    layout = {name: numbers[name] for name in linked}
    from tooling.machines import assign_numbers, check_identity

    # Legacy layouts can retain assignments that the current SDK no longer issues.
    rules = pr.config()["identities"]
    # Ask the allocator about collisions with fixed owners, even if absent.
    _, allocated = assign_numbers([], layout)
    for name, row in layout.items():
        kind = slot(row)
        if kind == "engine":
            kind = "sample" if row["page"] in rules["sample_pages"] else "synth"
        try:
            check_identity(rules, kind, row)
        except ValueError as error:
            raise ValueError(f"Invalid destination assignment for {name}. {error}") from error
        if allocated.get(name) != row:
            raise ValueError(f"The SDK would reassign {name}. Check the destination layout.")
    players = None
    if original is not None:
        before = pr.read_layout(original)
        if any(before.get(name) != row for name, row in saved.items()):
            raise ValueError("The original layout and the companion disagree. Check the saving build.")
        players = {k: v for k, v in before.items() if "player" in v}

    print("These machines were available when saving. The list does not show which tracks use them.")
    translated = pr.translation(saved, layout)
    review = not saved
    if not saved:
        print("The companion lists no engines or effects. Verify the original build.")
    for name, row in sorted(saved.items()):
        key = slot(row)
        number = row[key]
        prefix = f"{name} ({key} {number})"
        if (key, number) not in translated:
            print(prefix, "outside the translation table. Check the saved number.")
            review = True
            continue
        target = translated[key, number]
        if target is None:
            fallback = "Prism" if key == "engine" else "no effect"
            print(prefix, f"falls back to {fallback} ({pr.FALLBACK[key]}).")
            review = True
        elif name in RENAMED:
            print(prefix, f"maps to {name} ({target}), which is not the Kit 056 port.")
            review = True
        else:
            print(prefix, f"maps to {key} {target}.")
        if name in RENAMED:
            port = RENAMED[name]
            action = "Recreate the track with" if key in layout.get(port, {}) else "Destination lacks"
            print(f"  {action} {port}.")

    part = pr.part_path(project)
    if pr.PARTS in doc["sections"] and part.is_file() and part.stat().st_size > 256 * 1024:
        raise ValueError("The player data file exceeds the firmware limit.")
    status = pr.part_status(doc, project)
    if status and status != "ok":
        print(f"Player data file is {status}. Check the backup.")
        review = True
    if players is None:
        print("Player numbers are absent from the companion. Compare the original layout with --original.")
        review = True
    else:
        for name, row in sorted(players.items()):
            target = layout.get(name, {}).get("player")
            if row["player"] != target:
                print(f"{name} player {row['player']} changed or is missing. Recreate it manually.")
                review = True
            else:
                print(f"{name} retains player {target}. Check its controls manually.")
    print("Check presets, samples, player state and Looper recordings separately. Keep the backup.")
    return 1 if review else 0


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("sdk", type=Path, help="Trusted Open-XY SDK 2 checkout")
    cli.add_argument("project", type=Path, help="Backup copy of the Kit 056 .xy file")
    cli.add_argument("destination", type=Path, help="SDK 2 build folder with layout.json and verification.json")
    cli.add_argument("--original", type=Path, help="layout.json from the saving build")
    args = cli.parse_args()
    if not (args.sdk / "tooling/machines/layout.py").is_file():
        cli.error("Select the Open-XY SDK 2 checkout.")
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(args.sdk.resolve()))
    try:
        from tooling import projects
        return audit(projects, args.project, args.destination, args.original)
    except (ImportError, OSError, ValueError, RecursionError) as error:
        cli.error(str(error))


if __name__ == "__main__":
    sys.exit(main())

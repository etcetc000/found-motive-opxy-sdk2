"""Compare a Kit 056 backup with the layout of an SDK 2 build. Read only."""
import argparse
import json
from pathlib import Path
import sys


RENAMED = {"choir": "fmchoir", "conductor": "fmconductor"}


def slot(row):
    return next(key for key in row if key != "page")


def check_compiled(destination, result, layout):
    """Check a native package for mixed files. This does not authenticate a build."""
    from tooling.formats import elf32, sha

    manifest = destination / "manifest.json"
    if not manifest.is_file():
        print("Unverified layout. Use the full native build folder to confirm the numbers.")
        return False
    package = json.loads(manifest.read_text(encoding="utf-8"))
    if not isinstance(package, dict) or package.get("target") != result["target"]:
        raise ValueError("Check the destination build manifest and profile.")
    files = package.get("files")
    if not isinstance(files, dict):
        raise ValueError("The destination manifest has no file list.")

    def checked(name):
        data = (destination / name).read_bytes()
        if sha(data) != files.get(name):
            raise ValueError(f"{name} does not match the build manifest.")
        return data

    checked("candidate/os.ldr")
    if (result.get("fresh_source_rebuild_matches") is not True or
            result.get("original_entry_preserved") is not True or
            files["candidate/os.ldr"] != result.get("os_sha256")):
        raise ValueError("Check the destination firmware and verification report.")
    report = json.loads(checked("analysis/compile-report.json"))
    if (not isinstance(report, dict) or report.get("target") != result["target"] or
            report.get("linked") != result["linked"] or
            report.get("module_sha256") != files.get("analysis/module.bin") or
            report.get("elf_sha256") != files.get("analysis/module.elf")):
        raise ValueError("The native build reports disagree.")
    checked("analysis/module.bin")
    _, symbols = elf32(checked("analysis/module.elf"))
    for name, row in layout.items():
        key = slot(row)
        number = name + ("_fx_id" if key == "effect" else f"_{key}_id")
        page = name + ("_fx_page_id" if key == "effect" else "_page_id")
        # A custom sample display also has a separate stock sample page.
        other = layout.get(name + "_screen", {})
        if (key == "engine" and name + "_screen_page_id" in symbols and
                not ("engine" in other or "player" in other)):
            page = name + "_screen_page_id"
        if (symbols.get(number, {}).get("value") != row[key] or
                symbols.get(page, {}).get("value") != row["page"]):
            raise ValueError(f"The layout disagrees with the compiled numbers for {name}.")
    return True


def audit(pr, project, destination, original=None):
    path = pr.companion_path(project)
    if not path.is_file():
        raise ValueError("Missing .oxy companion. The loader will use the saved numbers.")
    with path.open("rb") as stream:
        doc = pr.parse(stream.read(pr.LIMIT + 1))
    data = project.read_bytes()
    saved = pr.saved_numbers(doc, data)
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
    if len(set(linked)) != len(linked):
        raise ValueError("Duplicate linked machine. Check the verification report.")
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
    review = not check_compiled(destination, result, layout) or not saved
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

    control = doc["sections"].get(pr.CONTROL)
    records = control.get("machines") if isinstance(control, dict) else None
    if "conductor" in saved or (isinstance(records, dict) and "conductor" in records):
        song = pr.kept_data(doc, data).get("conductor")
        # The controller writes a little-endian version followed by the song.
        sizes = {0x434E4432: 188, 0x434E4433: 188, 0x434E4434: 200}
        if not song:
            print("No readable Conductor song record. Kit 056 could omit it when saving.")
        elif sizes.get(int.from_bytes(song[:4], "little")) != len(song):
            print("Unknown Conductor record size or version. Keep the original backup.")
        else:
            print(f"Found a {len(song)}-byte Conductor record. fmconductor cannot load the old ID automatically.")
        print("If you use Conductor, note the lanes, routes, seed and drum keys before closing the old project.")
        review = True

    part = pr.part_path(project)
    if pr.PARTS in doc["sections"] and part.is_file() and part.stat().st_size > 256 * 1024:
        raise ValueError("The player data file exceeds the firmware limit.")
    status = pr.part_status(doc, project)
    if status and status != "ok":
        print(f"Player data file is {status}. Check the backup.")
        review = True
    if pr.PARTS in doc["sections"] and status is None and pr.PLAYERS not in doc["sections"]:
        print("Check the part reference. The SDK did not identify a player data file.")
        review = True
    if pr.PLAYERS in doc["sections"] or status == "ok":
        section = (json.loads(part.read_bytes())["sections"][pr.PLAYERS] if status == "ok"
                   else doc["sections"][pr.PLAYERS])
        tracks = section.get("tracks") if isinstance(section, dict) else None
        if isinstance(section, dict) and section.get("kept", {}) != {}:
            print("Check inactive player copies and their saved controls before loading.")
            review = True
        # The layout lists numbers, not player capacities. Decode up to the
        # SDK limit to identify owners, then flag every payload for review.
        from tooling.definitions import PROJECT_STATE_MOST
        entries = tracks.values() if isinstance(tracks, dict) else ()
        rooms = {entry["player"]: PROJECT_STATE_MOST for entry in entries
                 if isinstance(entry, dict) and isinstance(entry.get("player"), str)}
        states = pr.player_states(doc, data, rooms=rooms, project=project)
        if (not isinstance(tracks, dict) or section.get("version") != pr.PLAYERS_VERSION or
                len(states) != len(tracks)):
            print("The SDK cannot read all saved player states. Check the backup.")
            review = True
        for track, (name, _) in sorted(states.items()):
            if not players or name not in players or "player" not in layout.get(name, {}):
                print(f"Track {track + 1} has state for {name}. Check the original and destination players.")
            else:
                print(f"Track {track + 1} has state for {name}. Check player capacity and format before loading.")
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
    cli.add_argument("destination", type=Path, help="SDK 2 native build folder")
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

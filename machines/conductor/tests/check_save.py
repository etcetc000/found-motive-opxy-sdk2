"""Run the generated Conductor save and load callbacks from a native build."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


PROBE = r"""
#include "control_binding.cpp"
#include <cstring>
int main() {
    using namespace fmconductor;
    static_assert(CAPACITY == 4 + sizeof(Song), "Check savedBytes against the song format");
    opxy::u8 data[CAPACITY]{};
    fmconductor_control_reset(0);
    states[0].song.seed = 1234;
    states[0].song.keys[kVKick] = 64;
    states[0].song.lanes[2].route[kTargetSlot] = 7;
    const Song expected = states[0].song;
    const auto bytes = fmconductor_control_save(data);
    if (bytes != sizeof data) return 1;
    states[0] = {};
    fmconductor_control_reset(0);
    fmconductor_control_load(data, bytes);
    if (std::memcmp(&expected, &states[0].song, sizeof(Song))) return 2;
    return 0;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("--cxx", default="clang++")
    args = parser.parse_args()
    machine = Path(__file__).resolve().parents[1]
    definition = json.loads((machine / "definition.json").read_text(encoding="utf-8"))
    capacity = definition["resources"]["trackControl"]["savedBytes"]
    binding = args.build / "analysis" / definition["id"] / "control_binding.cpp"
    if not binding.is_file():
        parser.error("Build Conductor first. The build must include control_binding.cpp.")
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    with tempfile.TemporaryDirectory() as folder:
        source = Path(folder) / "probe.cpp"
        source.write_text(PROBE, encoding="utf-8")
        binary = source.with_suffix(".exe")
        subprocess.run([
            args.cxx, "-std=c++17", "-DOPXY_SDK_V2=1", f"-DCAPACITY={capacity}",
            "-I", args.sdk / "sdk/include", "-I", machine, "-I", binding.parent,
            source, "-o", binary,
        ], check=True, timeout=90, creationflags=flags)
        subprocess.run([binary], check=True, timeout=10, creationflags=flags)
    print(f"Conductor restored the complete {capacity}-byte record.")


if __name__ == "__main__":
    main()

# Build check

Run on 2026 12 07 against open-xy `staging` at `487db4cc` with the three patches from
`sdk-patches/` applied (`tools/check.sh` repeats it). The compiler for host tests and
browser previews was clang with wasm32 through zig. The firmware compile used open-xy's
pinned Blackfin GCC 8 tools. No Teenage Engineering firmware was read or written, and
nothing was flashed. The firmware step builds a non bootable development module, not an
OS image.

## Result by machine

"Host check" is `sdk.py test --machine <folder>` run on the folder inside this repository
(records, sources, browser preview build, the machine's own tests in `tests/`).
"Memory" is the machine's share of open-xy's shared memory budget, as the native build
prints it (code, data and working memory together, in KiB). "Kit 056 objects" is the
size of the machine's compiled object files in the hardware tested Kit 056 build.

| Machine | ID | Kind | Host check | Memory KiB | Kit 056 objects (bytes) | Source (bytes) |
| --- | --- | --- | --- | --- | --- | --- |
| FM VTune | vocaltune | sample | pass, 3 tests | 151.1 | 39076 | 208922 |
| FM Chord | scalechord | player | tests do not compile (see below) | 16.5 | 26180 | 78708 |
| FM Phase | phase | synth | pass, 2 tests | 18.7 | 24496 | 39277 |
| FM Tape | tapechar | effect | pass, 1 test | 3.3 | 7940 | 26969 |
| FM Loop | tapelite | effect | pass, 1 test | 2.7 | 8132 | 24956 |
| FM Piano | piano | synth | pass, 2 tests | 40.1 | 46520 | 112332 |
| FM Shakr | fmshaker | synth | pass, 2 tests | 26.3 | 33968 | 68080 |
| FM Cloud | cloudpad | sample | pass, 1 test | 223.8 | 23552 | 63992 |
| FM Choir | choir | synth | pass, 2 tests | 47.8 | 36660 | 100017 |
| FM Bass | upright | synth | pass, 2 tests | 67.8 | 36812 | 80772 |
| FM GKit | groovekit | synth | pass, 2 tests | 262.1 | 239736 | 786770 |
| FM Gtr | guitar | synth | preview builds, two host tests fail (see below) | 581.4 | 556844 | 3805867 |
| Electric | electric | synth | pass, no host tests | 117.0 | 55784 | 120283 |
| Looper screen | loopview | synth | pass, 1 test | 39.8 | 45612 | 115451 |
| Conductor | conductor | synth | pass, 2 tests | 93.4 | 121792 | 565930 |
| Looper | looper | extension | pass, 1 test | in sdk share | 107940 (extension_looper.o) | 349674 |

Memory figures come from two native builds: the first with every machine except Guitar
and Chord (Memory 1689.9 of 2032 KiB, SDK 595.9 KiB), the second with Guitar and Chord
(695.8 of 2032 KiB, SDK 97.9 KiB). They are not one build, so they do not add up to the
Kit 056 total. The hardware tested Kit 056 build, with Conductor ticked and Cloud unticked
and with community machines of its own, used 1945.4 of 2032 KiB.

Open question for review: compiled Guitar is about 557 KB of objects and 581 KiB of
memory because it holds the Martin samples. An early open-xy note mentioned a 512 KB
per machine limit. The current docs name the shared memory budget instead.

## Failures that were already there

These failures are in the machine test code only. They happen the same way in
Kit 056's own working tree, and the machine code itself compiles and built into Kit 056.
They were not changed, because this repository is meant to match what was tested on
hardware. They should be fixed before submission.

- **scalechord**: `tests/audit.cpp` and `tests/ranges.cpp` call
  `opxy::player::control_center` and `opxy::player::note_taken`, helpers that this open-xy
  commit no longer has. The tests do not compile, so `sdk.py test` stops. The player
  itself (`player.cpp`) compiled in the native check when the tests were set aside.
- **guitar**: `tests/screen.cpp` expects the header text `slowpik` for one slot and gets
  something else ("major header"), and `tests/sound.cpp` fails "pattern count". Both look
  like leftovers from the pattern list changing in kit 028b. The preview built and the
  native compile passed with those two tests set aside.

To get the native results for Guitar and Chord, the two failing test files were removed
from a temporary copy only. The repository copy is unchanged.

## Not run

- Hardware CPU profiling (`sdk.py profile report`). No machine here has an open-xy
  hardware CPU record yet, which the catalog requires for a draft or published entry.
  Kieran's own device checks and the devsim cycle counts were done during development
  but are not catalog records.
- open-xy's full unit test suite. Kit 056's own run of it had 11 failures and 8 errors
  that were identical with and without the play_held patch, so they are not caused by it.

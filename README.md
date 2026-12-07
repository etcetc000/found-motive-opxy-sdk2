# Found Motive for the OP-XY

Found Motive is Kieran Walter Sundaram's independent project making custom machines for
the Teenage Engineering OP-XY on top of [open-xy](https://github.com/etcetc000/open-xy),
the open SDK by etcetc000. It is not affiliated with Teenage Engineering. Kieran builds it
with AI coding tools, and everything here is open for review.

This repository holds the source of everything in **Kit 056**, the final Found Motive
release, tested on a real OP-XY running stock OS 1.2.1. Kit 056 is installed with a
web builder at https://foundmotive.com. The builder and all firmware stay outside this
repository.

Status: v0.56.0, shared for review by the open-xy maintainer. Not yet submitted to the
open-xy catalog. See `catalog-drafts/`.

## Machines

One folder per machine in `machines/`, each with its source, `definition.json`,
`machine.json`, artwork, presets and `tests/`.

| Folder | On device | What it is |
| --- | --- | --- |
| `vocaltune` | FM VTune | Vocal sampler that snaps a sung line to a key and scale, with retune feel, formant shift and up to two in key backing voices |
| `scalechord` | FM Chord | Note player. Snaps notes to a key and scale, or plays the diatonic chord of a scale degree, with per key variations |
| `phase` | FM Phase | Mono phase distortion oscillator. A centered bend is a sine, drive moves the corner |
| `tapechar` | FM Tape | Tape send with clean wow and flutter, optional drive and soft dust. Transparent at zero |
| `tapelite` | FM Loop | Tempo synced rhythmic tape latch that repeats the last step of the send |
| `piano` | FM Piano | Sample free modal piano, six stretched partials on two strings with a hammer |
| `fmshaker` | FM Shakr | Human sounding shaker. Each key plays its own tempo locked pattern with forward and back strokes |
| `cloudpad` | FM Cloud | Granular drum page sampler, up to sixteen grains that scan or freeze a pad's sample |
| `choir` | FM Choir | Wooden choir of eight singers from bass to soprano, built from formants |
| `upright` | FM Bass | Woody plucked upright bass, with chromatic play mode and tempo locked bass lines per key |
| `groovekit` | FM GKit | Sampled acoustic kit (CC0 Virtuosity Drums), a groove per key or one shot hits |
| `guitar` | FM Gtr | Close mic acoustic guitar from per note Martin samples (CC0). Keys strum diatonic or borrowed chords |
| `electric` | Electric | Plucked electric guitar model through a clean to crunch amp, strums, palm muted riffs or a lead |
| `loopview` | Looper | Screen for the Looper: one animated ring per loop. Makes no sound |
| `conductor` | Conductor | Endless generative lofi: drums, bass, keys, melody and pads on tracks 1 to 8. A fork of Max Mockett's Conductor with drum grooves from Groove MIDI Dataset statistics |

And one extension in `extensions/`:

| Folder | What it is |
| --- | --- |
| `looper` | Four stereo loops on the Aux 5 input, locked to the project's bars. One button record, overdub, undo and redo, clear. Loops save with each project. Needs the SDK changes in `sdk-patches/0001-looper-live-input` and the `loopview` screen machine |

## SDK patches

A few things are changes to open-xy itself, not machines. They are in `sdk-patches/`,
each with a plain English README. **These need upstream open-xy changes** (or the
machines need adapting to whatever upstream offers instead). The Looper and Conductor's
held notes cannot work without them. Read `sdk-patches/README.md` first.

## Building

Everything was built against open-xy `staging` at commit
`487db4cc2617d2327ac4fb0579aa973763debd68` (open-xy VERSION 0.0.7, SDK interface 1.38)
plus the patches in `sdk-patches/`. Kit 056 is the descendant of Kit 048, which was on
SDK 1.10. open-xy `staging` has since moved to SDK interface 1.42 and these patches have
not been rebased onto it.

```sh
git clone https://github.com/etcetc000/open-xy
git -C open-xy checkout 487db4cc2617d2327ac4fb0579aa973763debd68
git clone <this repository> found-motive-opxy
found-motive-opxy/sdk-patches/apply.sh open-xy
cd open-xy
python3 sdk.py test --machine ../found-motive-opxy/machines/piano --cxx /path/to/clang++
```

`tools/check.sh <open-xy>` does the whole set. A native compile adds `--firmware` and
needs open-xy's pinned Blackfin tools. The last results are in `docs/BUILD-CHECK.md`,
including four failing machine test files that were already failing in Kit 056.

Installing on a device is done through open-xy's builder or Found Motive's kit builder,
using the OS file from your own OP-XY. This repository contains no Teenage Engineering
firmware. Flashing carries risk. Recovery on the OP-XY is to hold the COM button at
power on.

## Layout

```
machines/           one folder per machine
extensions/looper/  the Looper extension
sdk-patches/        changes to open-xy that these need
catalog-drafts/     draft open-xy catalog entries (not submitted)
tools/              check.sh and the table and sample generators
docs/BUILD-CHECK.md build results and per machine sizes
LICENSES/           upstream license texts
CREDITS.md          who made what, thank you
```

## Samples

No audio files are included. Two machines carry sample data as C++ tables: Groove Kit
(Virtuosity Drums, CC0) and Guitar (Martin HD28, CC0). Sources and licenses are in
`CREDITS.md` and in each machine's `SAMPLES-LICENSE.txt`.

## License and credits

MIT for Found Motive's own code (`LICENSE`). Upstream code keeps its own license.
Thank you to etcetc000 for open-xy, kristapskristaps for live input, Max Mockett for
Conductor and Sample Studio, the open-xy community, and the Groove MIDI Dataset team.
Full credits are in `CREDITS.md`.

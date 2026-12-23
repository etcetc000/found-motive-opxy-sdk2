# Found Motive for the OP-XY

Found Motive is Kieran Walter Sundaram's independent project making custom machines for
the Teenage Engineering OP-XY on top of [open-xy](https://github.com/etcetc000/open-xy),
the open SDK by etcetc000. It is not affiliated with Teenage Engineering. Kieran builds it
with AI coding tools, and everything here is open for review.

The SDK 2 ports start from **Kit 056**. The original kit was tested on an OP-XY
running OS 1.2.1. That test does not qualify the ports. Kit 056 is installed with a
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
| `looper` | Four stereo loops on the Aux 5 input, locked to the project's bars. One button record, overdub, undo and redo, clear. Loops save with each project. Use the matching `loopview` screen and the SDK 2 live input, companion, worker and project file services |

## Test the SDK 2 ports

Each machine declares its SDK in machine.json. Use an Open-XY SDK 2 checkout
with the support changes required by the machines you select. See the machine
READMEs. Do not apply the archived Kit 056 patches to SDK 2.

From this repository, list the ports present on your branch. Then test those ports.

~~~sh
python tools/check_sdk2.py --list
python tools/check_sdk2.py ../open-xy --jobs 2
~~~

The script prints which legacy machines it skips. It leaves the SDK checkout
unchanged and runs the SDK test command once for all selected machines.
Test extensions separately. To check only one port, pass its folder to the SDK.
For example, on a branch that contains the Piano port, run this from Open-XY.

~~~sh
python sdk.py test --machine ../found-motive-opxy/machines/piano
~~~

The Looper is a separate extension. On a branch with the recorder and its SDK
dependencies, run the following command from Open-XY.

~~~sh
python sdk.py test --extension ../found-motive-opxy/extensions/looper
~~~

For an integrated build, select both the Looper extension and the Loopview
machine. Test project switching, saving and recovery on disposable copies
before moving recordings. Keep the complete `samples/user/looper` folder,
including hidden files, and the project files together.

## Use an old project safely

Keep the original firmware, projects, presets, samples and recordings together.
Check the old and new build layouts before opening a project copy. SDK 2 can
assign different engine, page and effect numbers. Matching names alone do not
establish compatibility. If an assignment changed, create a new project and
restore the sounds and settings manually. Keep the original ID with exported
presets until you know the destination. In particular, FM Choir and FM Conductor
use fmchoir and fmconductor to avoid unrelated catalog entries. Do not change
their IDs in a binary save. Compare the sequence, recorded material and sound
on the copy before saving. Host checks do not verify old project loading.

## Reproduce the original Kit 056 build

Use the original Kit 056 source at 5faa841 and a separate Open-XY checkout at
487db4cc2617d2327ac4fb0579aa973763debd68. Only that combination uses the
archived sdk-patches and tools/check.sh. The script modifies that SDK checkout.
See sdk-patches/README.md and docs/BUILD-CHECK.md for historical results.

Installing on a device is done through open-xy's builder or Found Motive's kit builder,
using the OS file from your own OP-XY. This repository contains no Teenage Engineering
firmware. Flashing carries risk. Recovery on the OP-XY is to hold the COM button at
power on.

## Layout

```
machines/           one folder per machine
extensions/looper/  the Looper extension
sdk-patches/        archived Kit 056 changes for SDK 1
catalog-drafts/     draft open-xy catalog entries (not submitted)
tools/              check_sdk2.py and the archived Kit 056 tools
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

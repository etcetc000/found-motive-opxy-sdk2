# Found Motive for the OP-XY

Found Motive is Kieran Walter Sundaram's independent project making custom machines for
the Teenage Engineering OP-XY on top of [open-xy](https://github.com/etcetc000/open-xy),
the open SDK by etcetc000. It is not affiliated with Teenage Engineering. Kieran builds it
with AI coding tools, and everything here is open for review.

The SDK 2 ports start from **Kit 056**. The original kit was tested on an OP-XY
running OS 1.2.1. That test does not qualify the ports. Kit 056 is installed with a
web builder at https://foundmotive.com. The builder and all firmware stay outside this
repository.

## SDK 2 catalog source

This repository preserves Kieran Walter Sundaram's work and the Open-XY
SDK 2 ports. See [credits](CREDITS.md) for the contributors, sample sources
and licenses. The tag [v0.56.0-sdk2.1](https://github.com/etcetc000/found-motive-opxy-sdk2/tree/v0.56.0-sdk2.1) identifies
the source measured on the OP-XY. The original Kit 056 planning files in
`catalog-drafts/` do not identify the SDK 2 release.

- FM Choir, Phase, Piano, Scale Chord, FM Tape and FM Loop build with
  Open-XY SDK 2 on staging.
- Electric, Groove Kit, Guitar, Shaker and Upright require the synth
  project clock and its XYMod adapter.
- Conductor requires support for sustained controller notes. CloudPad
  and VocalTune require the matching drum controls. VocalTune also needs
  the sample analysis worker.
- Loopview requires the matching Looper extension and its SDK services.

Check the [Open-XY catalog](https://github.com/etcetc000/open-xy/tree/staging/catalog)
for availability. A reserved ID does not make a machine installable.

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

## High CPU

See the [hardware measurements and catalog CPU records](profiles/v0.56.0-sdk2.1/README.md).

The SDK recommends at most 3.5% of the audio block budget per voice or
callback, for both the mean and the peak. The integrated SDK 2 build
exceeded that recommendation on an OP-XY in these tests.

- Choir, Guitar, Electric, Piano, Groove Kit, CloudPad and VocalTune had
  **high averages and peaks**. Start with a single note. Choir at maximum Fill
  averaged 15.23%. Guitar peaked at 17.62%.
- Upright, Conductor and Loopview had **high peaks only**. FM Tape
  also exceeded the peak recommendation in a separate test with Wow, Flutter,
  Drive and Dust at maximum and Tone at one third.

These are synthetic measurements. Conductor's voice measurement excludes its
note generator and destination instruments. Loopview's voice measurement
excludes the Aux 5 recorder.
Scale Chord has no audio callback. Check the real project for dropouts
before performance.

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

**Before you close a Kit 056 project with Conductor**, write down the lane
settings, routes, seed and drum keys. The Kit 056 save callback received
188 bytes for a 200-byte song and could omit the entire song record.
A file backup cannot recover omitted settings. If you have a record under
`conductor`, the new `fmconductor` ID does not load it automatically.
Recreate the settings manually. Do not rename the record.

Keep Kit 056 available. Use it to record a reference mix and note the instrument,
effect and player on each track. The SDK 2 drafts still need device tests.
Do not migrate original projects with these drafts.

1. Back up the entire projects folder, both firmware layouts, presets, samples
   and recordings. Keep each `song.xy` with `song.oxy` and `song@players.oxy`
   if present. For Looper, also keep `workspace.fml` and the entire
   `samples/user/looper` folder. Preserve relative paths. Renaming a project
   can change which loop set it opens. The USB file view can hide files.
   Verify the backup includes the original loop sets (`.set`), WAVs,
   recovery files and hidden files, including `.keep` if present. Check
   for `projects/workspace.fml` if you recorded in the workspace. Stop if
   you cannot verify the backup.
2. Run `python sdk.py project check "path/to/song.xy"` from Open-XY on a
   backup copy. The command checks companion data against the project bytes.
   A machine listed there was available in the saving firmware. The list
   does not tell you which tracks use it.
3. From this repository, compare a Kit 056 backup with the SDK 2 build.

   ```sh
   python tools/check_kit056.py ../open-xy backup/song.xy sdk2-build --original backup/layout.json
   ```

   Use a trusted SDK 2 checkout. Select the full native build folder.
   The checker compares the firmware, compile report, module and ELF
   file with the manifest. A saved player state always requires review.
   The layout does not specify which formats and sizes a player can load.
   The SDK 2 Scale Chord port declares no project state storage.
   The checker compares the numbers in `layout.json` with the compiled module.
   With only `layout.json` and `verification.json`, the comparison is
   provisional and returns code 1. Do not rely on unverified numbers.
   The layout can reserve numbers for machines absent from the build.
   The checker uses the verification report to exclude them. It reads the
   companion and leaves all files unchanged. It cannot identify active
   tracks or verify audio. If the original layout is missing, omit
   `--original`. The companion does not list player numbers.

   Exit code 1 flags assignments, Conductor records or player data for review. Code 2 means
   the comparison failed. Code 0 covers the listed assignments only.
   If a companion is missing or stale, the original numbers can select
   different sounds. Do not write a companion from the destination layout.
   Rebuild affected tracks in a new project if an assignment changed or you
   cannot verify it. Never edit IDs in a binary save.
4. Check these cases before saving a copy.

   - **Choir and Conductor** use `fmchoir` and `fmconductor` in SDK 2.
     The old IDs can select unrelated machines. If either old ID is
     missing, even a valid companion can map that instrument to Prism.
     Use the ported presets or recreate the controls by hand.
   - **Tape effects** can change send numbers. Verify both sends and levels.
   - **Scale Chord** now uses a continuous Scale control. The seven scales
     repeat three times. Check the scale and replay the chord shapes.
     Per-degree overrides clear on reload.
   - **Looper** needs the matching Looper Screen. Verify audio in all
     recorded slots. Use a new, unused project name for Save As. If the
     workspace binding fails, reopen a copy of the original named project
     at its original relative path. For an unnamed workspace, keep the set
     and WAV files for manual recovery.

5. Compare sequence timing, automation, samples and sound with the reference.
   Keep the original backup after you save the copy.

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

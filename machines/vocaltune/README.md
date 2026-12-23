# Vocal Tune

SDK 2 drum sampler. The builder assigns the engine number. It snaps a recorded pad to a key and scale, shifts formant, and can add one or two backing voices. Built on open-xy by etcetc000.

This is a recorded-pad effect. It is not live auto-tune.

## Controls

| Encoder | Plain | Shift |
| --- | --- | --- |
| 1 | Pitch in ten-cent steps. Press resets | Turn for reverse. Press to toggle Freeze |
| 2 | Turn for start trim. Press to toggle Freeze | Turn: key. Press: strength Open, Subtle, Medium, Hard |
| 3 | Stock end trim | Turn: scale Major, Minor, Chrom. Press: harmony 0, 1, 2 |
| 4 | Turn for play mode. Press to toggle Freeze | Turn: stock volume. Press: formant preset 0, +3, +6, -6, -3 |

The first row shows the freeze state, key and strength, for example `Live A Medium`. Row two shows scale, harmony and formant, for example `Minor +2 F-6`.

## Live parameters

The eight live slots follow the Timestretch layout so the stock page overlays line up: pitch, start, end, play (loop, pad, play), reverse (off, pad, on), formant (plus or minus 12 semitones, added to the preset), tune mix (0 dry to 1 tuned) and volume.

## Play modes

Loop wraps between the trims; the seam fades out and back in over a few milliseconds. Key and oneshot both play to the end trim: the engine does not receive note off, so a true gated key mode needs an OS hook. The end trim fades out over about 10 ms instead of stopping hard, and every start fades in over about 3 ms.

## Pad word

Frozen saves use tag bits 13..15 = 111 and a mixed-radix index of key (12), scale (3), strength (4), harmony (3), mode (3) and formant preset (5). Older pad words still load: their key and strength stay, scales fold onto major, minor or chromatic, formant snaps to the nearest preset, and mode is oneshot.

## Limits

Harmony 2 is the heavy setting. Several pads at harmony 2 can crowd the block. Device CPU use has not been measured for this port.

## Freeze

The default is Live. Press Shift + encoder 1 to request a render. Keep the
pad selected while the file worker updates the buffer. The caption shows
`Frz NN%` during rendering and `Frozen` when the render is ready. Play a
new note to use the render. Reverse, transposition and settings that no
longer match use the live engine. An existing live note stays live.

Each sample has one pitch track and at most one render. Two pads that use
the same file share the render. The SDK shares 2 MiB across all analyses.
If a render leaves less than 128 KiB for pitch tracks, the machine asks
for pitch data alone. Samples longer than 882,000 frames also stay live.
The pitch track covers the first 882,000 frames. In this case, Freeze shows `Error` and tuning stays
live. If pitch analysis is also unavailable, the pad uses dry playback.

## Migration and testing

Keep the original Kit 056 project and recordings. Use a new project and
assign copies of the samples. Do not assume that engine 96 still selects
this machine. Recreate the settings before comparing playback. The saved
pad decoder accepts the legacy layouts.

This draft needs Open-XY #885, #889, #891 and #892. The worker replaces
the Kit 056 GUI render hook. A frozen pad now needs a page visit to start
its render after loading. Encoder 2 and 4 clicks take effect on release. Hold the switch for at
least one GUI frame. A turn or Shift cancels the plain click. Continuous
progress without edits still needs display work. Verify both click paths
on hardware before relying on them.

## Voice allocation

The SDK 2 build reserves 27 sample voice slots. This covers the documented
stock wrapper indices 0 through 26. It does not change the number of
grains or harmony voices within a note. An unexpected higher
index gets a silent voice. Check the refusal counter with a debugger or
custom diagnostic during pad rolls, note stealing and browser previews.

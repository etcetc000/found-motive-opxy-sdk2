# Cloud

## SDK 2 migration

Use SDK 2 with extraShiftPresses to reset a pad with Shift + encoder 4.
Kit 056 used engine 243 on drum page 7. SDK 2 assigns the engine number.
Keep your original project, samples and firmware. Check the build layout
before opening a copy. If the assignments differ, create a new FM Cloud
track and restore each sample and its settings. Check Freeze and both
trim points on each pad before saving.

A granular sampler for the OP-XY, built with the Open-XY SDK by etcetc000. Since kit 010 it plays on the stock drum sampler page (page 7), the way Vocal Tune does, so all of its grain controls sit on the encoders. Record or load a sample onto a pad as for the stock drum sampler, then play the pad: up to sixteen grains at a time read the sample near a moving playhead, each shaped by a Hann window so grains fade in and out with no clicks. Spray scatters each grain's position, pitch and stereo place; Shimmer layers octaves, and Freeze stops the playhead to hold one moment as a cloud. Each pad keeps its own grain settings, and replacing a pad's sample keeps them.

## Encoders (drum page, kit 013)

Kit 013 reworks Cloud after the kit 012 hardware report (the cloud was barely audible and sounded like the dry sample). It now starts as a lush pad: 200 ms grains, about ten at once, a slow quarter-speed scan, light detune and a wide stereo spread. No control needs a push and turn: a turn while the encoder is held does the same as a plain turn.

| Encoder | Turn | Press |
| --- | --- | --- |
| 1 | Pitch, ±12 semitones in 10-cent steps (stock) | Resets pitch (stock) |
| 2 | Start marker (stock): the start of the window grains read from | |
| 3 | End marker (stock): the end of that window | |
| 4 | Position, 16 steps across the window | Freeze on or off |
| Shift 1 | Reverse (stock) | |
| Shift 2 | Size, 16 steps: 20, 28, 40, 55, 75, 100, 130, 165, 200, 240, 280, 320, 360, 400, 450, 500 ms | Spray, steps 0, 1, 2, 3, then back to 0 |
| Shift 3 | Density, 8 steps: 2, 3, 4, 6, 8, 10, 12, 16 grains at once | Shimmer, steps 0, 1, 2, 3, then back to 0 |
| Shift 4 | Volume (stock) | Back to the defaults (Freeze is kept) |

The Shift row's two captions show the settings in at most 8 characters each, for example "Sz200 S1" (Size in ms, Spray step) and "D5 Sh0" (Density step, Shimmer step; an F at the end means frozen). Kit 013 used longer captions that jumbled on screen. Defaults: Position 0, Size 200 ms, Density 5 (10 grains), Spray 1, Shimmer 0, Freeze off.

What the controls do:
- Position sets where in the window the cloud sits, added to the playhead. With Freeze on it picks the one moment the cloud holds.
- Size is the grain length. Short sizes give a buzzy, rhythmic texture; long sizes give smooth pads.
- Density is how many grains overlap. Level stays even (about 1/sqrt of the overlap).
- Spray scatters each grain. At 0 the cloud is clean and near the center. At 1 there is ±9 cents of detune, a small position scatter and a wide stereo spread (the default). At 2 there is ±28 cents and more scatter. At 3 there is ±90 cents, a quarter of the window of position scatter and full width.
- Shimmer adds pitch layers. At 1 a quarter of the grains go up an octave. At 2 the grains split between the root, an octave up and an octave and a fifth up. At 3 they split between an octave down, the root and an octave up.
- Freeze stops the playhead. When it is off, the playhead scans at a quarter of the source speed, so a sample stretches into a slowly evolving pad.

Pitch and keys: the pad pitch (encoder 1), the track transpose and the octave of the key played set the grain read speed, as on Vocal Tune. The playhead speed does not change with pitch, so pitch and time stay separate. Voices are polyphonic: every key press is its own cloud. Page 7 is the stock drum page, which maps each key to its own pad (24 pads). A sample therefore plays only from its own pad, and other keys play other pads. The SDK only passes whole octaves of the played key (drum transpose), so a page 7 engine cannot play one recording chromatically across the keyboard. Do not use engine 41 to identify the older chromatic Cloud. SDK 2 can assign that number to another machine. FM Cloud must stay on page 7, because padSettings (the saved grain settings per pad) and the drum encoders only exist there.

Reverse (Shift encoder 1, or a reverse parameter lock) plays every grain backwards and runs the playhead backwards through the window. In kit 009 on page 2, reverse only flipped the grains, so a scanning cloud still moved forward and sounded much the same.

Parameter locks and LFOs reach the drum page's live slots: pitch, start, end, play, reverse, position (offset, up to half the range either way), size (offset, likewise) and volume. Play mode has no effect: grains run for as long as the pad is held, then the amp envelope releases (default attack 0, sustain full, release 20000).

Mono and stereo samples both work; a stereo sample is folded to mono per grain, then panned by Spray. Output is stereo.

FM Cloud uses the stock drum sampler waveform, trim controls and captions.

CPU (Blackfin simulator, tools/devsim/cloud.sh, one voice, 64-sample block, kit 013): 12,185 cycles worst with sparse grains, 42,062 worst at the defaults (about ten grains), and 59,084 worst with sixteen grains at full spray (the frozen 20 ms grain case). Host and simulator output hashes match (3443158469). Nine voices at the worst case stay under the 580,000-cycle block budget, and about thirteen at the defaults. All math is 32-bit integer. Per-sample work uses 16 by 16 multiplies, and divides run once per block or once per grain.

## Credits

Cloud is original code (MIT) for etcetc000's Open-XY SDK, whose credits and license it keeps. Granular synthesis after Curtis Roads (Microsound, 2001) and Barry Truax; the Position, Size, Density, Spray, Shimmer and Freeze controls follow the familiar layout of hardware granular modules. No third-party code is used.

## Voice allocation

The SDK 2 build reserves 27 sample voice slots. This covers the documented
stock wrapper indices 0 through 26. It does not change the number of
grains or harmony voices within a note. An unexpected higher
index gets a silent voice. Check the refusal counter with a debugger or
custom diagnostic during pad rolls, note stealing and browser previews.

# Shaker

## SDK 2 migration

Use an SDK build with synth transport support (Open-XY #884).
Kit 056 used engine 196 and page 89. SDK 2 assigns these numbers at build time.
Compare the layouts before you open a copy of a project. Keep the original project and firmware.
If the assignments differ, select `fmshaker` in a new project and restore your settings there.
Check tempo, start position and pattern timing before you save.

A shaker synth for the OP-XY (engine 39, page 89), built with the Open-XY SDK by etcetc000. Hold a key and it shakes: each key plays its own pattern, locked to the project tempo, for as long as you hold it, so the note length is the pattern length (a sequencer step of any length plays that much of the groove). The sound is original code after Perry Cook's PhISEM idea (Physically Informed Stochastic Event Modeling, 1997): each stroke puts energy into a set of beads, collisions arrive at random with a level that follows the energy left, and the shell's resonances filter them. Forward strokes slam in fast, bright and loud; back strokes swish in slower, softer and darker. Every hit varies a little in timing, level, tone and bead density, so no two strokes are the same.

Page 1 (press to switch pages):

| Knob | Control | Effect |
| --- | --- | --- |
| 1 | Tone | Shell resonance, about 10 semitones down to 10 up |
| 2 | Swing | Delays every other grid step, up to a triplet feel |
| 3 | Human | Timing drift up to about 3 ticks (15 ms at 120 BPM), plus a little level drift |
| 4 | Vary | Per-hit change of level (up to about 35 percent), tone (about 2.5 semitones) and bead density |

Page 2:

| Knob | Control | Effect |
| --- | --- | --- |
| 1 | Material | egg (bright, short), tube (two resonances, longer swish), soft (fine sand in an egg: dense tiny grains, dark warm top, slow swish), cabasa (dense, crisp), seeds (sparse, woody) |
| 2 | Grain | Bead count, two octaves fewer to two octaves more collisions |
| 3 | Stroke | Contrast between forward and back strokes: level, build time and tone |
| 4 | Level | Output level |

Patterns by note name (96 ticks per quarter; the octave only shifts brightness, about 3 semitones per octave from C4):

| Note | Pattern | Note | Pattern |
| --- | --- | --- | --- |
| C | 8ths | F# | push-pull, back strokes accented |
| C# | 16ths | G | quarters with a ghost return |
| D | swung 16ths | G# | ghost 16ths, accents on the beat |
| D# | 8th triplets | A | gallop |
| E | 16th triplets | A# | samba, accent on the last 16th |
| F | offbeat accent | B | 32nd roll with a two-beat swell |

Presets: Default (egg), Tube, Cabasa, Seeds, Loose, Softegg (soft). All ship with velocity.sensitivity 22937.

## Tempo and transport

Shaker reads the tempo and transport the way Tape Loop does (SDK 1.3 synth transport, added in kit 009). While the song plays, patterns lock to the song position: a key pressed up to 6 ticks late still plays the hit it meant, and a locate or loop jump moves the pattern with the song. When stopped, the pattern starts at the key press at the project tempo.

## Release

A synth voice is never told about note off: stock keeps rendering it until its amp envelope has released, then destroys it. Shaker's strokes therefore run for as long as the release lasts. The device stores amp release inverted (32767 is its shortest release), so the earlier presets' release of 2000 was close to the longest setting, and the pattern kept playing and fading long after the key came up. Every Shaker preset now uses release 32767, the device minimum, so the sound stops on key up with only the stock minimum release as the tail. A raised Release on the device brings a fading tail back on purpose. Existing projects keep the envelope they saved; reload a Shaker preset on the track to get the new release.

## Velocity

The engine is not given velocity (only pitch, knobs and transport), so velocity sets intensity through the stock level stage with sensitivity 22937. Accents within the pattern are the engine's own.

## Screen

The shell of the chosen material shakes from side to side while a key is held, tilting into each stroke. At each turn the beads fly to the far end; Grain sets how many beads show (3 to 8). With every key up the shell settles and the beads drop to the bottom. Reduced motion keeps it still. The screen is given no tempo, so the shake runs at about four strokes a second rather than following the BPM.

## Kit 020 sound

The shells ring less (lower pole radii; the old egg, tube and seeds shells rang as narrow peaks between 7 and 13 kHz), the beads are denser and each collision smaller (the grain), the noise has a gentle zero near Nyquist, and each material ends in a soft lowpass, so a filter on the top end is no longer needed. The bead sum is kept in range with headroom and a saturating add. Softegg is new: an egg of fine sand moved gently, inspired by the soft shaker on Bon Iver's "There's a Rhythmn". It is synthesized (no samples); its spectrum was checked against a measured egg shaker recording and voiced darker on purpose.

CPU: in the Blackfin simulator (tools/devsim/synth.sh with EXTRA=-DSYNTH_TRANSPORT) one voice averages 9,822 cycles per block, worst 13,639, with the same output hash on host and simulator (1849922805). Eight voices at the worst case are about 109,000 cycles of the 580,000 per block budget. All math is 32-bit integer; the only divides are per hit or per tempo change.

MIT, copyright 2026 Open-XY contributors. The PhISEM concept is Perry R. Cook's (Computer Music Journal 21:3, 1997); no STK code is used.

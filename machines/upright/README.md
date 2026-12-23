# Upright Bass

## SDK 2 migration

Use an SDK build with synth transport support (Open-XY #884).
Kit 056 used engine 251 and page 93. SDK 2 assigns these numbers at build time.
Compare the layouts before you open a copy of a project. Keep the original project and firmware.
If the assignments differ, select `upright` in a new project and restore your settings there.
Check tempo, start position and pattern timing before you save.

A woody plucked upright bass, synthesized with a Karplus-Strong string (no
samples): a finger pluck of coloured noise and a half-sine thump into a
damped delay loop, with a short finger click on top, slides into notes and a
dead-note thump. Two modes:

- Play: chromatic. Each new note plucks, sliding in from just below (Slide
  sets how far and how fast, 0 is a clean attack). With Mono playmode a new
  key while one is held slides there legato with no new pluck.
- Pattern (Mode major or minor): pick the Key, then hold any keyboard key: each of the 12 keys
  plays its own bass line in that Key, locked to the tempo (the song
  transport when it is playing). The octave you play in moves the line up
  (C4 and below is the low register). Tuned for 75 to 120 BPM, sweet spot 85
  to 90.

## Controls

| Page | Knob | Control | Job |
| --- | --- | --- | --- |
| 1 | 1 | Tone | Dark wood to bright gut (the loop filter) |
| 1 | 2 | Pluck | Soft thumb to snappy finger, with more finger noise |
| 1 | 3 | Slide | Grace-note slide in, and the legato glide time (up to about 180 ms) |
| 1 | 4 | Level | Output level |
| 2 | 1 | Mode | play, major or minor. Major and minor play the pattern lines in that scale. The screen header shows the word (play, major, minor) |
| 2 | 2 | Key | The 12 keys C, Db, D, Eb, E, F, Gb, G, Ab, A, Bb, B (C# is shown as Db and so on). The screen header shows the key with an m in minor, for example Am |
| 2 | 3 | Feel | Straight at 0, as written at 50 percent, deep swing and lay-back at 100 |
| 2 | 4 | Decay | How long a note rings, about 0.3 s to 4 s |

Press a knob to switch pages, then turn: Mode and Key never need push and
turn. Velocity comes from the stock level stage.

Full 16 action map (kit 014):

| Action | Knob 1 | Knob 2 | Knob 3 | Knob 4 |
| --- | --- | --- | --- | --- |
| Turn | Tone (page 1) or Mode (page 2) | Pluck or Key | Slide or Feel | Level or Decay |
| Press | Switch page 1 / page 2 (all four knobs) | same | same | same |
| Shift + turn | Same parameter at one tenth the rate (enums step as usual) | same | same | same |
| Shift + press | Stock (not available to the engine) | same | same | same |

Kit 014 fix: on the device kit 013 showed Key as a number. Since synth pages show enum values as numbers, the screen now writes the header itself on page 2: Mode as a word and Key as a note name. Major or minor moved from the Key list into Mode, so Key is just the 12 note names. Projects saved with kit 013 Upright patterns will read their old Mode and Key values differently: set them again.

## Lines per key (pattern mode)

| Key | Line |
| --- | --- |
| C | Root-fifth two-feel |
| C# | Walking |
| D | Neo-soul syncopated |
| D# | Boom bap line |
| E | Soul eighths |
| F | Octave pops |
| F# | Dilla long notes |
| G | Half-time ballad |
| G# | 12/8 soul ballad |
| A | Funk ghost sixteenths |
| A# | i to iv vamp |
| B | Walking ii-V |

Every line is two bars long. Roots sit from E1 up to D#2, like the low strings.

Presets: default (play, mono), walking (major, C), neo soul (minor,
A), thumb (dark and short), slap (bright and snappy).

## Screen

The outline of a double bass with its string down the middle. A note plucks
the string: it swings wide, then settles over the Decay time; Pluck sets how
far. While a pattern is held it keeps moving. The lamp at the top right is lit
in pattern mode. Reduced motion keeps the string still.

MIT. Built on the open-xy SDK by etcetc000.

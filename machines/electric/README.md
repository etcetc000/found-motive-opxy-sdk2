# Electric

## SDK 2 migration

Use an SDK build with synth transport support (Open-XY #884).
Kit 056 used engine 90 and page 97. SDK 2 assigns these numbers at build time.
Compare the layouts before you open a copy of a project. Keep the original project and firmware.
If the assignments differ, select `electric` in a new project and restore your settings there.
Check tempo, start position and pattern timing before you save.

An electric guitar for OP-XY (kit 030), built on the acoustic Guitar machine.

- Six Karplus-Strong strings with a pickup comb, then a drive stage
  (soft clip with make-up gain) and a two-pole cabinet.
- Patterns: the 30 Guitar strum and pick patterns, plus 10 riffs (power
  chords, palm mutes, gallop, alt rock). Chords change mid-pattern without
  restarting it.
- Modes: Notes plays keys as single strings; Lead is one legato voice that
  slides between keys (Strum sets the slide), follows the pitch bend at once
  and adds a delayed 5.5 Hz vibrato (Human sets the depth).
- 32-bit math only. Devsim worst case 125,151 cycles per block.

Credits: built on etcetc000's open-xy (MIT); see LICENSE.

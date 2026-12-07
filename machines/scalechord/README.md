# Scale Chord note player

Scale Chord sits on a track in front of whatever instrument that track uses. The sequencer stores the note you pressed. When that step plays, the player builds the sounding notes again from the saved knobs, so the same settings play the same chord.

The note-player interface is [Open-XY](https://github.com/etcetc000/open-xy) pull request [62](https://github.com/etcetc000/open-xy/pull/62), branch `firmware/native-players` at `582e5939`. That work is MIT, copyright the Open-XY contributors (etcetc000). This machine is original code under the same license. It does not copy the Chords player. The page follows that example's rules: 24 dots and one text line. This copy is built on Open-XY SDK 0.0.2, staging `8e62a331`. Keyboard octave comes from the SDK octave publisher that sample engines already use.

## What you hear

| Mode | Result |
| --- | --- |
| Scale | One note. A note that is not in the scale moves up to the next scale note. |
| Chord | That snapped note is the root. The player sounds the diatonic chord of its scale degree. In C major that is C major, D minor, E minor, F major, G major, A minor, B diminished. |
| Off | The key is left alone and the instrument plays it. |

Scales: major, minor, Dorian, Mixolydian, harmonic minor, major pentatonic, minor pentatonic. Pentatonic chords stack every second scale note, so C major pentatonic degree one is C E A.

Scale (K3) sits on stock's continuous encoder. Since kit 006 the seven scales repeat three times across its travel, so each option needs a third of the old rotation and the list wraps from minor pentatonic back to major.

Every chord tone carries the velocity of the note that triggered it, live or sequenced. Kit 006 also folds a velocity reported on a wider scale (8-bit, 16-bit or Q31) down to MIDI 1..127 instead of clamping it to 127, which would have played every tone at full velocity.

Variations, remembered per scale degree while the player stays selected:

| Variation | Notes |
| --- | --- |
| Triad | Scale steps 0, 2 and 4 |
| Drop | The triad with its fifth one octave down, under the root (second inversion). C major plays G below, C, E. Shown as "drop" |
| 7th | Those three, plus scale step 6 |
| sus2 | Steps 0, 1 and 4 |
| sus4 | Steps 0, 3 and 4 |
| low 3rd | The triad with the third lowered one semitone |
| add9 | The triad plus the scale's second, one octave up |

Turning Variation stores that shape on the degree you played most recently. The store happens when the next note arrives, because a knob turn does not call the player by itself. The screen shows the new name straight away. The first notes, before any degree has its own shape, all use the Variation knob.

Tones use delay 0, so they wait for the next player step and then sound together. Pitches above 127 are left out. `press` does not allocate.

## Knobs

The stock Maestro controller still owns the encoders: 64 steps, 4 steps, smooth, and off or on. This player's labels do not match those counts, so the open-xy player layer rewrites the stored word (`reshape_knobs` in the player SDK, MIT, same project as pull request 62). That code is not a patch of the stock OS image. Chords is unchanged, because its enums already match the stock counts.

| Encoder | Control | On the device |
| --- | --- | --- |
| 1 | Key, C through B | One click, one key. The screen prints `C#`. The parameter list spells that `C sharp`, because an enum label cannot contain `#`. |
| 2 | Scale, Chord, Off | Three positions. Another click at the end stays on Off. |
| 3 | Scale | The smooth knob. Every scale is a zone of that knob. |
| 4 | Variation | One click, one shape: triad, drop, 7th, sus2, sus4, low 3rd, add9. |

The hook assumes the controller adds its usual step to the stored word and stops at the ends. One click up from triad is drop. Six clicks up reach add9, and another click stays there. If a click writes full-scale or zero and ignores the stored word, that click moves one shape and a repeat of the same write does not walk the rest. A fast spin of the key encoder counts at most 16 keys in one pass. The scale knob is not given artificial detents.

Player type 7, page 85. Chords in the same SDK build is type 6, page 84. The player does not read which instrument is on the track. Off passes the key through, and the instrument's own parameters are a different set of words, so any engine on the track can sit behind it.

## What is saved

`State` is cleared when the player is selected and is not written into the project. The four parameter words are saved.

Per-degree shapes live in `State`, so they last while you keep the player selected, including while the sequencer plays. They are gone after you select the player again or reload the project. Every degree then uses the Variation knob, which is saved. A pattern that uses one shape for every degree comes back the same. A pattern that uses a different shape on each degree comes back as that one knob setting.

There is a second store for the seven shapes. `pack_variations` writes 7 times 3 bits into the low 16 bits of the Key word and the Mode word, with the marker `0x5A5` in the Mode word. `steps()` reads bit 16 and above, so Key and Mode do not move. On a freshly cleared `State`, `press` uses that table when the marker is present. The tests cover the round trip, and a zeroed player then plays the packed shapes.

The knob hook rewrites the high half of Key, Mode, and Variation and keeps the low 16 bits. It does not write the marker, so turning a knob on the device does not save the per-degree table. A project that already contains the marker plays the packed shapes. This machine never writes that marker itself.

## Screen

The picture is two octaves of a keyboard whose left-hand key is the root of the selected key. The same scale lights the same dots in every key. The line reads the key, the scale, and the last chord, for example `C major  D min7`.

## Sequencer, and why this does not bake chords

`press` is the player's note-on. The adapter comment says the call comes from the sequencer, live or played back. Returning true takes that one note. The plan is written into a Maestro chord record inside the player object (`play_plan` in `players.cpp`). Stock's clocked step, vtable `+0x34` (`0x8d57c97c`), later plays those tones. This machine never calls a step-insert function. There is no such function in the public headers.

Holding a step and playing one key therefore stores that key. You hear the chord. When you hold the step again, the light is the key you played, not the other chord tones. Playback calls `press` with the stored key and the player builds the chord again. That is deterministic from the saved knobs, with the persistence limit above.

### What a bake hook would need

Baking would write every tone of the plan into the held step as ordinary notes, so the step still shows them after the player is Off. That is a different path from `press`.

The profile's player edits are only:

| Address | Role |
| --- | --- |
| `0x8d57de60` | Factory. Builds an owned type as a Maestro. |
| `0x8d58742c` | Project load. Keeps an owned type instead of replacing it with Arpeggio. |
| `0x8c0afca2`, `0x8c0affa6` | Page controller type query. |
| `0x8d5bbf50`, `0x8d5bbfd8` | Type and name. |

None of those is the step editor. The ABI and the platform sources do not name a step-record address, a per-step note list, or a live-record insert. Known nearby facts:

- A pattern stores its player type at `+0x34`. Projects save that byte and the eight parameter words.
- The player object pointer table is `0x84f055d0`. The slot is `0x84f05610 + (track << 16)`. SDK `State` is at `+0x800` in that slot.
- Parameters are `0x8d584a70(track)`, the track's eight words. `press` sees the first four.
- Note-on is `(object, note, 0, flag, velocity)`. The adapter ignores `flag`. Nothing documents it as a record bit.
- The factory is called without the selection flag so stock does not clear a Maestro chord recorded inside the player object. That chord is the player's own memory, not a sequencer step.
- The clocked step "plays the tone through the sequencer". It consumes chord records that `press` already built. It is the sound path. If those tones re-entered note-on, each chord note would be snapped and chorded again.

A hook would have to find the step-hold writer, tell a held step apart from playback and from live playing, and insert the plan's pitches at the step-storage layer after the player. Inserting them as new key presses would feed them back into `press`. The step's note capacity, velocity, length and lock layout are not in this branch. A wrong site in `os.ldr` can corrupt a project or halt the device. This machine does not add a patch.

Difficulty: the player itself cannot do it. The missing piece is new reverse engineering of one stock function, then a reviewed profile hook and a device test. That is a firmware change, not a player change.

### Fallback to try on hardware

Live record might be a bake if the clocked step's tones join the record buffer. The branch does not say that they do. The safer reading is that record stores sequencer input and the clock only sounds notes.

Worth one device pass, without treating it as done: arm live record, play one key in Chord mode on a beat, stop, set the player to Off, and hold the step. If the chord notes are lit, live record baked them. Delay 0 still waits for the next player step, so they may land on the following step, and the original key may be stored as well. Turn the player Off after that, or playback will build a chord on every stored note. If the step shows only the one key, live record is not a bake, and the way to keep the chord with the player Off is to play the chord notes yourself.

## Open questions

- Delay 0 sounds on the next player step, not in the same moment as the key. How late that feels is untested on hardware.
- Whether the four player words can be parameter-locked per step. `press` reads the track words. The ABI describes locks for the instrument page, not for the Maestro controller. A lock on one step is untested.
- A key released before a delay-0 tone has been played is stock's clock. That path is untested on hardware.
- Two held chords that share a pitch: stock note-off is per recorded key, not reference counted, so releasing one key can cut a pitch the other chord still holds.
- Nothing here was flashed. Host tests do not measure the device, and this environment has no Blackfin toolchain, so the firmware image was not compiled here.

## Kit 007

New Drop shape, one click after triad. Because the list grew in the middle, a kit 006 project that saved a Variation other than triad can open on a neighboring shape (a saved 7th opens as drop). Re-pick the shape once. Drop chords carry the played velocity and replay the same notes from a recorded pattern. Host tests cover every key, scale and degree.

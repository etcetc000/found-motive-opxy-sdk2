# Guitar

## SDK 2 migration

Use an SDK build with synth transport support (Open-XY #884).
Kit 056 used engine 63 and page 96. SDK 2 assigns these numbers at build time.
Compare the layouts before you open a copy of a project. Keep the original project and firmware.
If the assignments differ, select `guitar` in a new project and restore your settings there.
Check tempo, start position and pattern timing before you save.

A warm, close-mic acoustic guitar synth for the OP-XY, built with the Open-XY SDK by etcetc000. Pick a Key and a Mode; each key on the keyboard then plays the chord of that scale degree, strummed in a pattern locked to the song tempo. Keys outside the scale play borrowed chords. Every string is a real recorded note of a Martin HD28, tuned to within a cent, so chords are exactly in tune.

## Controls

Page 1 (turn the four knobs): Key, Mode, Pattern, Human.
Page 2 (press any knob to switch; Shift + turn for fine steps): Touch, Room, Tape, Strum.

| Control | What it does |
| --- | --- |
| Key | C to B. The screen header names it, with "m" for the minor modes (for example "Am"). |
| Mode | major, minor: plain triads. maj7, min7: sevenths on the degrees that suit them (Cmaj7, Dm7, G7, Am7, Fmaj7...). maj add, min add: add9 and sus colours (Cadd9, Gsus4...). Each colour falls back to a cleaner chord where it would turn muddy on a guitar. |
| Pattern | folk 8, ballad (two bars), island, neosoul, regton (dembow), waltz (3/4), pop 16, slow arp, muted, single (one strum per key), then five fingerpicking patterns: travis, arp bal, roll, p-i-m-a, slowpik (see Fingerpicking below). |
| Human | 0 is machine tight; the default 35 percent already plays like a person. Scales everything in Feel below. |
| Touch | Lower half Finger, upper half Pick; the header shows "finger" or "pick" while you turn it. Within each half it sweeps dark to open (a gentle low-pass; Tape darkens it a little more). Old Tone settings map to the Pick half unchanged. |
| Room | A small, close wooden room. 0 is dry. |
| Tape | Tape saturation (soft clip, drive 1x to 4x) and slow wow up to 4 cents at full. |
| Strum | Strum speed: 4 ms (tight) to 60 ms (slow rake), scaled by velocity. |

Keyboard: the octave you play in picks the register, for strums and picking alike. Below the default octave: low open or barre shapes with the root in the bass on the low E or A string, top string left out, a slightly darker tone. The default octave: the full open or barre shapes. Above it: brighter upper-position four-string shapes on the D, G, B and high e strings (frets 4 to 12). Every shape is a playable fingering of the same chord. Velocity sets how hard the pattern strums (70 percent sensitivity in the presets).

Chords in C major: C, Dm, Em, F, G, Am, Bdim on the white keys. Borrowed on the black keys: Db (bII), Eb (bIII), F# key plays IV, Ab (bVI), Bb (bVII). In minor: Db (bII), E key plays bIII, F# key plays iv, A key plays IV, B key plays V. In the 7 and add modes borrowed major chords become maj7 or add9.

Patterns lock to the transport BPM (made for 75 to 120, mostly 85 to 90) and to the song position when it is playing. A new key never restarts the pattern: with the transport stopped the guitar keeps its own running clock, shared by every voice, so a legato overlap, a new voice, or a quick re-press within about 0.3 s of the last sound only changes the chord. Changing key keeps the pattern where it is: a change just after a beat re-strikes that beat with the new chord, otherwise the old chord is damped and the next beat plays the new one.

## Feel (kit 016b)

Human scales all of this:

- Timing pushes and pulls in a smooth random walk (a few strokes ahead, then behind), plus a little jitter. Beat 1 is held tightest, other beats a bit looser, offbeats loosest, and offbeat ups lay back up to 3.5 ms.
- Beat 1 and the backbeats are accented, offbeats sit back, ups are lighter, and the level swells over four bars with a slow random drift on top.
- Every stroke has its own speed, from quick flicks to lazy rakes. The hand speeds up through a strum. Ups often catch only the top three strings. Full downs sometimes miss the top string or skim past the bass. Level tapers across the strings.
- Offbeat ups are sometimes ghosted or missed. On the last eighth of a bar the up sometimes catches open strings as the fretting hand lifts for the next chord.
- Changing chords lets the strings fall away with a faint finger noise. Down strums carry a touch of pick noise.
- Every note varies slightly in pitch (under a cent), start point and brightness. Harder strokes are brighter, ups thinner and brighter.
- Strings the pick skipped keep ringing. A re-struck string hands over smoothly (about 12 ms for the same note, 4 ms for a new fret).

## Finger and Pick (kit 016c)

Pick keeps the 016b sound, with the very first moment of each note eased: a half-millisecond fade-in and a slightly darker first 6 ms that open to the note's brightness.

Finger is a thumb or fingertip strum:

- Each string fades in over 5 to 7 ms and starts about 2 ms into the recording, past the pick's click.
- Each note opens from dark to its brightness over about 17 ms, and the whole sound sits a little warmer.
- The sweep is slower (about 1.6x the strum time plus 14 ms) and steadier from stroke to stroke.
- Strings are closer in level (taper and random level about half of Pick).
- No pick noise, only a faint flesh brush. Palm chucks are softer.
- Upstrokes become fingernail brushes: lighter, slightly brighter, with a 2 to 3 ms fade-in on the top strings.

## Fingerpicking (kit 016c)

The five picking patterns pluck chord tones one at a time. Every note rings on into the next (a new note only stops the same string). All of them lock to the tempo and always use the flesh attack, even with Touch on Pick. Human timing and dynamics apply. The thumb (bass) notes are played stronger than the fingers (pattern velocity about 170 to 215 against 115 to 150).

| Pattern | What it plays |
| --- | --- |
| travis | Two bars of swung 16ths. The thumb alternates the bass on the beats, the top string carries the melody and the inner notes stay quiet. Pinches roll slightly. |
| arp bal | Two bars of eighths with 16th motifs; the melody peaks on beat 2. |
| roll | Two bars of 3+3+2 rolls in eighths, with a 16th ornament in bar 2. |
| p-i-m-a | Two bars of eighths: thumb, index, middle, ring per half bar, with a pinch and a 16th ornament in bar 2. |
| slowpik | Two bars of sparse, uneven phrases, every note left to ring. |

Feel (kit 016e):
- Every picked note has its own place in a groove map.
  - The thumb sits on the grid.
  - Notes before a beat push early by 2 to 8 ms, and inner notes after a beat lay back by 3 to 6 ms.
  - Pinch fingers land 8 to 11 ms after the thumb.
  - The map scales with Human, and the random drift is a quarter (thumb) or half (fingers) of before.
- The phrase breathes: it rushes slightly into the middle of the two bars and settles at the ends.
- The 2nd and 4th 16ths swing late.
- Dynamics are written per note. The thumb is steady, the top-string melody is accented on chosen beats, and inner notes are quiet or ghosted. Velocity maps to level on a squared curve, so ghosts sit far below accents.
- Picked notes are flesh pads. Each fades in over 8 to 15 ms, starting about 4 ms past the pick click. The tone starts very dark and opens over about 45 ms, and the overall sound is darker.
- Strums get a light groove too: the last eighth of a bar pushes, and offbeats lean back.

Presets: thumb (Finger ballad), fingers (Finger neosoul), softcab (Finger cabin), travis, pima, slowpick.

## Sound

Fifteen recorded notes of a Martin HD28 Vintage (E2 to B5, every three semitones), each played at the nearest pitch with a per-note cents correction measured from harmonics 2 to 5 (the recordings run 8 to 14 cents flat). Measured after the engine: every pitch from MIDI 36 to 86 is within 0.9 cents. Each note keeps its first 64 ms at 32 kHz (the pick attack) and the ring at 24 kHz.

Strings sound in order with per-string spread, down strums low to high, up strums high to low on the top strings, accents from the pattern and velocity. Muted chucks are synthesized: the ringing strings are damped and a short filtered noise burst plays, since no CC0 muted recordings exist for this guitar.

## Credits and licenses

Code, patterns and voicings: original, MIT, copyright 2026 Open-XY contributors. SDK: Open-XY by etcetc000, MIT.
Samples: Jeff Learman, Martin HD28 samples, from the Discord SFZ GM Bank (instrument 026), CC0 1.0. See SAMPLES-LICENSE.txt. Trimmed, retuned, resampled and encoded by tools/kit016_guitar.py.

## Notes mode (kit 016g)
Mode's last value, `notes`, plays each key as its own plucked note (up to 6 at once, preset `notes`). Key and Pattern are ignored; Touch, Room and Tape apply. Notes take a plausible string, a note on a busy string fades the old one smoothly, and each strike varies a little (start, onset, a cent or two, level, pluck noise).

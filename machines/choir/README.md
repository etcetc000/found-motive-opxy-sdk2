# Choir

SDK 2 uses the ID `fmchoir` because the catalog already contains a different `choir` machine. Kit 056 used engine 130 and page 90. Back up old projects and compare the layout before loading them. Do not assign a Kit 056 Choir preset to the unrelated catalog synth.

A choir synth for the OP-XY, built with the Open-XY SDK by etcetc000. Eight wooden singers, bass to soprano, each with its own range, voice and habits. Every note goes to the free singer whose range suits it best, so a chord spreads across the choir. Inspired by Teenage Engineering's Choir (eight hand-made beech singers, after the 2007 Absolut Choir installation); this is original DSP, with no TE code or samples, made out of admiration for that instrument.

The sound: a glottal pulse (Rosenberg-style flow derivative) with per-period jitter and shimmer, a spectral tilt, breath noise in the open phase, four formant resonators morphing between a, e, i, o and u (published sung-vowel averages for bass, tenor, alto and soprano), a short consonant onset (m, n, l, d or t), and a wooden body resonance with two early reflections. Vibrato fades in after the onset.

Singer ranges (MIDI notes): bass 40-60, baritone 43-63, tenor 46-67, contralto 52-72, alto 54-74, mezzo 57-77, mezzo 59-79, soprano 61-81.

Page 1 (press to switch pages):

| Knob | Control | Effect |
| --- | --- | --- |
| 1 | Vibrato | Depth up to about 70 cents, fading in over about 0.37 s; each singer has its own rate (5 to 6 Hz) |
| 2 | Conson (Consonant) | Onset consonant: none, m, n, l, d, t |
| 3 | Vowel | a, e, i, o, u, morphing in between |
| 4 | Space | Wooden body resonance and early reflections |

Page 2:

| Knob | Control | Effect |
| --- | --- | --- |
| 1 | Fill | Extra singers: 0 sings only the pressed notes, full sings all 8 (3 keys at 0.4 sing 5) |
| 2 | Vary | How far each singer's vowel (up to 2 vowels) and consonant may stray from the knobs on each onset |
| 3 | Human | Per-singer detune, timing and drift |
| 4 | Level | Output level |

## Variation per performance

On each onset every singer picks its own vowel and consonant inside the range Vowel, Consonant and Vary allow, with a cheap PRNG, and never repeats its last pick, so a repeated identical chord never sounds the same twice. Vary 0 sings exactly the knobs.

## Fill

Extra singers double the held notes in other octaves or intervals (octave down, octave up, fifth, fourth down, and so on), each with its own detune and timing, rendered inside the voices of the held notes. The whole choir is capped at 8 singers.

## Velocity, release

The engine is not given velocity, so velocity sets level through the stock level stage with sensitivity 22937. Presets use amp release 30000 (the device stores release inverted, 32767 is shortest) for a short tail.

Presets: Default, Ensemble, Hum, Chapel, Chant.

## Screen

The eight singers stand in a row in black and white. One lights up for each held note, more with Fill (the screen gets no pitches, so it lights them from the middle out rather than the exact singer). Lit singers open their mouths in the vowel's shape and sway; their mouths flutter with Vibrato, and a breath line over the choir swells with the number singing. Reduced motion holds still.

Historical Kit 056 CPU data from the Blackfin simulator (tools/devsim/choir.sh, hash 2216206777). SDK 2 still needs a device profile. In the original tests, all knobs maxed with 8 keys, worst 120,138 cycles per 64-sample block (average 99,223); one key at full Fill (8 singers) 86,234; default with 8 keys 119,480; one key 14,996. Budget is 580,000. All math is 32-bit integer with no per-sample divides.

MIT, copyright 2026 Open-XY contributors. Choir is a product of Teenage Engineering; this machine is an independent homage.

## Kit 025

Back to the kit 018 sound with the kit 019 loudness and soft ceiling. The
Real knob and the VocalSet grains are gone, knob 8 is Level again, and
SAMPLES-LICENSE.txt is kept as SAMPLES-LICENSE.txt.bak since no samples ship.
One addition: with 3 or more notes held, the upper formants (F2 to F4) are
trimmed slightly, about -0.3 dB at 3 notes, -0.6 dB at 4, -1.8 dB at 8 and
above, so stacked chords are less harsh. One and two notes are bit identical
to kit 019. The 024b onset de-click was not ported: that pop came from the
grain path, and the synth path does not pop.

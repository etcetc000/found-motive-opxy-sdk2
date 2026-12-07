# Vocal Tune

Sample engine 40 on stock drum page 7. It snaps a recorded pad to a key and scale, shifts formant, and can add one or two backing voices. Built on open-xy by etcetc000.

This is a recorded-pad effect. It is not live auto-tune.

## Knobs (kit 006)

| Encoder | Plain | Shift |
| --- | --- | --- |
| 1 | Pitch in ten-cent steps. Press resets | Stock reverse |
| 2 | Stock start trim | Turn: key. Press: strength Open, Subtle, Medium, Hard |
| 3 | Stock end trim | Turn: scale Major, Minor, Chrom. Press: harmony 0, 1, 2 |
| 4 | Turn or press: play mode key, oneshot, loop | Turn: stock volume. Press: formant preset 0, +3, +6, -6, -3 |

Captions: row one shows key and strength, for example `A Medium`. Row two shows scale, harmony and formant, for example `Minor +2 F-6`.

## Live parameters

The eight live slots follow the Timestretch layout so the stock page overlays line up: pitch, start, end, play (loop, pad, play), reverse (off, pad, on), formant (plus or minus 12 semitones, added to the preset), tune mix (0 dry to 1 tuned) and volume.

## Play modes

Loop wraps between the trims; the seam fades out and back in over a few milliseconds. Key and oneshot both play to the end trim: the engine does not receive note off, so a true gated key mode needs an OS hook. The end trim fades out over about 10 ms instead of stopping hard, and every start fades in over about 3 ms.

## Pad word

New saves use tag bits 13..15 = 111 and a mixed-radix index of key (12), scale (3), strength (4), harmony (3), mode (3) and formant preset (5). Older pad words still load: their key and strength stay, scales fold onto major, minor or chromatic, formant snaps to the nearest preset, and mode is oneshot.

## Limits

Harmony 2 is the heavy setting. Several pads at harmony 2 can crowd the block. The host test prints a scaled instruction estimate. That number is not a device measurement.

## Kit 007 changes

Pops between notes. In kit 006 a new grain snapped its output center to the
source pitch mark whenever the shift came within 8 cents of zero. On every note
change and vibrato crossing this started grains partway through their window,
and the windows could also leave gaps that dropped to the dry read. Now:

- the output mark chain is phase continuous, with one synthesis hop per grain
  and no grain starting closer than its own half window;
- source marks follow the output time and repeat or skip one period when they
  drift (TD-PSOLA), so nothing sounding is ever reset;
- windows always overlap;
- the strength-dependent pitch glide is unchanged;
- near unity with formant 0, a new grain reads the source exactly where the
  output is, so untuned notes still play back sample-true (correlation 0.999).

tests/clicks.cpp sings a sweep of off-scale notes with slides and vibrato and
measures the click energy (second difference above 4x local RMS):

| Feel   | kit 006 energy / events | kit 007 energy / events |
|--------|-------------------------|-------------------------|
| Subtle | 0.111 / 15              | 0.00007 / 0             |
| Medium | 0.107 / 14              | 0.00000 / 0             |
| Hard   | 0.139 / 16              | 0.00000 / 0             |

Formant. Negative presets used the size of the shift for both signs, so -3
and -6 sounded like +3 and +6 (q12 ratio 4871 for both). Negative shifts now
use the reciprocal: -3 is 3444 and -6 is 2896. The spectral centroid now orders
-6 588 Hz, -3 749, 0 835, +3 985, +6 1064 (kit 006: -6 1067, -3 986).

## Kit 008 changes

Overload on hardware. Root cause (device side): one voice cost far more than
any other machine. In the Blackfin simulator (tools/devsim/vocal.sh, a sung
one second phrase, 6 pad settings by 3 transpositions, 700 blocks each) the
kit 007 lead averaged 64,497 cycles per 64 sample block, and with two backing
voices up to 308,258 worst case. The device has roughly 580,000 cycles per
block for everything, so two or three voices overloaded it.

Kit 008 cuts the live cost with bit-identical output (same output hash,
3599264248, on host and simulator, before and after):

- the glide coefficient is computed once per block, not with a divide per sample;
- the two pitch words around the playhead are unpacked once per hop;
- backing voice spacing (scale walk, hop scaling, read rate divide) is
  remembered while its inputs stay the same, instead of every sample;
- mono source reads are inline;
- the rounded overlap-add quotient uses an unsigned divide.

| Setting | kit 007 avg / worst | kit 008 avg / worst |
|---|---|---|
| Lead only, Hard | 64,497 / 83,209 | 52,101 / 67,929 |
| Octave voice | 131,975 / 169,527 | 89,841 / 113,919 |
| Two voices, loop, formant -5 | 227,729 / 296,200 | 123,709 / 158,299 |
| All 18 runs | 149,882 avg, 308,258 worst | 93,551 avg, 165,341 worst |

Background render. The pitch analysis already runs once per sample on the
stock file worker, outside the audio callback, with the "Preparing sample N%"
popup as the busy indicator; until it finishes the pad plays the dry sample.
A full bounce of the tuned result was not added: the tuned sound depends on
the pad Tune settings, the note transpose and the live Pitch, Formant and Mix
knobs, while the SDK analysis service is keyed only by the sample and is not
re-run when settings change. Bouncing would need a new firmware-side hook to
re-prepare per pad setting, which cannot be checked without a device. The
dry sample is untouched either way.

## Kit 021 changes: freeze

Freeze renders the tuned pad once, when the sample is prepared, so playback
costs a read instead of the live pitch shift. Shift is not needed: hold
encoder 4 and turn right for Frz, left for Live. A press and a plain turn still
step the play mode. The Shift caption shows ` Frz` while it is on.

- Prepare (the stock file worker, not the audio callback) renders the tuned mix
  for the last pad edited or assigned, or for the default pad, into the
  analysis area after the pitch words. It runs in steps of at most about 37M
  simulator cycles. The 2 MiB analysis budget holds about 20 seconds; a longer
  sample gets pitch words only and plays live.
- The frozen render plays only when it matches: Frz on, no note transpose, no
  reverse, Mix full, live Formant at the preset, and the same key, scale,
  strength, harmony and formant as the render. Anything else plays live, as in
  kit 020.
- When the pad settings change, the next neutral note played from the start
  of the sample records a new render as it plays (the engine writes the
  analysis area through a const_cast; the SDK has no write path for it).
  After that note ends, playback is frozen again.
- Switching between live and frozen in the middle of a note fades in over a
  few milliseconds, which can be heard as a short duck.
- Frozen output is bit identical to live output (tests/freeze.cpp, and a
  6 second demo at Open and Medium with 2 harmonies and formant -3).

Also fixed: one isolated voiced hop with no voiced neighbour (a breath or a
consonant read as pitch) is now unvoiced, which removed the tick near 3.97 s
in the formant -3 demo, and formant -3 relaxes smoothly on voiced onsets.

Device simulator (tools/devsim/vocal.sh, all 18 runs): live 97,798 average,
168,976 worst (kit 020: 93,551 and 165,341); frozen 14,114 average, 15,779
worst. Prepare: 22 steps, worst step 37.27M cycles, 291.8M total.

## Kit 025 changes: freeze per key

Kit 021 freeze rarely engaged. Root causes:

- Prepare ran once per sample with the settings of the last edited pad, not
  the pad that owns the sample, so most keys rendered with the wrong settings.
- The re-freeze only recorded a note from trim start 0 at the preset formant
  with full mix, so a trimmed key, a live formant change or a lower mix never
  refroze.
- When a sample did not fit the 2 MiB budget, the whole analysis failed, so
  that key played dry with no tuning at all.
- A plain K4 turn changed the play mode and freeze was already on by default,
  so "turning freeze on" did nothing visible. The only sign was " Frz" on the
  Shift row.

Now:

- A plain K4 press toggles Frz and Live. A K4 turn (held or not) steps the
  play mode.
- Every key holds its own render, made from its own sample at native pitch
  with that pad's settings (key, scale, feel, harmonies, formant, mix, trim
  start). Changing a setting invalidates it; the next full play renders again.
- A transposed note (track transpose, pad pitch or a page 7 octave) plays
  live. Resampling the render would be cheaper but it also speeds the vocal up
  and moves the formant (at +12 the take plays twice as fast and sounds
  chipmunked), so live keeps the sound right.
- Budget: a freeze takes 2 bytes per sample frame (about 517 KiB for 6 s at
  44.1 kHz) on top of the pitch data. A key only gets a freeze slot if it
  fits with a 128 KiB reserve, otherwise it gets pitch data only (about 3.4
  KiB per 5 s) and still plays tuned live. About three 6 s keys or four 5 s
  keys freeze; the rest show Full.
- Shift caption, first word: Live (freeze off), Frz (frozen, plays the
  render), R42% (rendering, percent done), Frz? (needs one full play to
  render), Full (no room, plays live), Wait (analysis not ready). Example:
  "Frz D Medium".

Step by step on the device:

1. Record or load the vocal on a key, open its pad in Vocal Tune.
2. Set key and scale, feel, both harmonies and formant -3 as you like them.
3. Hold Shift: the caption reads "Frz? C Medium" (or "Live ..." if freeze is
   off; press K4 to switch to Frz).
4. Play the key once at its native pitch and let it play through to the end
   (no retrigger, keep the gate held for a oneshot). The caption counts up
   R10% ... R99%.
5. When it reads "Frz", every later play of that key uses the render.
6. Repeat on other keys. If a key reads "Full", the budget is used up: it
   still plays tuned live.
7. Press K4 to go back to Live at any time; press again to return to Frz.

Limit: a render needs one uninterrupted native pitch play of the trimmed
region. A retrigger or early release abandons it and the next note retries.

Cost (host, 64 frame block): live 2.8 us, frozen 0.6 us, about 4.5x less.

## Kit 025b changes: one-button freeze

Kit 025 freeze still showed "Frz?" on a trimmed short sample. Root cause:
the capture recorded only during one uninterrupted note that started at the
trim start, at transpose 0, and it was validated only on the last block of
the trim. The SDK voice never tells the OS it is finished, so the OS ends a
voice on its own timing (gate release, envelope, retrigger, choke). A note
that ended one block early threw the capture away. Any transpose blocked
it. The caption also matched the status by a hash of the region, and the
panel's copy of the region could differ from the audio copy, so it fell back
to "Frz?".

- One button: a plain K4 press switches the pad to Frz right away with its
  current settings. A second press goes back to Live. A K4 turn still steps
  the play mode. New pads start at Live.
- The render is a background job with its own engine, two engine blocks per
  audio block (twice real time). It is not tied to a note: progress carries
  over from note to note, whatever the gate, pitch or length. One job runs
  at a time, for the sample being played.
- A note that started live stays live to its end, so there is no switch in
  the middle of a note. The next note plays the render.
- Setting change on a frozen pad: it plays live at once with the new
  settings and renders again in the background. Frz stays on.
- Shift caption, first word: Live, Frz 40% (rendering), Frz (plays the
  render), Full (no room, plays live), Wait (analysis not ready).
- Limit: there is no idle hook on the audio side, so the render only moves
  while a note of that pad plays. About half the trim length of playing
  finishes it.
- Device-pattern simulator test: tools/devsim/vocal_freeze.sh.

## Kit 025d changes: K2 freeze, shown on the main screen

Kit 025c never left "Que" on the device. Its render was started by a flag
that only the file worker read, and the stock worker only wakes when a sample
loads, so a press never reached it.

- A plain K2 press (no Shift) toggles freeze. A K2 turn still moves the start
  trim. A plain K4 press does nothing; a K4 turn still steps the play mode.
- The render runs in small pieces from the GUI frame hook
  (sdk_sample_analysis_gui, called by sdk_sample_gui_tick), about 2 s at
  60 frames per second, at most about 6 ms of GUI time per frame. No note is
  needed, and it works on any key.
- The middle of the main (no Shift) screen shows: Live, Frz NN% while
  rendering, Frozen when done, and Error if freeze is on and no progress is
  made for 600 screen frames.
- All Vocal Tune settings are kept, and the formant and mix knobs are part of
  the render. Changing any setting while frozen plays live and re-renders on
  its own; the caption shows Frz NN% until the new render is done.
- Frozen output from the sample start nulls bit exact against live
  (tests/freeze.cpp, tools/devsim/vocal_freeze.sh).

## Kit 026 changes: clean main caption

The kit 025g debug marker is gone. The main (no Shift) caption, and the
first word of the Shift row, now read one of four states:

- Live: freeze is off, the pad plays tuned live.
- Frz NN%: freeze is on and the render is under way (Frz 0% while the
  analysis is still pending).
- Frozen: the pad plays the render.
- Error: no room left to freeze this key (it still plays tuned live), or
  freeze is on but nothing has moved for about 600 paints. Any progress
  clears it.

Plain K4 press and Shift K1 press still toggle freeze, as in kit 025g.

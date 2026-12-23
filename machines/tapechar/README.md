# Tape

SDK 2 send effect on the stock FX page. The stereo delay uses 16,384 bytes of scratch memory. Kit 056 used effect 11. Check the assigned number in the build layout before loading an old project.

On the stock FX page, select `tapechar`. Kit 056 showed `fm tape`. Keep a backup of the original project. If the effect number differs, open a copy, select the new effect and verify every saved control and automation lane before saving.

The return is stereo. Dry is the stock source mixer, so this machine does not add dry audio inside `process`.

## Knobs

| Knob | Id | Default | What it does |
| --- | --- | --- | --- |
| 1 | wow | 0% | Slow (about 0.5 Hz) pitch drift from a smooth, interpolated, modulated delay. Zero is no delay at all. Full swings the delay between 0 and 12 ms |
| 2 | flutter | 0% | Faster (about 6 Hz), smaller drift, up to 0.6 ms of swing, from the same clean delay |
| 3 | drive | 0% | The only control that saturates. Gain 1x to 4x into a soft cubic shoulder, blended in from zero, so a little drive is a little warmth |
| 4 | dust | 0% | Sparse, soft crackle that follows the input level, up to about 40 a second. Silence stays silent |
| 5 | tone | 100% | One-pole low pass. Full is fully open (bypassed). Zero is dark |
| 6 | dry | 0% | Stock dry mixer. At zero and full send the return replaces the source, like an insert. Raise it to blend in the untouched source |

With Wow, Flutter, Drive and Dust at zero and Tone at full, the return is the input, bit for bit.

## Limits

The delay line is 2048 frames per side, full 32-bit samples (one word per sample, like stock delay and Ping Pong), about 46 ms. Kit 007 kept only the top 16 bits per side, so at the quiet levels a device send carries, Wow and Flutter (the only controls that read the line) turned the signal into distortion. The effect counts how many frames it has written and never reads older scratch, so leftovers from another effect are never heard. Outside a send slot the buffer is empty and the return is silence. Host instruction aim is 30000 per block; the host estimate is about 14,800 at the heaviest setting.

## Kit 007 redesign

Kit 006 Tape colored and buzzed everything. Root cause: the wet path always read a fixed 14.5 ms behind the input, and with Dry at its 100% default the stock mixer added that late copy to the source, which is a comb filter. Default drive (25%) and hiss (15%) added to it. Kit 007 starts every control from an exact bypass: the delay is zero until Wow or Flutter is raised, only Drive saturates, hiss and dropouts are replaced by sparse soft crackle, and Dry defaults to 0 and Tone to full. Host tests check the null, and each control alone at low and high settings.

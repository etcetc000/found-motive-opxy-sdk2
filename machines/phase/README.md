# Phase

Mono phase-distortion oscillator. At zero Drive and a centered Bend the corner
sits at half a cycle, so the output is a sine. Raising Drive slides that corner
toward Bend. Color mixes a second harmonic. Level is the output gain.

Up to eight notes, one oscillator each, no shared memory.
SDK 2 uses the ID `phase`. Kit 056 declared engine 241 and page 87.
Compare the build layout before opening a copy of an older project.

## Knobs

| Knob | Id | Default | What it does |
| --- | --- | --- | --- |
| 1 | drive | 0 | How far the phase corner moves away from center |
| 2 | bend | 50% | Where the corner travels (early or late in the cycle) |
| 3 | level | 70% | Output level |
| 4 | color | 0 | Mix of the second harmonic |

## Limits

The voice is a single oscillator. There is no filter, envelope, or unison. The
host instruction budget aimed at for one block is about 15000. Kit 008: velocity
now scales level. The builder's generated init preset had velocity.sensitivity
0, which disables the stock velocity stage. Phase now ships presets
(presets/default.json, sine, bend) with sensitivity 22937 (70 percent). The
SDK still gives the voice no velocity to drive brightness with; on the device,
route velocity to Tone in the preset's modulation page for that.

## Screen

One cycle drawn as an orbit: cosine across, the voice's bent sine up. At zero
Drive it is the plain grey circle. Drive and Bend pull it into a leaning
teardrop with a sharp corner where the phase kinks, Color folds a second loop
in, and Level sets its size. Each note start swells the orbit and spins the
white dot. While keys are held it settles to a gentle hum, and after the last
release it shrinks back and slows. Reduced motion keeps it still.

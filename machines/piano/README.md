# Piano

## SDK 2 migration

Kit 056 used engine 206 and page 88. SDK 2 assigns these at build time.
Keep the original firmware and project. Check the layout before loading a copy.
If the numbers differ, select FM Piano in a new project and restore your settings there.

The portable quadrature loop uses the Kit 056 reference calculation. It replaces
the Blackfin assembly helper. The earlier CPU figures below do not apply to this build.

A sample-free piano synth for the OP-XY, built with the Open-XY SDK by etcetc000. It is a modal model of a struck stiff string: six partials with the slight upward stretch of a real piano string, each ringing on two strings a few cents apart. Upper partials die faster than low ones, the second string decays at half the rate so the tail lingers like a piano's aftersound, and a short filtered noise gives the hammer. High notes fade sooner than low ones. The OP-XY's own envelope still shapes the release.

| Knob | Control | Effect |
| --- | --- | --- |
| 1 | Tone | Soft felt hammer (dark, few overtones) to a hard, bright strike. Applies on the next note |
| 2 | Decay | Ring time, about 0.4 s to 14 s at middle C |
| 3 | Chorus | Detune between the two strings, up to about 6 cents: still to honky tonk |
| 4 | Level | Output level |

Presets: Grand, Felt, Honky.

## Screen

A struck ring, black and white. Every note start drops the square hammer onto the ring and sets it vibrating. Tone sets how many lobes it vibrates in (two for felt, eight for a hard hammer) and how high it is struck. Decay sets how slowly the vibration settles, using the same ring time as the sound, and with every key up the damper settles it four times faster. Chorus turns a grey twin ring against the first and makes it beat. Level sets the ring size. Reduced motion keeps it still.

## Velocity

Kit 008: velocity now scales level. Root cause (host side, in the builder): the generated init preset set the stock preset field velocity.sensitivity to 0, which turns the stock velocity stage off, so every note played at full level. Piano now ships its own presets (presets/default.json plus grand, felt and honky) with sensitivity 22937 (70 percent), in the range the factory presets use. The engine itself never receives velocity (the SDK passes only pitch and knobs to start and render), so brightness or hammer hardness cannot follow velocity inside the engine yet. On the device you can route velocity to Tone in the preset's modulation page for a brighter hard hit.

The voice is mono. Chorus gives width as beating between the strings rather than stereo spread.

Historical Kit 008 CPU results. The host test estimates about 11,700 to 12,800 Blackfin instructions (host timing varies run to run) per voice block at the heaviest setting (aim 15,000). Kit 008 reordered the render (hammer pass first, then each partial pair with its phases and envelopes in registers) with bit-identical output. In the Blackfin simulator (tools/devsim/synth.sh) one voice went from 17,543 average / 20,061 worst cycles per block to 12,471 / 14,705, and the output hash (1841713762) is the same before and after, on host and simulator. Partials above Nyquist or faded out are skipped.

MIT, copyright 2026 Open-XY contributors.

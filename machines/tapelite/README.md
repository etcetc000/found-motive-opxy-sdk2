# Tape Loop

SDK 2 send effect on the stock FX page. It requests 352,800 bytes of scratch memory and the project clock. Kit 056 used effect 21. Check the assigned number in the build layout before loading an old project.

On the stock FX page, select `tapelite`. Kit 056 showed `fm loop`. Keep a backup of the original project. If the effect number differs, open a copy, select the new effect and verify every saved control and automation lane before saving.

Tape Loop always records the send into a full-rate ring of full 32-bit samples, 2 seconds long (352800 bytes, the buffer size Ping Pong runs on the device). A Size longer than about 1.7 seconds (for example 1 bar below about 140 BPM) is halved to fit. Kit 007 stored 16 bits per sample; at the quiet levels a device send carries, the loop came back as a few bit steps (silent or gritty) while the live path was clean. A pattern of 8 steps decides when it latches. Each step is one Size long. When a latched step starts, the last Size of audio is captured and repeats until an unlatched step lets the live send through again. This is the same idea as the rhythmic repeat on the OP-XY tape button 6, built as a send effect.

Steps follow the song position while the sequencer plays, so latches land on the grid. When stopped, an internal clock at the current tempo (120 BPM if none) keeps the pattern running.

When the pattern is off, the wet return is the live send. Dry defaults to 0, so at full send the effect acts like an insert.

## Knobs

| Knob | Id | Default | What it does |
| --- | --- | --- | --- |
| 1 | size | 1 beat | Step and loop length: 1:16, 1:8, 1 beat, 2 beats, 1 bar, 2 bars, 4 bars |
| 2 | pattern | alt | Latch pattern over 8 steps (see below) |
| 3 | decay | 100% | Level kept on each repeat. Full repeats forever, lower fades the loop out |
| 4 | level | 100% | Wet return |
| 5 | dry | 0% | Stock dry mixer |

## Patterns

Steps are written 1 to 8, x is latched, - is live.

| Pattern | Steps |
| --- | --- |
| off | - - - - - - - - |
| hold | x x x x x x x x |
| alt | - x - x - x - x |
| 3 on 1 | - x x x - x x x |
| 1 on 3 | - x - - - x - - |
| 2 on 2 | - - x x - - x x |
| push | - - - x - - - x |
| gallop | - x x - x x - x |

Hold latches as soon as it is selected and stays latched.

## Details

Live and loop crossfade over 128 samples, and each loop seam fades over 256 samples, so latching and looping do not click. A size longer than the ring halves until it fits. Recording freezes while a loop plays, so it is never overwritten. The effect counts what it has written and never plays older scratch. Outside a send slot the buffer is empty and the return is silence. The audio is mono.

Kit 006 rebuild: the kit 005 version needed a mode knob to record and play and did not latch rhythmically, so it rarely did anything useful on a send.

Kit 007 fix: occasional very distorted bursts. Root cause: the ring stored audio at half rate (an average of each sample pair, played back by linear interpolation), so any bright sound in a latched step came back aliased into grit, and the write head could run into the captured loop. Kit 007 records at full rate, freezes recording while latched, clamps a capture to audio actually written since the last freeze, and crossfades the loop seam (256 samples, from the audio just after the capture) plus a 128-sample swap when a new capture replaces an audible one. Host tests: a 9 kHz tone in a latched step now matches the input to 0.00009 (kit 006: 0.566), and a sweeping sine through hold and gallop patterns for 27,000 blocks shows no clicks.

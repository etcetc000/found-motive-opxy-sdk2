# OP-XY CPU measurements for v0.56.0-sdk2.1

The hardware profiler ran each workload once on the integrated SDK 2 build.
Each JSON file contains the original catalog CPU record for the [measured source](https://github.com/etcetc000/found-motive-opxy-sdk2/tree/v0.56.0-sdk2.1).
These measurements do not test playback from a standalone XYMod.

The values are percentages of one audio block. A mean and peak can come from different control settings.
The builder flags a peak above 4.5%. The SDK recommends at most 3.5% for each measure.

| Machine ID | Highest mean | Peak | CPU-high |
| --- | ---: | ---: | --- |
| [cloudpad](cloudpad.json) | 7.437% | 9.302% | Yes |
| [electric](electric.json) | 9.995% | 15.323% | Yes |
| [fmchoir](fmchoir.json) | 15.227% | 16.567% | Yes |
| [fmconductor](fmconductor.json) | 0.784% | 4.277% | No |
| [fmshaker](fmshaker.json) | 2.687% | 3.441% | No |
| [groovekit](groovekit.json) | 6.941% | 9.355% | Yes |
| [guitar](guitar.json) | 10.884% | 17.618% | Yes |
| [loopview](loopview.json) | 0.914% | 8.344% | Yes |
| [phase](phase.json) | 2.571% | 2.718% | No |
| [piano](piano.json) | 7.720% | 8.435% | Yes |
| [tapechar](tapechar.json) | 0.816% | 1.370% | No |
| [tapelite](tapelite.json) | 1.410% | 2.063% | No |
| [upright](upright.json) | 2.361% | 3.818% | No |
| [vocaltune](vocaltune.json) | 4.645% | 5.321% | Yes |

Scale Chord is a note player. It has no audio workload.
Conductor timing excludes the generator and destination instruments.
Loopview timing excludes the recorder. Its track stage adds 0.032% mean and 0.095% peak to the voice figures.
FM Tape exceeded 3.5% peak in a separate stress test. See the [machine guide](../../README.md#high-cpu).

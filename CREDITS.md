# Credits

Found Motive builds on the work of many people. Thank you to all of them.

## Open-XY

open-xy, the SDK, the build tools, the browser builder and the core machines, by
etcetc000 (P.E. Viau) and the Open-XY contributors, MIT. https://github.com/etcetc000/open-xy
License text: LICENSES/Open-XY-MIT.txt. Everything in this repository is written
against the open-xy machine API. Nothing here would exist without it.

## Live input and the Looper

The Looper extension (extensions/looper) is built on open-xy's live input feature,
written by kristapskristaps (open-xy pull request 424, MIT). The Looper's button, bar
grid and side frame additions are in sdk-patches/0001-looper-live-input. The Looper
reads the same Aux 5 input path that kristapskristaps' Auto Tune uses.

The Looper's loop memory handoff and its background card saves follow the pattern of
Sample Studio by Max Mockett (mmockett), MIT. License text: LICENSES/Sample-Studio-MIT.txt.

## Conductor

machines/conductor is Found Motive's generative lofi engine. It is a fork of Conductor
by Max Mockett (mmockett), MIT, https://github.com/mmockett/OP-XY-Conductor. His
license file is kept unchanged at machines/conductor/LICENSE. The history of what
Found Motive changed is in machines/conductor/NOTICE.md and the KIT-0NN-NOTICE.md files.
Conductor also follows open-xy's track control and aux track work by Max Mockett
(open-xy issue 345, pull requests 198 and 234).

Drum groove statistics in machines/conductor/gmd_tables.h are derived from the Groove
MIDI Dataset, Google LLC, licensed CC BY 4.0, https://magenta.tensorflow.org/datasets/groove
(Gillick, Roberts, Engel, Eck and Bamman, "Learning to Groove with Inverse Sequence
Transformations", ICML 2019). The tables hold only derived per step numbers such as hit
odds, velocities and timing. No MIDI from the dataset is included. The data was changed
by summarizing it into statistics. Ideas only from Magenta GrooVAE and Lofi Player.

## Samples

Groove Kit (machines/groovekit): Virtuosity Drums by Versilian Studios LLC and Karoryfer
Lecolds, CC0 1.0. Resampled and re-encoded for the OP-XY by Found Motive.
See machines/groovekit/SAMPLES-LICENSE.txt.

Guitar (machines/guitar): Martin HD28 Vintage acoustic guitar samples by Jeff Learman,
from the Discord SFZ GM Bank, CC0 1.0. See machines/guitar/SAMPLES-LICENSE.txt.

These two are the only bundled sample data. They are stored as C++ tables in headers.
No audio files are in this repository.

## Method references

Vocal Tune's pitch tracking uses the YIN method (de Cheveigne and Kawahara, 2002),
written from scratch. Choir's formant numbers are published averages for sung vowels.

## Not in this repository

The Kit 056 web builder adapted a MIDI helper from Ferret by Bag of Waffles (MIT). The
builder is not part of this repository, so Ferret's code is not here. It is credited
here anyway because it is part of the released kit. The community machines that the kit
also offers (by mmockett, kristapskristaps, frankoooooooo, carlosedp, colorsinspace1 and
many others) are not copied here. They live in their authors' own repositories and in
the open-xy catalog.

Teenage Engineering made the OP-XY. Found Motive is an independent fan project, is not
affiliated with or endorsed by Teenage Engineering, and ships no Teenage Engineering
firmware.

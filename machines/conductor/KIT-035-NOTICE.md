# Conductor in open-xy kits 031 to 035

Conductor is by Max Mockett (mmockett), MIT licensed. See LICENSE in this folder,
which is kept as published. Source: Conductor commit 52cfa23.

It needs the track control and aux track SDK work from Max Mockett's
sdk/control-notes branch (open-xy issue #345, PRs #198 and #234), ported into
this kit on top of the Open-XY SDK by etcetc000 (P.E. Viau) and contributors.

Kit 031 changes one thing in the machine: definition.json drops "hidePages",
which the SDK removed upstream (commit 5f22944, aux machines own their pages)
and now refuses. The kit layout gives it engine 50, page 98. Tempo comes from the project (bpm_x10), and note
positions follow the device's song position, so no manual BPM control is needed.

Kit 032 rewrites the generator, words, display and controls of Conductor for
lofi only (generator.h, specs.h, words.h, display.cpp, control.cpp,
definition.json, tests). These changes are by the kit maintainers, under the
same MIT license; Max Mockett's copyright and LICENSE are kept. The chord
progressions, grooves and patterns are generic, written for this kit, not
taken from any song or dataset. Ideas only from Magenta GrooVAE and Lofi Player.

Kit 033 replaces the lofi libraries with rule based generators (chord grammar,
motif development, probabilistic grooves, bass and song form) in generator.h, by
the kit maintainers under the same MIT license. Nothing is taken from any song
or dataset.

Kit 034 draws the drum grooves from statistics of the Groove MIDI Dataset
(Google LLC, CC BY 4.0, https://magenta.tensorflow.org/datasets/groove;
Gillick et al., ICML 2019). gmd_tables.h holds only derived per step
numbers (hit odds, velocities, timing, common kick bars, fill shapes); no MIDI
from the dataset is included. The dataset is unchanged and not redistributed.

The classic style grids in generator.h (kClassics) are short step patterns
written for this kit by feel; they are not samples, transcriptions or
official reproductions of any recording.

Kit 035 retunes the default feel (Swing and Lazy defaults, MPC style swing
mapping, per part timing in ms) in generator.h, control.cpp and
definition.json, by the kit maintainers under the same MIT license. The
numbers follow published producer and research figures cited in the kit
notes; no code or data is taken from them.

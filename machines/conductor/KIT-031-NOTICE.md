# Conductor in open-xy kit 031

Conductor is by Max Mockett (mmockett), MIT licensed. See LICENSE in this folder,
which is kept as published. Source: Conductor commit 52cfa23.

It needs the track control and aux track SDK work from Max Mockett's
sdk/control-notes branch (open-xy issue #345, PRs #198 and #234), ported into
this kit on top of the Open-XY SDK by etcetc000 (P.E. Viau) and contributors.

Kit 031 changes one thing in the machine: definition.json drops "hidePages",
which the SDK removed upstream (commit 5f22944, aux machines own their pages)
and now refuses. The kit layout gives it engine 50, page 98. Tempo comes from the project (bpm_x10), and note
positions follow the device's song position, so no manual BPM control is needed.

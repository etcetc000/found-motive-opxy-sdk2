# Found Motive Looper for SDK 2

Four stereo loops share the Aux 5 input and follow the project tempo.
Use the matching Looper Screen machine for the four-ring display.
This port needs the SDK 2 extension services. Do not apply the Kit 056 SDK patch.

The SDK panel routes encoder turns only on the Looper Screen engine page.
On the unshifted Aux 5 input page, press encoder 4 to operate the selected loop.

The SDK project callback stages the set until the project buffer becomes active.
The host tests exercise this path. Project switching and recovery still need
device tests. Do not use this draft to migrate projects.

## Loop memory

The four slots share a 32 MiB recording budget in the sample pool. At 120 BPM,
four 8-bar loops can fit with undo. Four 16-bar loops can fit with less undo.
Long takes at slower tempos can shorten when memory is tight. Reloading a set
reserves space for the remaining recordings before it allocates undo.

**loaded 3, no memory 4** means slot 4 stayed on the card. The numbers after
**no memory** identify the affected slots. Loopview shows **saved** and
**no RAM** for each of these slots. **no undo** means that the loop has
no available undo or redo history. A later
**saved 3, kept 1** retains that reference in the set. Avoid recording over
the unloaded slot. Free sample memory and reload the project from another
project to try again. If you record a replacement in that slot and save, the
set uses the new take. The old WAV stays on the card.

A save also needs temporary space for a stereo copy of one loop. If the
recorder reports insufficient memory, keep the project open. Free sample
memory, retry the save and check the result before switching projects.

An overdub normally starts on the press. When only playback memory fits,
the recorder waits for release and the end of the 400 ms double-press
window before it writes audio. This keeps a mute or undo gesture from
changing the recording. In this case the input before confirmation is lost.

## Project recovery

Back up the projects folder and the complete `samples/user/looper` folder
together before migration. Keep the original paths. A named project derives
its loop set key from its relative path. An unchanged workspace can reopen
its set when the length and checksum in `workspace.fml` match.

If **loops: check workspace** appears, the recorder leaves the unverified
set on the card. Open the original named project from the backup to load
its loops. If the old project had no name, keep its set and the corresponding
WAV files for manual recovery. A legacy reference without a checksum cannot
prove ownership. Recording in a replacement workspace must not change the old set.

Use a new project name for Save As. If a set or backup already exists at that
destination, the recorder keeps the source and destination sets and displays
**loops: use a new name**. The stock project file saves separately. Retry Save As
with an unused name before you switch projects.

A save writes a temporary file first. A failed close or rename stops publication.
If power fails during a set replacement, the next load can restore the previous
manifest from its `.bak` file. Keep that file with the recordings.

## Implementation

- `engine.hpp`: slots, bar grid, takes, overdub, undo, memory handoff, save.
- `limiter.hpp`: soft ceilings (from kit 019).
- `extension.cpp`: controls, the Metronome chords, the save popups and the SDK callbacks.
- `tests/looper.cpp`: host tests (simulated transport, button, worker, pool and card).

Loop memory comes from stock's sample pool through a background job, and saves
are written to the card by background jobs into a temporary file that is renamed
when complete, the way Max Mockett's Sample Studio (MIT) does it. The audio
block only copies the loop into a snapshot (2048 frames a block); it never
touches the card.

Saves (004e): Metronome + minus saves every filled loop for the open project. WAVs:
`/fat32/samples/user/looper/<project>-N-Xbars-Ybpm-NNN.wav`, 16-bit stereo 44.1 kHz,
exactly the loop's length; existing files are never replaced and an unchanged loop
keeps its file. The set (`sets/<key>.set`: slot, frames, bars, tempo, playing or
muted, file name per loop) is written to a temporary file and renamed. When the
project loads again the set is read and installed by the same worker jobs.

Host test: `c++ -std=c++17 -O2 -I <open-xy>/sdk/include tests/looper.cpp && ./a.out`

## History

- 003b: save a loop as a WAV.
- 003c (debug) and 003d (debug): popups and beeps to find why no loop was heard on
  the device. The cause: the audio side never sees stock's playing flag. Fixes in
  003c: a lost Record-chord release no longer holds the button (3 s timeout), a
  fallback bar clock if the tick word is frozen, and input restarts close together
  keep the press count.
- 003d: the GUI sends play, stop, tempo and the bar position to the audio side as
  short side frames in the live word (SDK patch: `live_input::side()`,
  `Parameters::side`), and the audio side counts bars from them. Tested on a real
  OP-XY: record, play, overdub, clear and new loops work.
- 003e: the same code with `kDebug = false` in `extension.cpp`: no debug popups, no
  beeps, no debug file. Set it to true for the 003d readout (popups starting "g:" and
  "a:" and `/fat32/samples/user/looper-debug/.dbg`).
- 004a (test): 003e plus `publish_mirror()` in `extension.cpp`: after each audio block the
  looper copies its selected loop, transport, tempo and each loop's state, bars and
  position into a 14-word mirror (`opxy/looper_mirror.hpp`, defined in the SDK's
  `registration.cpp`). It only reads the engine; the looper behaves exactly as 003e.
  The Looper screen machine (`loopview`) shows it.
- 004c (test): the audio side is 004a's, instruction for instruction. On the GUI side a
  save no longer sticks when the main board's worker drops a job: the prepare job is posted
  again every 2 s (a popup "save: card busy, try again" after 12 s), a lost poll is posted
  again after 2 s, and a second Metronome + minus after 10 s of waiting says
  "still saving: is Aux 5 on?" (the audio side saves only while Aux 5 runs).
  tests/hardening.inc adds end-to-end checks of the device paths (sequencer already
  playing, tempo change mid-loop, quick stop and start, input restart mid-loop, lost jobs).
- 004d (test): a second route for the Looper screen. After each block, `publish_card()`
  posts a 64-byte state record (magic, sequence, head word, four slot words, block count,
  check word) to `/fat32/samples/user/looper/.state`, written in place by the audio
  board's worker on a change (at most every 70 blocks) and every 2,100 blocks (about 3 s);
  a lost write is posted again after 7,000 blocks. The GUI tick makes the file once,
  reads it every 500 ms (a lost read posted again after 2 s) and rebuilds
  `looper_mirror::gui()` (SDK patch) with playheads from the GUI's own bar count. The
  looper engine and its sound are unchanged. tests/card.inc checks the route end to end.
- 004e (test): loops saved and restored with the project. The SDK patch extends the
  open-xy project companion hooks (`sdk_project_save`, `sdk_project_load`) to note the
  project's key (`opxy/looper_project.hpp`: name plus a hash of its path; the stock
  workspace gets it from a `workspace.fml` note), and `live_input::project_generation()`
  shows a new project. The GUI writes `.request` (save or load, sequence, key) and flips
  the command bit; the audio side's `prepare()` posts set jobs (read, save, manifest,
  clear, load in 32 KB chunks, install, answer in `.loaded`). Engine::process and
  process_input are identical to 004d. tests/sets.inc checks save, reload, power cycles,
  switches, new projects, Save As, damaged files, a full card and lost jobs.
- 004f (test): opening another project (or a new one) first saves the loops changed since
  the last save to the project being left. The GUI names it in the load request (`away`:
  the set the looper last loaded or saved, which follows a Save As; a fresh "new-" key for
  a project never saved), so stock's hook naming the new project first does not matter.
  The audio side writes progress ("saving loops", "loading loops", stage 1 of `.loaded`,
  held about 1.2 s so the GUI sees it), saves through the same jobs, then loads; the
  answer carries the autosave's outcome before the load's. After a set is renamed into
  place, the WAV the old set named for a slot that now has another WAV is removed, unless
  `sets/.keep` (Save As copies) lists it. Naming an unnamed project moves its set.
  The SDK 2 port appends an end record to legacy protection lists before cleanup.
  It retains WAVs if the list cannot be read or validated. At 512 distinct names,
  a copy that needs another name stops. If Save As fails, keep the original project
  and WAVs. Check the card, then repeat Save As before switching projects.
  Engine::process and process_input are identical to 004e. tests/autosave.inc.
- 004g (test): on the Looper screen (an instrument track's engine page), E1-E4 are
  loops 1-4's own buttons. Press En: what the Aux 5 E4 press does, aimed at loop n
  (record, cancel, overdub, play; twice quickly mutes), and loop n selected. Shift +
  press En: mute or unmute loop n. Hold En 2 s: clear loop n if muted (it does not
  play first), else undo/redo. A popup names each action. The GUI tick polls the
  encoders' click switches (SDK `engine_page_keys()`) while the Looper screen draws
  (its frame count, `looper_mirror::screen()`), and sends each action as a side
  frame (tempo kind, value from 4096); the audio side's `Engine::slot_command` runs it.
  The 004d grey readouts are hidden ("no link" stays). Engine::process and
  process_input are identical to 004f. tests/controls.inc.
- 004i (test): E2's popup is plainer: an empty loop says its length ("loop 1: 2 bars"); a loop
  with audio or a take under way says "loop 1 next take 4 bars" (it is never resampled).
  Engine and press code are identical to 004h (checked by a differential run against 004g's
  engine: the same states and audio over 400,000 blocks of random presses, holds, Play and
  Stop). tests/turns.inc adds the cases a real project meets: four saved loops loaded with the
  sequencer stopped (a press mutes, Shift + press mutes, hold clears, then a press records),
  a stale 004g-size .loaded file, and a fresh project after turns (press, Shift + press, the
  Metronome + Record button).
- 004h (test): turns on the Looper screen (unshifted). E1: select loop 1-4 (stops at
  1 and 4). E2: the selected loop's length row, now 1/2 bar, 1, 2, 4, 8, 16 (the Aux 5
  bars row too): it sets the next take; a recorded loop keeps its length (the popup
  says both, "loop 2: 2 bars, next 4"). E3: right reverse, left forward. E4: the
  selected loop's level (the Aux 5 level row, smoothed as before). The SDK supplies banked choices through `step_row` and `set_banked`. A turn while any encoder is held down is ignored and that encoder's
  2 s hold no longer fires, so turns never press.
  1/2 bar: a take of half a bar from any downbeat; on the grid it goes round twice a
  bar; its WAV is named `...-1_2bar-...` and its set entry says 1 bar (older versions
  can read it). Memory halving is unchanged (it stops at 1 bar).
  Reverse (`Slot::direction`): when the loop is quiet (no overdub, seam, layer or undo
  in motion; an overdub ends first, kept), it fades out for 5 ms, then its frames swap
  ends 1024 pairs a block in the background (the undo copy with them, and its range
  remapped), reads mapping through meanwhile, and it fades back in: a 10 ms dip, no
  click, the bar grid kept. Overdub on a reversed loop records into what you hear;
  forward again plays all of it the other way (tape flip). Undo and redo still work
  after turning round. E3 on an empty loop is kept for its take; a cleared loop keeps
  it too. A save copies the loop forward, so the WAV is always the audio as recorded.
  Saved: each loop's length row, level and direction in its set entry's spare name
  bytes (mark 0xA5 at byte 44; flags 45; level 46), so the set stays version 1 and
  004e-004g sets load as before (forward, the level as it is). A change to these alone
  counts as unsaved (the autosave on a project switch rewrites the set, keeping the
  WAV). `.loaded` carries each loop's length and level choices back to the GUI's rows
  (`set_banked`); the audio side holds off applying the rows for up to 5 s after a load
  until they arrive. tests/turns.inc.

# 0001 Looper and live input

**Needs upstream open-xy changes.** The Looper cannot be a plain machine because it
needs things the SDK does not offer today.

## In plain words

open-xy already has "live input" (by kristapskristaps, pull request 424), which lets an
extension hear the OP-XY's Aux 5 audio input. The Looper records loops from that input.
To do that on a real OP-XY it needs a few more things from the SDK. This patch adds them:

- **A button and a bank of choices.** The Looper is run with encoders 1 to 4 (press and
  turn). The patch lets an extension declare a button that comes from an encoder press,
  and a bank of rows the encoders pick from.
- **Side frames.** The OP-XY's screen chip and audio chip share no memory. The patch lets
  the screen side send short messages (play, stop, tempo, bar position) to the audio
  side inside the live input word, so the Looper can count bars.
- **A GUI tick and card calls.** A hook that runs on each screen update, plus calls to
  write and rename files on the card from background jobs, so loops can be saved as WAV
  files without ever touching the card from the audio block. These follow the way Sample
  Studio by Max Mockett (MIT) does it.
- **Project keys.** Hooks around stock's project save and load that note which project is
  open, so each project keeps its own set of loops (`looper_project.hpp`). A new project
  starts fresh, and Save As or a quick load carries the loops over.
- **A looper state mirror** (`looper_mirror.hpp`). A 14 word record the Looper publishes
  after each audio block, so the separate screen machine `loopview` can draw four
  animated rings. It also lets the extension take unshifted encoder turns on the engine
  page.
- A fix so a bank row with six choices still marks a side frame correctly.

## Files

SDK: `opxy/live_input.hpp`, `opxy/looper_mirror.hpp`, `opxy/looper_project.hpp`,
`live_input_menu.cpp`, `live_input_stock.cpp`, `live_input_transport.hpp`,
`project_companion.cpp`, `registration.cpp`, `synth_controls.cpp` and `.hpp`.
Tooling and tests: `tooling/extensions.py`, `tests/fixtures/live_input*.cpp`,
`tests/test_extension_runtime.py`, `tests/test_extensions.py`.

## Risk notes

These hook into stock OP-XY OS 1.2.1 routines by address, the same way the rest of
open-xy does. They were tested on hardware as part of Kit 056 (Looper 004i). Only the
Aux 5 input path is touched.

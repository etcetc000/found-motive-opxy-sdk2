# 0002 SDK support for the Found Motive machines

**Needs upstream open-xy changes, or the machines need to be adapted to what upstream
now offers.** Some of this may already exist upstream in another form. open-xy has moved
from SDK 1.38 to 1.42 since Kit 056, and a reviewer should check each item.

## In plain words

Each item below is small. The machine named at the end of the line is the one that
depends on it.

- **Device names** (`deviceName` in `definition.json`). A machine can show a short name
  on the OP-XY ("fm piano") that differs from its ID (`piano`). Files and symbols still
  use the ID. Used by all the FM machines (every machine here except Conductor and Looper screen). Tooling: `tooling/definitions.py`,
  `tooling/machines.py`, `tooling/adapters.py`.
- **Build flag** (`opxy/build.hpp`, `opxy::preview_build`). Lets a machine keep smaller
  data tables in the browser preview than on the device, with identical sound. Used by
  Groove Kit and Guitar.
- **Sine pass** (`opxy/sine_pass.hpp`). A hand tuned Blackfin loop that adds two sine
  partials in one pass. Output is bit for bit the same as the plain loop everywhere else.
  Used by Piano.
- **Synth tempo** (a synth can ask for `transport` and hear the project tempo; the
  preview hears 120 BPM). Used by Shakr, Groove Kit, Guitar, Bass, Electric and the Looper screen.
  Files: `voice.cpp.in`, `voice_preview.cpp.in`, `tooling/native.py`, `tooling/cpu.py`.
- **Drum page extras for sample engines** (`sample_engine.hpp`, `drum_controls_stock.cpp`,
  `drum_display_stock.cpp`, `drum_page.s`, `sample_callbacks.cpp`, `sample_cache.cpp`).
  A machine can show a caption in the middle of the drum page without Shift, gets plain
  encoder presses (debounced), sees the frame count of the pad being edited and the
  memory budget left, and can do one small piece of work per screen frame. Used by Vocal
  Tune (its freeze caption).
- **Preset hiding and the FoundXY sound pack** (`presets.cpp`, `tooling/browser_kit.py`).
  Extends open-xy's own "hide factory presets whose engine is not installed" hook so a
  kit's own sound pack does not show duplicate presets. The base hook is by etcetc000
  (commit 42f62f9, MIT). Presets are typed by the device name.
- **Players get the type and page they ask for** (`startup.cpp.in`, `player_page.cpp.in`,
  `tests/fixtures/numbers.json`). Used by Chord (scalechord).
- **Kit builder options** in `tooling/browser_kit.py`: a personal kit can offer only the
  all machines selection and start some machines unchecked. This is for Kieran's own
  kit and is probably not something to propose upstream.

## Tests

`tests/fixtures/presets.cpp`, `tests/fixtures/numbers.json`, `tests/test_definitions.py`
and `tests/test_players.py` carry the matching test changes.

## Not included

Builder front end changes, kit packaging scripts, per kit test folders and the OS 1.2.0
hook list. Those are specific to Kieran's personal kit.

# 0003 play_held note start

**Needs an upstream open-xy change.** This is the one track control change Kit 056 needs.

## In plain words

open-xy's track control lets a machine such as Conductor play notes on other tracks.
Stock OP-XY starts those notes with a short preview gate, which is fine for drums but
makes a synth engine such as a piano or pad cut the note short and sound plucky.

This patch adds `opxy::control::play_held(...)`. It starts the note the way a key held
on the keyboard starts one: no stock gate, so the sound engine sustains it for the whole
note length. The SDK still ends the note at its own length, exactly as with `play`.

`play` is unchanged. Nothing changes for any machine that does not call `play_held`.
In Kit 056 only Conductor's melodic lanes (keys, chords, pads) use it. Drums use `play`.

## Files

`sdk/include/opxy/track_control.hpp` and `sdk/platform/opxy-1.2.1/track_control.cpp`.
It uses the same stock calls `play` already uses, with a different gate value, key flag
and source id (0x2a, an id no stock path uses).

## Known risks

- A held note could stay on if the release is missed. The SDK releases it at the note's
  length. It has only been hardware tested in normal use.
- The hardware has a 32 voice cap, so many held chord tones can steal voices.
- A repeated chord tone is struck again instead of tied to the previous one.

Hardware tested on Dec 7, 2026 as part of Kit 056.

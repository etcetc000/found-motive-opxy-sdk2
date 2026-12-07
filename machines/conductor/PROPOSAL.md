# Proposal: genre modes, an endless DJ set, layering and track roles for Conductor

Draft for discussion with Max Mockett (author). Based on commit 52cfa23.

## 1. Where Conductor is today

- An Open-XY SDK machine (C++, MIT licence) that runs on aux track 12 of the OP-XY and plays notes on instrument tracks 1-8 through the SDK's track-control API (`opxy::control::play`). It is not MIDI-channel based and does not record steps.
- `generator.h` is a pure function: `generate(song, globals, bar) -> Bar` (at most 192 events). All randomness comes from an integer hash of seed, lane, salt and phrase. Evolution is stateless: `epoch()` looks back up to 48 phrases to find the last phrase in which a slot was redrawn.
- Harmony: `World::build()` makes a 4-chord loop per phrase (4 bars) from Markov tables (pop, minor), fixed shapes (modal, drone, jazz) or a random walk (wander).
- Roles: off, drum, bass, chord, pad, arp, lead, each with 8 detail controls (`specs.h`).
- Constraints: integer-only, 32-bit math, no allocation in the audio path, everything runs in the GUI tick (`control.cpp`), save blob is `Song` with a version tag `CND1`.

This design keeps those rules. Every new feature below is still a pure function of (song, controls, bar), so the "replays the same until something changes" promise holds.

## 2. Genre modes

A new M1 control or preset family `mode`: pop, lofi, hip hop, ambient (top priority), plus optional "free" (today's behaviour). A mode is a `Style` table, not new code paths:

```cpp
struct Style {
    const Weighted (*grammar)[4];   // chord Markov table
    u8 sevenths, ninths;            // extension odds, percent
    u8 bpm_lo, bpm_hi;              // suggested tempo (shown, not forced)
    u8 swing;                       // default swing
    u8 density, evolve;             // defaults
    u8 harmony_rate;                // index into kHarmonySteps
    u8 drum_pattern;                // kit grammar id
    u8 section_lengths[6];          // bars per section kind
    u8 layer_plan;                  // which roles enter in which section
};
```

| Mode | Harmony | Tempo / swing | Density | Voicings and parts |
| --- | --- | --- | --- | --- |
| ambient | drone, modal (I to bIII, IV), slow wander; 1 chord per 2 to 4 bars | 60 to 80, no swing | very low | wide sus2 / add9 pads, long gates, sparse lead bells, no or soft drums, slow drift (see 4) |
| lofi | ii7 V7 Imaj7, IVmaj7 iii7 vi7, minor 9 loops; 1 chord per bar | 70 to 90, swing 55 to 62 percent | low to mid | 7th and 9th rootless voicings, strum, lazy kick and snare with late ghost notes, Rhodes-style chord comp |
| hip hop | minor and phrygian 2 or 4 chord loops, often 1 chord held | 85 to 98, swing 54 to 60 | mid | boom bap kicks (step 0, 10), hard snare on 4 and 12, sampled-loop feel: repeat 1 or 2 bar motifs exactly |
| pop | I V vi IV family (today's kPopTable) | 100 to 124, straight | mid to high | triads, octave bass, 4 on the floor or backbeat, strong hook lead |

Tempo: Conductor reads `transport.bpm_x10` but does not set it. Modes would suggest a tempo on screen; setting the project tempo needs an SDK interface (see 7).

## 3. The endless DJ set engine

### Song fingerprint

A fingerprint is a small struct derived from one 32-bit `song_id` hash. Nothing extra needs saving:

- key, scale, tempo suggestion
- verse progression and hook progression (two 4-chord loops)
- hook motif seed (lead) and bass motif seed
- groove seed and drum variant
- section plan, for example `intro 8, verse 16, hook 8, verse 16, hook 8, bridge 8, hook 16, outro 8`

Recurring hooks: the lead and bass already use `motif` and `repeat`. In song mode their hash input becomes `(song_id, section_kind)` instead of the bar, so every hook section replays the same melody and every verse replays the same chords, with only light variation (for example the last hook adds an octave double).

### Timeline without state

`set_position(bar) -> {song_index, section, bar_in_section}` is computed by walking the plans of song 0, 1, 2... Each `song_id = hash(seed, song_index)`. To avoid a long walk, every song has a fixed total length per mode (for example 96 bars for lofi) or is cached. Then `generate()` builds its World from the current song's fingerprint.

### Transitions

The last 4 to 8 bars of a song are a transition section:

- Lofi and hip hop: thin to drums plus one part, a filtered-sounding gap (drop bass), then the next song's intro.
- Ambient: crossfade. The outgoing pad holds while the incoming song's drone starts on a shared or neighbouring key (pick the next key on the circle of fifths or the relative key so the blend sounds right).
- Pop: drum fill on the last bar, then the downbeat of the new intro.

Key choice for the next song should be "near" the last one (same, fifth, relative) so the set flows.

## 4. Slow drift (ambient, lofi)

- Ambient: chord changes every 2 to 4 bars; pad voicings move one voice at a time (voice-leading already exists via `move`); the lead plays few notes from a pentatonic set; the active layer set changes every 8 to 16 bars; the key shifts only at song boundaries.
- Lofi: same loop for a whole section, with tiny per-phrase changes (one chord gains a 9th, a hat pattern drops a note). This maps onto the existing `evolve` and `epoch()` with a lower per-mode probability and a longer epoch unit (song section instead of phrase).
- Velocity drift: a slow sine (existing `sine_q10`) over 32 bars on pad and chord velocities gives "breathing" without CC support.

## 5. Arrangement layering

A per-mode `layer_plan` table says which roles play in which section kind:

| Section | Drums | Bass | Chords/keys | Pad | Lead/hook | Arp |
| --- | --- | --- | --- | --- | --- | --- |
| intro | maybe | no | yes | yes | no | maybe |
| verse | yes | yes | yes | maybe | no | maybe |
| hook | yes | yes | yes | yes | yes | yes |
| bridge | half | yes | different chord | yes | no | maybe |
| outro | thinning | no | yes | yes | no | no |

Ambient uses a different table where at most 3 or 4 lanes play at once and lanes enter and leave on long cycles. "maybe" is decided per song by the fingerprint hash, so each song has its own arrangement. Implementation: one bitmask check at the top of the per-lane loop in `generate()`. The user's mute on M4 still wins.

## 6. Per-track roles and instrument detection

### Roles chosen by the user (fits now)

Today a lane has a role (drum, bass, chord, pad, arp, lead). Proposal: add instrument "flavours" as a second field that only changes generation style, not routing:

- chord role: piano, keys (Rhodes), guitar (strummed, wider strum, 6-string voicing ranges), organ
- pad role: pad, strings (legato, closer voicing, octave doubling)
- lead role: lead, bells, vocal-chop style (short repeated notes)
- new: pluck, fx/texture (rare one-shots for ambient)

This lives in `specs.h` (names) and small branches in `chords()`, `pads()`, `leads()`. The layering table uses roles, so "guitar" and "piano" can both be in a lofi song with different entry points.

### Auto-detecting the instrument on each track (not possible today)

- The README states it: "the OP-XY doesn't tell a machine which tracks hold drums." The SDK's track-control interface only lets Conductor play notes on a track; there is no read of the target track's engine, preset name or sample.
- Over MIDI the OP-XY does not expose preset or engine names to an external device either (no SysEx dump of project contents that we know of). An external app could not do it reliably.
- Options, in order of realism:
  1. User picks roles (current approach), plus a one-press "template" per mode, for example lofi: 1 drums, 2 bass, 3 keys, 4 guitar, 5 pad, 6 lead, 7 strings, 8 off.
  2. Propose an SDK addition (separate PR against open-xy `staging`, as AGENTS.md requires): a read-only query `opxy::control::track_info(track)` returning engine id (drum, sampler, synth type) and preset name. Conductor could then guess drum vs melodic from the engine and keywords in the preset name ("bass", "pad", "str", "pno", "gtr").
  3. Name heuristics only become possible once 2 exists.

## 7. What fits and what is a big change

Fits the current code (small to medium):

- Mode as a style table: new grammars next to `kPopTable`, per-mode defaults. Can start as presets in `definition.json`.
- Flavour field per lane and voicing tweaks.
- Layering bitmask in `generate()`.
- Slower drift via mode-scaled `evolve` and longer epochs.

Big changes:

- Song timeline and fingerprints: changes how `World` is seeded and how `phrase_of`/`epoch` work. Needs a new save version (`CND2`) with a migration from `CND1`, and new tests for determinism across song boundaries.
- Transitions between songs with different keys and tempos.
- Setting the tempo from the machine and reading track instruments: both need SDK interfaces that do not exist; Conductor already depends on unmerged SDK branches (open-xy issue #345).
- M1 has 8 slots, all used. A `mode` control means replacing one (for example `prog` becomes `mode`, with progression moved into the mode) or adding a page. Must follow the SDK UX rules (no filler parameters, fixed rows).
- CPU and event budget: generation runs once per bar in the GUI tick, so the cost is fine, but more layers and doubled voicings must stay under 192 events per bar. Host CPU estimates are not hardware numbers; hardware profiling stays pending until someone runs it on a device.

## 8. Phased plan

1. **PR 1 (small): ambient and lofi grammars as progression styles.** Add `ambient` and `lofi` to `Progression` with their Markov tables and extension rules, plus two presets ("Ambient", "Lofi") in `definition.json` that set tempo-neutral defaults (density, swing, hrate, evolve) and lane roles. Tests in `tests/conductor.cpp`: chords stay in scale, ambient changes at most once per 2 bars, determinism. No save-format change.
2. **PR 2: modes as style tables.** Replace or extend `prog` with `mode` (pop, lofi, hip hop, ambient, free) and move per-genre drum grammar, swing and voicing defaults into `Style`.
3. **PR 3: arrangement layering.** Section kinds inside today's single song, with the layer table. Still one fingerprint.
4. **PR 4: endless DJ set.** Song fingerprints, section plans, recurring hooks, transitions, `CND2` save format.
5. **PR 5: instrument flavours** (guitar, piano, strings, bells) and per-mode track templates.
6. **SDK proposal (separate repo):** track info query and tempo set, discussed in open-xy before Conductor depends on them.
7. **Hardware validation** with profiling builds, run by someone with a device and an SDK dev build.

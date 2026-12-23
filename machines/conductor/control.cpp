#include <opxy/track_control/TrackControl.hpp>
#include "generator.h"
#include "words.h"

namespace fmconductor {
// Conductor plays an endless lofi stream on instrument tracks 1..8 from aux
// track 12 (CV). M1 is its eight saved controls; M2..M4 are its own pages,
// whose encoders it takes. Shift + encoders 1..4: reroll, freeze, next song,
// next section. Each play start draws a new take: a whole new run of songs.
// Lanes keep their roles and tracks across songs; only the music changes.
const u32 kSaved = 0x434e4434;  // the saved data's version: "CND4" (kit 046: the drum key map)
const u32 kSaved045 = 0x434e4433;  // "CND3": kits 039..045, the song without the key map
const u32 kSavedBefore = 0x434e4432;  // "CND2": kits 032..038, migrated on load
const u32 kSongBefore = sizeof(Song) - sizeof(Song::keys);  // bytes of a CND2/CND3 song
// Kit 046 drum hits: one pad struck twice within kDedupeUs (on any drums or
// perc lane) plays once; a hit's note-off comes kGapUs before the next
// strike of its pad on its track, never sooner than kMinGateUs after its own
// note-on and never later than its length.
const u32 kDedupeUs = 20000, kGapUs = 8000, kMinGateUs = 30000, kRecent = 16;
struct Recent { u32 tick; u8 key, used; };
const u32 kFlashUs = 120000;    // how long a lane shows that it played

struct ControlState {
    u32 saved;  // kSaved once `song` holds a song
    Song song;
    u8 page, lane, playing, dirty;
    u32 next_tick;  // the first song tick not yet played
    i32 bar;        // the bar since play started in `current`
    i32 origin;     // the transport bar that is the take's bar 0
    u32 take, plays, clock_us;
    u32 generated;  // 1 once `current` holds it
    Globals globals;
    u32 flash_us[kLanes];
    Bar current;
    Recent recent[kRecent];  // kit 046: the latest drum strikes, for the dedupe
    u32 recent_next;
};

inline void control_reset(ControlState& state) {
    if (state.saved != kSaved) {
        default_song(state.song);
        state.saved = kSaved;
    }
    state.page = kConduct;
    state.lane = 0;
    state.playing = 0;
    state.dirty = 1;
    state.next_tick = 0;
    state.bar = 0;
    state.origin = 0;
    state.take = take_of(state.song.seed, 0, 0);
    state.plays = 0;
    state.clock_us = 0;
    state.generated = 0;
    for (u32 l = 0; l < kLanes; ++l) state.flash_us[l] = 0;
    for (u32 r = 0; r < kRecent; ++r) state.recent[r].used = 0;
    state.recent_next = 0;
}

inline u32 control_save(const ControlState& state, u8* data, u32 capacity) {
    const u32 bytes = 4 + sizeof(Song);
    if (capacity < bytes) return 0;
    for (u32 i = 0; i < 4; ++i) data[i] = static_cast<u8>(kSaved >> (8 * i));
    const u8* song = reinterpret_cast<const u8*>(&state.song);
    for (u32 i = 0; i < sizeof(Song); ++i) data[4 + i] = song[i];
    return bytes;
}

inline void control_load(ControlState& state, const u8* data, u32 bytes) {
    u32 version = 0;
    for (u32 i = 0; i < 4 && i < bytes; ++i) version |= static_cast<u32>(data[i]) << (8 * i);
    const bool now = bytes == 4 + sizeof(Song) && version == kSaved;
    const bool before = bytes == 4 + kSongBefore && (version == kSaved045 || version == kSavedBefore);
    if (now || before) {
        u8* song = reinterpret_cast<u8*>(&state.song);
        for (u32 i = 0; i < (now ? sizeof(Song) : kSongBefore); ++i) song[i] = data[4 + i];
        if (before) default_keys(state.song);
        else
            for (u32 v = 0; v <= kKeyVoices; ++v)
                if (state.song.keys[v] > 127) state.song.keys[v] = v < kKeyVoices ? kDefaultKeys[v] : 0;
        if (version == kSavedBefore) {
            migrate_roles(state.song);
            state.song.reserved = 0;
        }
    } else {
        default_song(state.song);
    }
    state.saved = kSaved;
    // The SDK resets the controller before it supplies the new song.
    // Recompute the stopped preview with the seed that just loaded.
    state.take = take_of(state.song.seed, 0, 0);
    state.dirty = 1;
}

inline Lane& selected(ControlState& state) { return state.song.lanes[state.lane]; }

inline i8 stepped(i8 value, const Spec& s, i32 direction) {
    return static_cast<i8>(clampi(value + direction, s.minimum, s.maximum));
}

// Shift + encoder, on any page: 1 rerolls (a new take from the next bar),
// 2 holds the current song (it loops), 3 moves to the next song, 4 to the
// next section, each from the next bar.
inline void restart_at(ControlState& state, i32 since) {
    // The next transport bar plays take bar `since`.
    const i32 next_abs = state.origin + state.bar + 1;
    state.origin = next_abs - since;
}
inline void act(ControlState& state, u32 action, i32 direction) {
    Song& song = state.song;
    Place at;
    locate(state.take, state.globals, state.bar, song.frozen_at, at);
    switch (action) {
    case 0:
        song.seed = static_cast<u16>(song.seed + direction);
        state.take = take_of(song.seed, state.plays, state.clock_us);
        song.frozen_at = -1;
        restart_at(state, 0);
        break;
    case 1:
        song.frozen_at = direction > 0 ? static_cast<i16>(at.number) : -1;
        break;
    case 2:
        if (direction > 0) {
            song.frozen_at = -1;
            restart_at(state, state.bar - at.bar + at.length);
        }
        break;
    default:
        if (direction > 0) restart_at(state, state.bar - at.section_bar + at.section_bars);
    }
}

inline void turn(ControlState& state, u32 slot, i32 direction, bool shift) {
    state.dirty = 1;
    if (shift) {
        act(state, slot % 4, direction);
        return;
    }
    Lane& lane = selected(state);
    if ((state.page == kLane || state.page == kRoute) && slot == 0) {
        state.lane = static_cast<u8>(clampi(state.lane + direction, 0, kLanes - 1));
        return;
    }
    const u32 role = static_cast<u32>(lane.main[kRoleSlot]);
    const Spec& s = spec(state.page, slot, role);
    if (s.format == kBlank) return;
    // Kit 046: a drums or perc lane's M4 drum call and key map.
    if (state.page == kRoute && drum_role(role) && (slot == kCallSlot || slot == kVoiceSlot || slot == kKeySlot)) {
        Song& song = state.song;
        u8& voice = song.keys[kKeyVoices];
        if (slot == kCallSlot) set_drum_call(song, clampi((drum_call_036(song) ? 1 : 0) + direction, 0, 1));
        else if (slot == kVoiceSlot) voice = static_cast<u8>(clampi(voice % kKeyVoices + direction, 0, kKeyVoices - 1));
        else song.keys[voice % kKeyVoices] = static_cast<u8>(clampi(song.keys[voice % kKeyVoices] + direction, 0, 127));
        return;
    }
    if (state.page == kLane && slot == kRoleSlot) set_role(lane, static_cast<u32>(stepped(lane.main[slot], s, direction)));
    else if (state.page == kLane) lane.main[slot] = stepped(lane.main[slot], s, direction);
    else if (state.page == kRoute && slot >= kStartSlot)
        set_song_option(state.song, slot, clampi(song_option(state.song, slot) + direction, s.minimum, s.maximum));
    else if (state.page == kRoute) lane.route[slot] = stepped(lane.route[slot], s, direction);
}

inline void ensure(ControlState& state, i32 since, u32 bpm_x10) {
    if (state.generated && !state.dirty && state.bar == since) return;
    generate(state.song, state.globals, state.take, since, state.current, bpm_x10);
    state.bar = since;
    state.generated = 1;
    state.dirty = 0;
}

// Kit 046: how long drum hit `index` of the bar may sound: to kGapUs before
// its pad's next strike on its track (this bar, else the bar's first again),
// at least kMinGateUs, at most its length.
inline u32 drum_gate_us(const ControlState& state, u32 index, u32 tick_us) {
    const Event& e = state.current.events[index];
    const u32 target = static_cast<u32>(state.song.lanes[e.lane].route[kTargetSlot]);
    const u32 key = drum_key(state.song, e);
    u32 gap = 0xffffffffu;
    for (u32 i = 0; i < state.current.count; ++i) {
        const Event& o = state.current.events[i];
        const Lane& ol = state.song.lanes[o.lane];
        if (i == index || !drum_role(static_cast<u32>(ol.main[kRoleSlot])) || ol.route[kMute] ||
            static_cast<u32>(ol.route[kTargetSlot]) != target || drum_key(state.song, o) != key)
            continue;
        const u32 d = o.tick > e.tick ? o.tick - e.tick : o.tick + kBarTicks - e.tick;
        if (d < gap) gap = d;
    }
    u32 us = e.length * tick_us;
    if (gap != 0xffffffffu && gap * tick_us < us + kGapUs) us = gap * tick_us > kGapUs ? gap * tick_us - kGapUs : 0;
    return us < kMinGateUs ? kMinGateUs : us;
}

// Kit 046: true when `key` was struck within kDedupeUs; else notes this strike.
inline bool repeated(ControlState& state, u32 key, u32 tick, u32 tick_us) {
    for (u32 r = 0; r < kRecent; ++r) {
        const Recent& h = state.recent[r];
        if (h.used && h.key == key && tick >= h.tick && (tick - h.tick) * tick_us < kDedupeUs) return true;
    }
    Recent& h = state.recent[state.recent_next];
    state.recent_next = (state.recent_next + 1) % kRecent;
    h.tick = tick;
    h.key = static_cast<u8>(key);
    h.used = 1;
    return false;
}

const u32 kTestTrack = 3, kTestPitch = 60, kTestVelocity = 100, kTestUs = 4000000, kTestBars = 3;
inline void play(ControlState& state, u32 index, u32 at_tick, u32 tick_us, opxy::track_control::Overlay& overlay) {
    const Event& e = state.current.events[index];
    const Lane& lane = state.song.lanes[e.lane];
    if (lane.route[kMute]) return;
    const u32 target = static_cast<u32>(lane.route[kTargetSlot]);
    // The test note has t4 to itself.
    if (test_note(state.song) && target == kTestTrack) return;
    const auto destination = opxy::hardware::InstrumentTrack::fromNumber(target + 1);
    if (!destination.hasValue()) return;
    const u32 us = e.length * tick_us;
    // Kit 043: drums and perc strike every hit through kit 036's exact call
    // (gate 0x7fffffff:0, flags 0, source 1); keys
    // and pad tie a chord tone they still hold; every other lane strikes
    // each note in the chosen start mode.
    const u32 role = static_cast<u32>(lane.main[kRoleSlot]);
    // Kit 046: drums and perc play their key map pads like a hand-pressed
    // pad (key-down, then key-up after a short gate) or, with hit 036, kit
    // 036's call; never transposed, deduped, released before a re-strike.
    if (drum_role(role)) {
        const u32 key = drum_key(state.song, e);
        if (repeated(state, key, at_tick, tick_us)) return;
        const u32 gate = drum_gate_us(state, index, tick_us);
        // Kit 055 port: the current SDK has one note start (held); the kit
        // 036 to 046 start modes are gone, so the drum call option is unused.
        overlay.play(destination.value(), key, e.velocity, gate);
        state.flash_us[e.lane] = kFlashUs;
        return;
    }
    // Kit 045: start mode D sends every lane through kit 036's call.
    // Kit 056: every lane but drums and perc (above, unchanged) starts as a held
    // key (play_held), as kit 048's default start did, so keys, chords, pads,
    // bass and leads sustain their full length instead of stock's short gate.
    overlay.playHeld(destination.value(), e.pitch, e.velocity,
                             us < opxy::control::longest_note_us ? us : opxy::control::longest_note_us);
    state.flash_us[e.lane] = kFlashUs;
}

// Plays every note whose tick has come since the last call.
inline void advance(ControlState& state, const opxy::Transport& transport, opxy::track_control::Overlay& overlay) {
    const u32 now = transport.ticks96;
    if (!transport.playing) {
        state.playing = 0;
        return;
    }
    if (!state.playing) {
        // A new play: a new take, from this bar.
        ++state.plays;
        state.take = take_of(state.song.seed, state.plays, now ^ state.clock_us);
        state.song.frozen_at = -1;
        state.origin = static_cast<i32>(now / kBarTicks);
        state.generated = 0;
    }
    if (!state.playing || now < state.next_tick || now - state.next_tick > kBarTicks) state.next_tick = now;
    state.playing = 1;
    const u32 tick_us = 600000000u / ((transport.bpm_x10 ? transport.bpm_x10 : 1200u) * 96u);
    while (state.next_tick <= now) {
        const i32 bar = static_cast<i32>(state.next_tick / kBarTicks);
        ensure(state, bar - state.origin, transport.bpm_x10);
        const u32 start = static_cast<u32>(bar) * kBarTicks, last = start + kBarTicks - 1;
        const u32 end = now < last ? now : last;
        // Kit 039 diagnostic: one 4 s note on t4 every third bar, in the
        // chosen start mode, to time by ear (or a stopwatch) on the device.
        if (test_note(state.song) && start >= state.next_tick && start <= end && (bar - state.origin) % kTestBars == 0)
            overlay.play(opxy::hardware::InstrumentTrack::fromNumber(kTestTrack + 1).value(), kTestPitch, kTestVelocity, kTestUs);
        for (u32 i = 0; i < state.current.count; ++i) {
            const u32 t = start + state.current.events[i].tick;
            if (t >= state.next_tick && t <= end) play(state, i, t, tick_us, overlay);
        }
        state.next_tick = end + 1;
    }
}

inline void control(ControlState& state, const opxy::track_control::Input& input, opxy::track_control::Overlay& overlay) {
    Globals globals;
    bool changed = false;
    for (u32 i = 0; i < kGlobals; ++i) {
        globals.v[i] = global_value(i, input.value(input.track(), opxy::hardware::TrackWord::fromIndex(i).value()));
        changed = changed || globals.v[i] != state.globals.v[i];
    }
    if (changed) {
        state.globals = globals;
        state.dirty = 1;
    }
    if (input.pageKey() >= 1 && input.pageKey() <= kPages) state.page = static_cast<u8>(input.pageKey() - 1);
    state.clock_us += input.elapsedMicroseconds();
    for (u32 i = 0; i < input.turns().size(); ++i) turn(state, input.turns()[i].slot, input.turns()[i].direction, input.isShiftHeld() != 0);
    for (u32 l = 0; l < kLanes; ++l)
        state.flash_us[l] = state.flash_us[l] > input.elapsedMicroseconds() ? state.flash_us[l] - input.elapsedMicroseconds() : 0;

    advance(state, input.transport(), overlay);
    // Stopped, the song waits at its start whatever the transport's ticks
    // read, so nothing moves or evolves until play.
    const Position at = {input.transport().playing ? input.transport().ticks96 : 0u, input.transport().playing != 0};
    if (input.transport().playing) ensure(state, static_cast<i32>(at.tick / kBarTicks) - state.origin, input.transport().bpm_x10);
    else ensure(state, 0, input.transport().bpm_x10);
    overlay.captureTurns(state.page != kConduct || input.isShiftHeld());

    Words w;
    words(state.song, state.page, state.lane, state.current, state.bar, at, input.isShiftHeld() != 0, state.flash_us,
          state.globals, state.take, w);
    // Kit 055 port: the kit 040 note stats diagnostic needs SDK fields that
    // the current SDK does not have, so it is left out.
    for (u32 i = 0; i < kWords; ++i) overlay.display()[i] = static_cast<i32>(w.v[i]);
}
}

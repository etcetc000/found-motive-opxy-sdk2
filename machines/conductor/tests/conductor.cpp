// Conductor's generator and control, compiled for the host and run by
// python sdk.py test --machine <folder>.
#include "../control.cpp"
#include <cstdio>
#include <cstring>

using namespace fmconductor;

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

// A saved control word holding an enum's choice, as stock stores it.
static i32 choice_word(u32 choice, u32 count) { return static_cast<i32>(((2 * choice + 1) * 32768u / (2 * count)) << 16); }
static i32 percent_word(u32 percent) { return static_cast<i32>((percent * 32767u / 100u) << 16); }

static Globals globals(u32 key = 0, u32 mood = 0, u32 energy = 50, u32 swing = 28, u32 length = 0, u32 melody = 60,
                       u32 drums = 50, u32 lazy = 45) {
    const i32 words[kGlobals] = {choice_word(key, 13), choice_word(mood, 4), percent_word(energy), percent_word(swing),
                                 choice_word(length, 2), percent_word(melody), percent_word(drums), percent_word(lazy)};
    Globals g;
    for (u32 i = 0; i < kGlobals; ++i) g.v[i] = global_value(i, words[i]);
    return g;
}

static void globals_decode() {
    for (u32 c = 0; c < 13; ++c) check(global_value(kKey, choice_word(c, 13)) == static_cast<i32>(c), "key choices decode");
    check(global_value(kEnergy, percent_word(100)) == 100 && global_value(kEnergy, 0) == 0, "percentages decode");
}

// The same take plays the same bar; a new take plays new songs.
static void generation() {
    Song song;
    default_song(song);
    const Globals g = globals();
    static Bar a, b;
    generate(song, g, 77, 9, a);
    generate(song, g, 77, 9, b);
    check(a.count == b.count && std::memcmp(a.events, b.events, a.count * sizeof(Event)) == 0, "a bar is the same each time");
    generate(song, g, 77, -1, a);
    check(a.count == 0, "a bar before the take starts is silent");
    u32 differ = 0;
    for (u32 t = 1; t < 9; ++t) {
        Tune x, y;
        make_tune(t * 1013, 0, g, x);
        make_tune(t * 7919 + 5, 0, g, y);
        differ += x.verse_shape != y.verse_shape || x.beat.kick != y.beat.kick || x.key != y.key || x.length != y.length;
    }
    check(differ >= 7, "new takes invent new songs");
    // Progressions: many shapes, each closing on a dominant and opening off one.
    u32 shapes[256], distinct = 0;
    bool cadences = true, opens = true;
    for (u32 n = 0; n < 256; ++n) {
        Tune t;
        make_tune(4242, n, globals(0, n % 4), t);
        for (u32 k = 0; k < 2; ++k) {
            const u8* p = k ? t.hook : t.verse;
            const u32 q = static_cast<u32>(chord_quality(p[15]));
            cadences = cadences && (dominant_family(q) || q == kHalfDim || q == kDim7);
        }
        opens = opens && chord_root(t.verse[0]) != 7 && chord_root(t.verse[0]) != 1;
        bool seen = false;
        for (u32 i = 0; i < distinct; ++i) seen = seen || shapes[i] == t.verse_shape;
        if (!seen) shapes[distinct++] = t.verse_shape;
    }
    check(cadences, "every progression cadences on a dominant at bar 8");
    check(opens, "every verse opens away from the dominant");
    check(distinct >= 200, "progressions are invented, not picked: hundreds of shapes");
    // Half time comes up at about the measured rate, and moves the anchor to 3.
    u32 halves = 0, classics = 0;
    for (u32 n = 0; n < 20000; ++n) {
        Groove gr;
        make_groove(mix(0x5eed, n), 50, gr);
        classics += gr.classic != 0;
        if (gr.half) {
            halves += gr.classic == 0;
            check(gr.snare & 0x0100 && !(gr.snare & 0x1010) && !(gr.kick & 0x0100), "a half-time groove puts the snare alone on 3");
        } else check((gr.snare & 0x1010) == 0x1010, "a groove anchors the snare on 2 and 4");
    }
    check(halves > 40 && halves < 250, "half time comes up at about the measured rate");
    check(classics > 2800 && classics < 3900, "about one groove in six is a classic grid");
    for (u32 i = 0; i < 8; ++i) check(kClassics[i].half ? kClassics[i].snare == 0x0100 && !(kClassics[i].kick & 0x0100) : (kClassics[i].snare & 0x1010) == 0x1010, "classic grids keep the anchor");
    std::printf("progression shapes: %u distinct in 256 songs\n", distinct);
}

static bool groove_section(u32 s) { return s == kMain || s == kHook || s == kSoft; }

// Half an hour of stream, at 80 BPM 600 bars, for each length and a few
// takes, checked for coherence: song form, backbeat, harmony, motifs, density.
static void streaming() {
    Song song;
    default_song(song);
    static Bar bar;
    for (u32 length = 0; length < 2; ++length)
        for (u32 take = 1; take < 7; ++take) {
            const Globals g = globals(0, take % 4, 30 + take * 10, 28, length);
            const u32 t = take_of(static_cast<u16>(take * 31), take, take * 99991u);
            i32 last = -1, songs = 0, shortest = 999, longest = 0, gaps = 0;
            bool fits = true, ranged = true, quiet_edges = true, notes = true, backbeat = true, form = true;
            bool neighbours = true, dense_ok = true, motifs = true, drum_ok = true;
            u32 groove_bars = 0, kick_one = 0, repeats = 0, repeats_checked = 0, masks[4] = {};
            u32 total = 0, melody = 0, strong = 0, strong_tones = 0, hooks_checked = 0;
            Tune tune, before;
            u32 hook_sig[4] = {}, hook_count = 0, hook_notes = 0;
            for (i32 since = 0; since < 600; ++since) {
                Place at;
                locate(t, g, since, -1, at);
                if (at.number != last) {
                    if (hook_count >= 2) {
                        ++hooks_checked;
                        for (u32 i = 1; i < hook_count && i < 4; ++i) motifs = motifs && hook_sig[i] == hook_sig[0];
                    }
                    hook_count = 0;
                    last = at.number;
                    shortest = at.length < shortest ? at.length : shortest;
                    longest = at.length > longest ? at.length : longest;
                    before = tune;
                    make_tune(t, at.number, g, tune);
                    if (songs > 0)
                        neighbours = neighbours && tune.key != before.key && tune.verse_shape != before.verse_shape && tune.beat.kick != before.beat.kick;
                    // The form: intro, groove sections in 4 bar units, the hook twice, a break, an outro.
                    u32 hooks = 0, breaks = 0;
                    for (u32 i = 0; i < tune.parts_count; ++i) {
                        const Part& p = tune.parts[i];
                        if (groove_section(p.section)) form = form && p.bars % 4 == 0 && p.bars > 0;
                        else form = form && (p.bars == 2 || p.bars == 4);
                        hooks += p.section == kHook;
                        breaks += p.section == kBreak;
                    }
                    form = form && tune.parts[0].section == kIntro && tune.parts[tune.parts_count - 1].section == kOutro && hooks >= 2 && breaks >= 1;
                    ++songs;
                }
                generate(song, g, t, since, bar);
                fits = fits && bar.count < 190;
                u32 kicksnare = 0, two = 0, four = 0, three = 0, one = 0, mel = 0, drum_events = 0, mask = 0;
                u32 sig = 0x9e37;
                for (u32 i = 0; i < bar.count; ++i) {
                    const Event& e = bar.events[i];
                    const u32 step = (e.tick + 6u) / kTicks % 16u;
                    ranged = ranged && e.pitch < 120 && e.velocity > 0 && e.velocity < 128 && e.tick < kBarTicks;
                    if (e.lane == 0) {
                        kicksnare += e.voice == kKick || e.voice == kSnare;
                        const bool backbeat_hit = (e.voice == kSnare && e.velocity >= 60) || e.voice == kRim;
                        two += backbeat_hit && step == 4;
                        four += backbeat_hit && step == 12;
                        three += backbeat_hit && step == 8;
                        one += e.voice == kKick && step == 0;
                        ++drum_events;
                        if (e.voice == kKick) mask |= 1u << step;
                        if (backbeat_hit && step % 4 == 0) mask |= 1u << (16 + step);
                    }
                    if (e.lane == 3) {
                        ++melody;
                        ++mel;
                        sig = mix(sig, step << 8 | e.pitch);
                        if (step % 4 == 0) {
                            ++strong;
                            strong_tones += chord_tone(tune.key, chord_of(tune, at.section, at.section_bar, step >= 8), e.pitch, true);
                        }
                    }
                }
                if (at.section == kHook && at.section_bar == 0 && hook_count < 4) { hook_sig[hook_count++] = sig; hook_notes += mel; }
                if (groove_section(at.section)) {
                    const bool fill_bar = at.section_bar % 8 == 7 || at.section_bar == at.section_bars - 1;
                    const bool anchor = tune.beat.half ? three >= 1 : two >= 1 && (four >= 1 || fill_bar);
                    backbeat = backbeat && anchor;
                    ++groove_bars;
                    kick_one += one >= 1;
                    drum_ok = drum_ok && drum_events >= 3 && drum_events <= 48;
                    // The groove repeats: a bar plays what the bar 4 before played, fills aside.
                    if (at.section_bar >= 4 && !fill_bar && at.section_bar % 8 != 3) {
                        ++repeats_checked;
                        repeats += mask == masks[at.section_bar % 4];
                    }
                    if (!fill_bar) masks[at.section_bar % 4] = mask;
                }
                if (at.section == kIntro || at.section == kOutro || at.section == kBreak) quiet_edges = quiet_edges && kicksnare == 0;
                if (at.section == kIntro && at.section_bar == 0) ++gaps;
                dense_ok = dense_ok && mel <= 9 && bar.count <= 120;
                notes = notes && (bar.count > 0 || at.section == kIntro);
                total += bar.count;
            }
            check(fits && ranged, "every bar's notes fit and are in range");
            check(quiet_edges, "intros, breaks and outros leave the drums out");
            check(backbeat, "groove sections keep the backbeat anchor (snare on 2 and 4, or 3 in half time)");
            check(kick_one * 100 >= groove_bars * 60 && kick_one < groove_bars + 1, "the kick is on 1 in most groove bars, as in the data");
            check(repeats_checked >= 8 && repeats == repeats_checked, "the groove repeats within a section, apart from fills and small variations");
            check(drum_ok, "drum density stays within bounds");
            if (take == 1) std::printf("kick on 1 in %u of %u groove bars; %u bars checked for repetition\n", kick_one, groove_bars, repeats_checked);
            check(form, "every song: intro, groove sections in 4 bar units, hook twice, a break, an outro");
            check(shortest >= 20 && longest <= (length ? 32 : 26) && (length == 0 || shortest >= 26), "songs last about a minute");
            check(songs >= (length ? 18 : 23) && gaps == songs, "half an hour holds many songs, each with an intro");
            check(neighbours, "no song repeats the key, progression shape or kick of the one before");
            check(strong > 0 && strong_tones * 100 >= strong * 92, "melody notes on strong beats are mostly chord tones");
            check(motifs && hooks_checked >= static_cast<u32>(songs) - 2 && hook_notes > 0, "the hook motif comes back in every hook");
            check(dense_ok && notes && melody > 500 && melody < 4000, "the stream keeps playing, with a melody, within density bounds");
            if (take == 1)
                std::printf("length %u: %d songs, bars %d..%d, %u notes, %u melody, strong-beat chord tones %u/%u\n", length, songs,
                            shortest, longest, total, melody, strong_tones, strong);
        }
}

static opxy::control::Input input;
static opxy::control::Overlay overlay;
static ControlState state;

static void tick(u32 ticks96, bool playing) {
    std::memset(&overlay, 0, sizeof overlay);
    input.transport.ticks96 = ticks96;
    input.transport.playing = playing;
    opxy::track_control::Overlay out{overlay, {false, true, false}};
    control(state, opxy::track_control::Input{input}, out);
    input.page_key = 0;
    input.turn_count = 0;
}

static void turn_once(u32 slot, i16 direction) {
    input.turn_count = 1;
    input.turns[0].slot = static_cast<u8>(slot);
    input.turns[0].direction = direction;
}

static const u32* shown() { return reinterpret_cast<const u32*>(overlay.display); }

// M2's words mark each lane's notes, and only those; M3's put the selected
// lane's notes on rows inside the range it labels.
static void playing_pages() {
    const u32 at = 12 * kBarTicks;  // the main section, where every lane plays
    input.page_key = kLane + 1;
    tick(at, true);
    Words expected = {};
    for (u32 i = 0; i < state.current.count; ++i)
        set_bit(expected, kHits, state.current.events[i].lane * kSteps + state.current.events[i].tick / kTicks);
    bool same = state.current.count > 0;
    for (u32 i = 0; i < 4; ++i) same = same && shown()[kHits + i] == expected.v[kHits + i];
    check(same, "M2 marks every lane's notes in their steps and nothing else");

    input.page_key = kDetail + 1;
    i32 margins[2] = {0, 0}, bands[2] = {0, 0};
    const u32 lanes[2] = {2, 4};  // the keys and the pad, which play from the intro
    for (u32 k = 0; k < 2; ++k) {
        state.lane = static_cast<u8>(lanes[k]);
        tick(at + 1 + k, true);
        const u32 range = shown()[kRange];
        const i32 low = static_cast<i32>(field(range, 0, 7)), band = static_cast<i32>(field(range, 7, 4));
        bool placed = band >= 1 && !field(range, 11, 1);
        i32 lowest = 127, highest = 0;
        for (u32 i = 0; i < state.current.count; ++i) {
            const Event& e = state.current.events[i];
            if (e.lane != lanes[k]) continue;
            const i32 row = (e.pitch - low) / band;
            placed = placed && e.pitch >= low && row < static_cast<i32>(kRollRows) &&
                     bit(shown(), kRoll, static_cast<u32>(row) * kSteps + e.tick / kTicks);
            lowest = e.pitch < lowest ? e.pitch : lowest;
            highest = e.pitch > highest ? e.pitch : highest;
        }
        check(lowest <= highest && placed, "M3 shows each of the lane's notes on a row inside its labelled range");
        margins[k] = (lowest - low) - (low + static_cast<i32>(kRollRows) * band - 1 - highest);
        bands[k] = band;
    }
    (void)margins;
    (void)bands;
    tick(at + 3, false);
}

static void controlling() {
    std::memset(&input, 0, sizeof input);
    std::memset(&state, 0, sizeof state);
    input.track = 11;
    input.transport.bpm_x10 = 1200;
    const Globals g = globals();
    const i32 words[kGlobals] = {choice_word(0, 13), choice_word(0, 4), percent_word(50), percent_word(55),
                                 choice_word(0, 2), percent_word(60), percent_word(50), percent_word(40)};
    for (u32 i = 0; i < kGlobals; ++i) input.values[11][i] = words[i];
    control_reset(state);

    tick(0, false);
    check(state.page == kConduct && !overlay.own_turns, "M1 leaves the encoders to stock");
    input.shift = 1;
    tick(0, false);
    check(overlay.own_turns == 1, "Shift on M1 takes the encoders");
    turn_once(1, 1);
    tick(0, false);
    check(state.song.frozen_at == 0, "Shift + encoder 2 holds the current song");
    turn_once(1, -1);
    tick(0, false);
    check(state.song.frozen_at == -1, "and lets it go");
    input.shift = 0;

    input.page_key = 2;
    tick(0, false);
    check(state.page == kLane && overlay.own_turns == 1, "M2 opens the lanes page, which takes the encoders");
    turn_once(0, 1);
    tick(0, false);
    check(state.lane == 1, "encoder 1 selects the lane");
    turn_once(kRoleSlot, 1);
    tick(0, false);
    check(state.song.lanes[1].main[kRoleSlot] == kChord, "encoder 2 steps the lane's role");
    input.page_key = 2;
    tick(0, false);
    check(state.page == kLane, "M2 again stays on the lanes page");
    input.page_key = 4;
    tick(0, false);
    check(state.page == kRoute, "M4 opens the route page from another of its own");
    input.page_key = 3;
    tick(0, false);
    check(state.page == kDetail, "M3 opens the lane page");
    input.page_key = 1;
    tick(0, false);
    check(state.page == kConduct && !overlay.own_turns, "M1 returns to the saved controls");

    // Playback: one bar, tick by tick, plays exactly the bar's notes on their tracks.
    default_song(state.song);
    state.song.lanes[2].route[kTargetSlot] = 6;  // keys, which play from the intro
    state.song.lanes[3].route[kMute] = 1;
    state.dirty = 1;
    static Bar expected;
    tick(0, false);
    tick(0, true);
    const u32 first_take = state.take;
    generate(state.song, g, state.take, 0, expected);
    u32 want = 0, got = 0, on_seven = 0;
    bool targets = true;
    for (u32 i = 0; i < expected.count; ++i) want += expected.events[i].lane != 3;
    for (u32 n = 0; n < overlay.note_count; ++n) ++got;
    for (u32 t = 5; t < kBarTicks; t = t + 5 < kBarTicks || t == kBarTicks - 1 ? t + 5 : kBarTicks - 1) {
        tick(t, true);
        for (u32 n = 0; n < overlay.note_count; ++n) {
            ++got;
            on_seven += overlay.notes[n].track == 6;
            targets = targets && overlay.notes[n].track != 5;
        }
    }
    if (got != want) std::printf("got %u want %u\n", got, want);
    check(got == want, "a bar plays each of its unmuted notes once");
    check(on_seven > 0 && targets, "lanes play on their routed tracks, muted lanes not at all");
    tick(kBarTicks + 40, false);
    check(state.playing == 0, "stopping ends playback");

    // Starting again later in the song plays from there, not what it skipped.
    static Bar later;
    u32 at = 0;
    const u32 restart = kBarTicks + 300;
    tick(restart, true);
    check(state.take != first_take && state.origin == 1, "each play starts a new take from its bar");
    generate(state.song, g, state.take, 0, later);
    for (u32 i = 0; i < later.count; ++i) at += later.events[i].tick == 300 && later.events[i].lane != 3;
    check(overlay.note_count == at, "starting plays only the notes at the start position");
    tick(restart + 1, false);

    // Stopped, the song waits at its start however the transport's ticks run.
    tick(5 * kBarTicks + 7 * kTicks, false);
    const i32 stopped_bar = state.bar;
    const u32 stopped_state = static_cast<u32>(overlay.display[kState]);
    tick(9 * kBarTicks + 2 * kTicks, false);
    check(stopped_bar == 0 && state.bar == 0, "stopped, the song stays at its first bar");
    check(static_cast<u32>(overlay.display[kState]) == stopped_state && field(stopped_state, 7, 4) == 0,
          "stopped, the display's step stays put");
    playing_pages();

    // Save and load.
    // The native adapter supplies the savedBytes limit from definition.json.
    constexpr u32 capacity = 200;
    static_assert(4 + sizeof(Song) == capacity, "Check the CND4 format and savedBytes");
    static u8 data[capacity];
    state.song.seed = 1234;
    check(control_save(state, data, capacity - 1) == 0, "a short buffer cannot save a partial song");
    const u32 bytes = control_save(state, data, sizeof data);
    check(bytes == 4 + sizeof(Song), "the song saves whole");
    static ControlState loaded;
    std::memset(&loaded, 0, sizeof loaded);
    control_reset(loaded);
    control_load(loaded, data, bytes);
    check(loaded.take == take_of(state.song.seed, 0, 0), "the stopped preview uses the restored seed");
    check(std::memcmp(&loaded.song, &state.song, sizeof(Song)) == 0, "a saved song loads back");
    data[0] ^= 4;
    control_load(loaded, data, bytes);
    check(loaded.song.seed == 0 && loaded.song.lanes[0].main[kRoleSlot] == kDrum, "another version loads the default song");
    data[0] ^= 4;
    // Kit 039: a "CND2" song from kits 032..035 with lanes 7 and 8 off gets
    // perc and counter; one that chose other roles keeps them.
    {
        static u8 old[1024];
        static ControlState migrated;
        std::memcpy(old, data, bytes);
        old[0] = 0x32;
        Song song = state.song;
        song.lanes[6].main[kRoleSlot] = kOff;
        song.lanes[7].main[kRoleSlot] = kOff;
        song.reserved = 7;
        std::memcpy(old + 4, &song, sizeof song);
        std::memset(&migrated, 0, sizeof migrated);
        const u32 old_bytes = 4 + kSongBefore;  // kit 046: old songs have no key map
        control_load(migrated, old, old_bytes);
        check(migrated.song.seed == 1234 && migrated.song.lanes[6].main[kRoleSlot] == kPerc &&
              migrated.song.lanes[7].main[kRoleSlot] == kCounter && migrated.song.reserved == 0,
              "an old saved song gets perc on lane 7 and counter on lane 8");
        song.lanes[6].main[kRoleSlot] = kBass;
        std::memcpy(old + 4, &song, sizeof song);
        control_load(migrated, old, old_bytes);
        check(migrated.song.lanes[6].main[kRoleSlot] == kBass, "an old song's chosen role stays");
        check(std::memcmp(migrated.song.keys, kDefaultKeys, kKeyVoices) == 0, "an old song gets the default drum key map");
        old[0] = 0x33;  // "CND3", kits 039..045
        control_load(migrated, old, old_bytes);
        check(migrated.song.lanes[6].main[kRoleSlot] == kBass && migrated.song.seed == 1234 &&
              std::memcmp(migrated.song.keys, kDefaultKeys, kKeyVoices) == 0, "a kit 045 song loads with the default key map");
        Song mapped = state.song;
        mapped.keys[kVKick] = 54;
        std::memcpy(old, data, bytes);
        std::memcpy(old + 4, &mapped, sizeof mapped);
        control_load(migrated, old, bytes);
        check(migrated.song.keys[kVKick] == 54, "the drum key map saves with the project");
        Song options = state.song;
        set_song_option(options, kStartSlot, 2);
        set_song_option(options, kTestSlot, 1);
        check(start_mode(options) == 2 && test_note(options) && song_option(options, kStartSlot) == 2,
              "the start mode and test note save in the song");
        set_song_option(options, kStartSlot, 1);
        set_song_option(options, kTestSlot, 0);
        check(start_mode(options) == 1 && !test_note(options), "the options change on their own");
    }
    loaded.song.seed = 9876;
    control_reset(loaded);
    control_load(loaded, data, 0);
    check(loaded.take == take_of(0, 0, 0), "an empty project clears the previous preview");
    check(loaded.song.lanes[1].main[kRoleSlot] == kBass, "a project without data starts with the default song");
}

// The default feel: MPC style swing near 57%, the snare 10..25 ms late at any
// tempo, the kick on the grid or early, every offset bounded, bars in order.
static void feeling() {
    bool band = true, dilla = true, straight = true, monotone = true;
    for (u32 i = 0; i < 4000; ++i) {
        const i32 s = swing_pct_x10(28, hash(i, 5), false), d = swing_pct_x10(28, hash(i, 5), true);
        band = band && s >= 540 && s <= 600 && swing_ticks(s) >= 2 && swing_ticks(s) <= 5;
        dilla = dilla && d > s && d <= 650;
        straight = straight && swing_pct_x10(0, hash(i, 6), i & 1) == 500;
        for (i32 v = 1; v < 100; ++v) monotone = monotone && swing_pct_x10(v, hash(i, 7), false) <= swing_pct_x10(v + 1, hash(i, 7), false) && swing_pct_x10(v, 0, false) <= 750;
    }
    check(band, "default swing stays in the 54..60% band, 2..5 ticks");
    check(dilla, "the lazy classic swings harder, never past 65%");
    check(straight && monotone, "the Swing control wins: 0 is straight, more is never less");
    bool bounded = true;
    Context c = {};
    Globals g = globals();
    c.g = &g;
    for (i32 lz = 0; lz <= 100; lz += 5) {
        g.v[kLazy] = lz;
        for (u32 d = 0; d < 2; ++d) {
            c.tune.beat.classic = d ? kLazyClassic : 0;
            for (u32 p = kFeelKick; p <= kFeelTexture; ++p) {
                const Feel f = feel(c, p);
                bounded = bounded && f.drift >= 0 && (f.lay < 0 ? -f.lay : f.lay) + f.drift <= kFeelMost;
            }
        }
    }
    check(bounded, "every part's feel stays within 60 ms of the grid");
    c.tune.beat.classic = 0;
    g = globals();
    const Feel sn = feel(c, kFeelSnare), kk = feel(c, kFeelKick), bs = feel(c, kFeelBass), ky = feel(c, kFeelKeys), hh = feel(c, kFeelHat);
    check(sn.lay >= 100 && sn.lay + sn.drift <= 250 && sn.lay - sn.drift >= 100, "the default snare sits 10..25 ms late");
    check(kk.lay <= 0 && kk.lay >= -50 && bs.lay > 0 && bs.lay < sn.lay && ky.lay > bs.lay && hh.drift > 0 && hh.lay < sn.lay,
          "kick on or before the grid, bass a touch behind, keys later, hats drifting lightly");
    c.bpm_x10 = 700;
    const i32 slow = ms_ticks(c, 200);
    c.bpm_x10 = 1400;
    check(slow > 0 && ms_ticks(c, 200) == 2 * slow && ms_ticks(c, -200) == -2 * slow, "lazy offsets are in ms, so they scale with tempo");
    // Whole bars at slow and fast tempos, lazy and not: in order, inside the bar,
    // and the anchor snare on 2 late by its feel in ms.
    Song song;
    default_song(song);
    static Bar bar;
    bool ordered = true, inside = true, anchor = true;
    for (u32 bpm = 700; bpm <= 1000; bpm += 150)
        for (u32 lz = 0; lz <= 100; lz += 45) {
            const Globals gg = globals(0, 1, 60, 28, 0, 60, 50, lz);
            opxy::i64 sum = 0, n = 0;
            for (u32 take = 3; take < 6; ++take)
                for (i32 since = 0; since < 300; ++since) {
                    generate(song, gg, take * 7919u, since, bar, bpm);
                    for (u32 i = 0; i < bar.count; ++i) {
                        const Event& e = bar.events[i];
                        inside = inside && e.tick < kBarTicks;
                        ordered = ordered && (i == 0 || bar.events[i - 1].tick <= e.tick);
                        if (e.voice == kSnare && e.tick >= 88 && e.tick < 119) { sum += e.tick - 96; ++n; }
                    }
                }
            const i32 ms_x10 = n ? static_cast<i32>(sum * 6000000 / (n * static_cast<opxy::i64>(bpm) * 96)) : -9999;
            const i32 want = static_cast<i32>(lz) * 4;
            anchor = anchor && n > 100 && ms_x10 >= want - 60 && ms_x10 <= want + 80;
        }
    check(ordered && inside, "feel never breaks event order or leaves the bar");
    check(anchor, "the snare on 2 lands as late in ms as the Lazy control asks, at every tempo");
}

// Note-offs come at each note's length, not at once: playing the stream,
// every melodic lane's notes ask the SDK for a hold of tens of ms or more,
// keys hold whole chords, the pad holds bars, the melody mixes long and
// short, and perc (t2) and the counter-melody (t8) speak.
static void sustaining() {
    std::memset(&input, 0, sizeof input);
    std::memset(&state, 0, sizeof state);
    input.track = 11;
    input.transport.bpm_x10 = 1200;
    const i32 words[kGlobals] = {choice_word(0, 13), choice_word(0, 4), percent_word(50), percent_word(55),
                                 choice_word(0, 2), percent_word(60), percent_word(50), percent_word(40)};
    for (u32 i = 0; i < kGlobals; ++i) input.values[11][i] = words[i];
    control_reset(state);
    default_song(state.song);
    state.dirty = 1;
    const u32 tick_us = 600000000u / (1200u * 96u);
    u32 count[8] = {}, shortest[8], longest[8] = {}, short_mel = 0, long_mel = 0, long_keys = 0;
    u32 vlo[8], vhi[8] = {}, vsum[8] = {}, vbins[8][8] = {};
    for (u32 t = 0; t < 8; ++t) vlo[t] = 127;
    for (u32 t = 0; t < 8; ++t) shortest[t] = ~0u;
    // Kit 039 presence: per song, the bar perc first plays; per hook, whether
    // the counter-melody answered.
    u32 songs = 0, perc_early = 0, hooks = 0, hooks_answered = 0, song_now = ~0u, hook_key = ~0u;
    bool gate_ok = true;
    bool perc_seen = false, hook_answered = false;
    tick(0, false);
    for (u32 t = 0; t < 700u * kBarTicks; t += 6) {
        tick(t, true);
        Place at;
        locate(state.take, state.globals, state.bar, state.song.frozen_at, at);
        if (at.number != song_now) {
            song_now = at.number;
            ++songs;
            perc_seen = false;
        }
        const u32 key = at.section == kHook ? at.number * 64 + at.occurrence : ~0u;
        if (key != hook_key) {
            if (hook_key != ~0u) { ++hooks; hooks_answered += hook_answered; }
            hook_key = key;
            hook_answered = false;
        }
        for (u32 n = 0; n < overlay.note_count; ++n) {
            const opxy::control::Note& note = overlay.notes[n];
            const u32 k = note.track & 7, us = note.length_us;
            // The default song routes drums and percussion to tracks 1 and 2.
            gate_ok = gate_ok && note.track < 8 &&
                      note.reserved == (k < 2 ? 0 : opxy::control::note_held);
            if (k == 1 && !perc_seen) { perc_seen = true; perc_early += at.bar < 15; }  // 15 bars: 40 s at 90 BPM
            if (k == 7 && at.section == kHook) hook_answered = true;
            ++count[k];
            vlo[k] = note.velocity < vlo[k] ? note.velocity : vlo[k];
            vhi[k] = note.velocity > vhi[k] ? note.velocity : vhi[k];
            vsum[k] += note.velocity;
            ++vbins[k][note.velocity / 16];
            shortest[k] = us < shortest[k] ? us : shortest[k];
            longest[k] = us > longest[k] ? us : longest[k];
            if (k == 5) { short_mel += us < 150000; long_mel += us > 500000; }
            if (k == 3) long_keys += us >= 1000000;
        }
    }
    check(gate_ok && count[0] && count[1] && count[3], "only melodic lanes use held gates");
    const u32 lanes[5] = {2, 3, 5, 6, 7};  // tracks 3, 4, 6, 7, 8
    for (u32 i = 0; i < 5; ++i) {
        const u32 k = lanes[i];
        std::printf("track %u: %u notes, %u..%u ms\n", k + 1, count[k], count[k] ? shortest[k] / 1000 : 0, longest[k] / 1000);
        check(count[k] > 0, "tracks 3, 4, 6, 7 and 8 all play");
        u32 used = 0;
        for (u32 b = 0; b < 8; ++b) used += vbins[k][b] * 20 >= count[k];
        std::printf("track %u velocity %u..%u, mean %u, %u bands of 16 used\n", k + 1, vlo[k], vhi[k], count[k] ? vsum[k] / count[k] : 0, used);
        check(vhi[k] - vlo[k] >= 30 && used >= 2, "velocity varies like a player on every melodic lane");
        check(shortest[k] >= 6 * tick_us && shortest[k] >= 30000, "no melodic note is released at once (each holds 6 ticks, 30 ms, or more)");
    }
    check(long_keys * 4 >= count[3] / 3, "keys hold chords for a second and more");
    check(shortest[6] >= 1500000, "the pad holds for bars");
    check(short_mel > 0 && long_mel > 0 && short_mel * 20 >= count[5] && long_mel * 20 >= count[5], "the melody mixes long and short notes");
    check(count[1] > 0 && count[1] < count[0] / 3, "perc on track 2 plays, sparser than the kit");
    check(count[7] < count[5] / 2, "the counter-melody answers, not constant");
    std::printf("perc within 15 bars in %u of %u songs; counter in %u of %u hooks\n", perc_early, songs, hooks_answered, hooks);
    check(perc_early * 4 >= songs * 3, "perc comes in early in most songs");
    check(hooks_answered * 4 >= hooks * 3, "the counter-melody answers in most hooks");
    tick(700u * kBarTicks, false);
}

// Kit 037: keys never strike a pitch that is still sounding (so no engine
// cuts its own voice), pushes are sparse, and some songs are darker.
static void keys_legato() {
    std::memset(&input, 0, sizeof input);
    std::memset(&state, 0, sizeof state);
    input.track = 11;
    input.transport.bpm_x10 = 900;
    const i32 words[kGlobals] = {choice_word(0, 13), choice_word(0, 4), percent_word(50), percent_word(55),
                                 choice_word(0, 2), percent_word(60), percent_word(50), percent_word(40)};
    for (u32 i = 0; i < kGlobals; ++i) input.values[11][i] = words[i];
    control_reset(state);
    default_song(state.song);
    state.dirty = 1;
    const unsigned long long tick_us = 600000000ull / (900ull * 96ull);
    unsigned long long ends[128] = {};
    u32 notes = 0, overlaps = 0, shorts = 0, tight = 0;
    tick(0, false);
    for (u32 t = 0; t < 500u * kBarTicks; ++t) {
        tick(t, true);
        const unsigned long long now = t * tick_us;
        for (u32 n = 0; n < overlay.note_count; ++n) {
            const opxy::control::Note& note = overlay.notes[n];
            if ((note.track & 7) != 3) continue;
            ++notes;
            if (ends[note.pitch] > now) { ++overlaps; if (overlaps < 4) std::printf("overlap bar %u tick %u pitch %u by %llu us len %u\n", t / kBarTicks, t % kBarTicks, note.pitch, ends[note.pitch] - now, note.length_us); }
            else if (ends[note.pitch] + 3000 > now && ends[note.pitch]) ++tight;
            ends[note.pitch] = now + note.length_us;
            shorts += note.length_us < 400000;
        }
    }
    std::printf("keys: %u notes, %u overlaps, %u tight, %u under 400 ms\n", notes, overlaps, tight, shorts);
    check(notes > 0, "keys play");
    check(overlaps == 0 && tight == 0, "keys never strike a pitch still sounding, and release it 3 ms or more before");
    check(shorts * 5 <= notes, "short stabs are a small part of the keys");
    tick(500u * kBarTicks, false);
    u32 dark[3] = {}, high = 0;
    for (u32 n = 0; n < 300; ++n) {
        Tune tu;
        make_tune(7, n, globals(0, n % 4), tu);
        ++dark[tu.dark % 3];
        if (tu.dark == 2)
            for (u32 i = 0; i < 16; ++i) {
                const u32 q = static_cast<u32>(chord_quality(tu.verse[i]));
                high += q == kSixNine || q == kMaj9 || q == kDom13 || q == kM11;
            }
    }
    std::printf("dark songs: %u as written, %u darker, %u dark; %u high extensions left in dark verses\n", dark[0], dark[1], dark[2], high);
    check(dark[0] > 30 && dark[1] > 30 && dark[2] > 30, "darkness varies by song");
    check(high == 0, "dark songs drop the high extensions");
}

int main() {
    globals_decode();
    feeling();
    generation();
    streaming();
    controlling();
    sustaining();
    keys_legato();
    if (!failures) std::puts("ok");
    return failures ? 1 : 0;
}

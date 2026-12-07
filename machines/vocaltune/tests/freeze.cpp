// Kit 021 host checks for Vocal Tune freeze: the settings encoding with
// freeze on and off, the prepare-time render, frozen playback matching live
// playback, and a re-freeze after a settings change. Kit 025: a plain K4
// press toggles freeze, each key (sample) freezes with its own pad, any
// start trim and the live formant re-freeze, a transpose plays live, the
// budget keeps pitch words, and the Shift caption shows the state.
// Kit 025b: freeze is off by default. Kit 025d: a plain K2 press toggles
// freeze; audio never renders it. The file worker renders it in prepare,
// and the SDK's GUI frame hook (sdk_sample_analysis_gui) renders it in small
// steps whenever the pad's settings or live formant and tune mix change.
// The state shows in the middle of the no-Shift page (DrumPanel::main).
#include "../sample.cpp"
#include <cstring>
// The SDK sets this before analysis_words (sample_cache.cpp); the host test
// owns it here.
extern "C" opxy::u32 sdk_sample_analysis_room_bytes = 0xffffffffu;
// The SDK sets these on the GUI role (sample_callbacks.cpp.in, sample_cache.cpp).
extern "C" opxy::u32 sdk_sample_gui_frames = 0;
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
const unsigned kRate = 44100;
const unsigned kFrames = 2 * 44100;
int failures = 0;

void check(const char* what, bool ok) {
    if (!ok) { ++failures; std::printf("FAIL %s\n", what); }
}

void sung(opxy::i16* dst, unsigned frames) {
    const double notes[4] = {196.0, 223.0, 245.0, 216.0};
    double phase = 0;
    for (unsigned i = 0; i < frames; ++i) {
        const unsigned n = (i * 4u) / frames;
        const double f = notes[n] * std::pow(2.0, 20.0 * std::sin(2 * 3.141592653589793 * 5.5 * i / kRate) / 1200.0);
        phase += f / kRate;
        if (phase > 1e6) phase -= 1e6;
        double y = 0;
        for (int h = 1; h * f < 4000.0; ++h) {
            const double hz = h * f;
            y += (1.0 / (1.0 + std::pow((hz - 700.0) / 150.0, 2)) + 0.08 / h) * std::sin(2 * 3.141592653589793 * h * phase);
        }
        dst[i] = opxy::i16(std::fmax(-1.0, std::fmin(1.0, 0.2 * y)) * 32000);
    }
}

bool analyze(const opxy::SampleView& view, std::vector<opxy::u32>& storage, opxy::SampleAnalysis& out) {
    const opxy::u32 words = vocaltune::analysis_words(view);
    if (!words) return false;
    storage.assign(words, 0);
    vocaltune::Preparation job;
    if (!vocaltune::prepare_begin(job, view, storage.data(), words)) return false;
    opxy::u32 cursor = 0;
    opxy::PrepareStatus status = opxy::prepare_running;
    for (int guard = 0; guard < 1000000 && status == opxy::prepare_running; ++guard)
        status = vocaltune::prepare_step(job, 4096, cursor);
    out.sample = view;
    return status == opxy::prepare_done && vocaltune::prepared(job, out) && out.word_count <= words;
}

// Plays the pad once from the start; returns the output and whether the
// voice used the frozen render for most blocks.
unsigned play(const opxy::SampleView& view, const opxy::SampleAnalysis& analysis, opxy::PadSettings settings,
              std::vector<double>& out, opxy::u32 begin = 0, opxy::i32 transpose = 0,
              opxy::i32 formant_live = 0x40000000) {
    vocaltune::Voice voice;
    vocaltune::initialize(voice, view);
    vocaltune::start(voice);
    opxy::u32 pitch[64] = {};
    opxy::i32 audio[64];
    opxy::i32 params[8] = {0x40000000, 0x40000000, 0x40000000, 0x40000000,
                           0x40000000, formant_live, 0x7fffffff, 0x7fffffff};
    out.assign(view.frames + 4096, 0.0);
    unsigned frozen = 0;
    for (unsigned b = 0; b < out.size() / 64; ++b) {
        opxy::SampleBlock block;
        block.output = audio;
        block.parameters = params;
        block.pitch = pitch;
        block.transport.bpm_x10 = 0;
        block.transport.ticks96 = 0;
        block.transport.playing = false;
        block.region.begin = begin;
        block.region.end = view.frames;
        block.region.level = 1u << 27;
        block.region.reverse = false;
        block.region.pitch_cents = 0;
        block.analysis = &analysis;
        block.settings = settings;
        block.output_channels = 1;
        block.track_transpose = transpose;
        block.drum_transpose = 0;
        vocaltune::render_sample(voice, block);
        if (voice.engine.frz_mode) ++frozen;
        for (unsigned i = 0; i < 64; ++i) out[b * 64 + i] = audio[i] / 2147483648.0;
    }
    return frozen;
}

// Kit 025f: the main caption carries a debug marker, so the freeze state
// word is read from the Shift row: state, note, feel.
std::string state_of(const opxy::DrumPanel& panel) {
    std::string r = panel.shifted[0];
    for (int k = 0; k < 2; ++k) { const size_t at = r.rfind(' '); if (at != std::string::npos) r.resize(at); }
    return r;
}

// GUI frames as the SDK runs them: paint the drum page (which posts the
// pad's settings), then the frame hook for the analysis. Stops when the
// main caption reads Frozen; returns the frames used (limit when never).
unsigned gui_frames_until_frozen(opxy::PadSettings value, const opxy::SampleRegion& reg, const opxy::i32* live,
                                 const opxy::SampleAnalysis& a, std::vector<opxy::u32>& storage,
                                 unsigned limit = 100000) {
    opxy::DrumPanel panel;
    for (unsigned n = 1; n <= limit; ++n) {
        std::memset(&panel, 0, sizeof panel);
        vocaltune::drum_panel(value, reg, live, panel);
        sdk_sample_analysis_gui(0, &a.sample, storage.data(), a.word_count);
        std::memset(&panel, 0, sizeof panel);
        vocaltune::drum_panel(value, reg, live, panel);
        if (state_of(panel) == "Frozen") return n;
    }
    return limit;
}

std::string caption(opxy::PadSettings value, const opxy::SampleRegion& reg, const opxy::i32* live) {
    opxy::DrumPanel panel;
    std::memset(&panel, 0, sizeof panel);
    vocaltune::drum_panel(value, reg, live, panel);
    return state_of(panel);
}

double diff_db(const std::vector<double>& a, const std::vector<double>& b) {
    double d = 0, s = 0;
    for (size_t i = 0; i < a.size(); ++i) { d += (a[i] - b[i]) * (a[i] - b[i]); s += a[i] * a[i]; }
    return s > 0 ? 10 * std::log10(d / s + 1e-30) : 0;
}
}  // namespace

int main() {
    // Encoding: every tune index survives with freeze on and off, and the
    // two layouts never collide.
    bool round = true;
    for (unsigned freeze = 0; freeze < 2; ++freeze)
        for (unsigned k = 0; k < 12; ++k) for (unsigned s = 0; s < 3; ++s) for (unsigned f = 0; f < 4; ++f)
        for (unsigned v = 0; v < 3; ++v) for (unsigned m = 0; m < 3; ++m) for (unsigned fo = 0; fo < 5; ++fo) {
            vocaltune::Tune t = {k, s, f, v, m, fo, freeze};
            const vocaltune::Tune d = vocaltune::decode(vocaltune::pack_tune(t));
            if (d.key != k || d.scale != s || d.feel != f || d.voices != v || d.mode != m || d.formant != fo ||
                d.freeze != freeze) round = false;
        }
    check("settings round trip with freeze on and off", round);
    const vocaltune::Tune def = vocaltune::decode(vocaltune::sample_defaults());
    check("defaults are Hard, oneshot, Live", def.feel == 3 && def.mode == vocaltune::kModeOneshot && def.freeze == 0);


    // Controls (kit 025d): one plain press of encoder 2 (knob 1) toggles
    // freeze; a plain encoder 4 press does nothing, its turns step the mode.
    opxy::PadSettings value = vocaltune::sample_defaults();
    opxy::DrumControl ev = {1, 0, true, false, false};
    vocaltune::drum_control(value, ev);
    vocaltune::Tune t = vocaltune::decode(value);
    check("K2 press goes frozen", t.freeze == 1 && t.mode == vocaltune::kModeOneshot);
    vocaltune::drum_control(value, ev);
    t = vocaltune::decode(value);
    check("K2 press again goes Live", t.freeze == 0 && t.mode == vocaltune::kModeOneshot);
    vocaltune::drum_control(value, ev);
    const opxy::PadSettings before_k4 = value;
    ev = {3, 0, true, false, false};
    vocaltune::drum_control(value, ev);
    check("kit 025e: plain K4 press toggles freeze too", vocaltune::decode(value).freeze == 0);
    vocaltune::drum_control(value, ev);
    check("plain K4 press again goes frozen", value == before_k4);
    ev = {3, 1, false, false, false};
    vocaltune::drum_control(value, ev);
    check("turn steps the mode", vocaltune::decode(value).mode == vocaltune::kModeLoop && vocaltune::decode(value).freeze == 1);
    ev = {3, -1, false, false, true};
    vocaltune::drum_control(value, ev);
    check("held turn steps the mode too", vocaltune::decode(value).mode == vocaltune::kModeOneshot && vocaltune::decode(value).freeze == 1);
    ev = {3, 0, true, true, false};
    vocaltune::drum_control(value, ev);
    check("Shift K4 press still steps formant", vocaltune::decode(value).formant == 1 && vocaltune::decode(value).freeze == 1);
    ev = {1, 1, false, false, false};
    const opxy::PadSettings before_turn = value;
    vocaltune::drum_control(value, ev);
    check("plain K2 turn is the stock start trim", value == before_turn);

    static opxy::i16 pcm[kFrames];
    sung(pcm, kFrames);
    opxy::SampleView view = {pcm, kFrames, kRate, 1};
    opxy::SampleRegion whole = {0, view.frames, 1u << 27, false, 0};
    opxy::i32 lv0[8] = {0x40000000, 0x40000000, 0x40000000, 0x40000000, 0x40000000, 0x40000000, 0x7fffffff, 0x7fffffff};

    // The pad to freeze: Medium, two harmonies, formant -3, oneshot. The
    // drum page posts it on paint.
    vocaltune::Tune pad = {10, 0, 2, 2, vocaltune::kModeOneshot, 4, 1};
    value = vocaltune::pack_tune(pad);
    sdk_sample_gui_frames = view.frames;
    caption(value, whole, lv0);
    check("paint posts the pad key", vocaltune::g_freeze_request.valid && vocaltune::g_freeze_request.key == vocaltune::freeze_key(pad));

    std::vector<opxy::u32> storage;
    opxy::SampleAnalysis analysis;
    check("analysis with freeze", analyze(view, storage, analysis));
    const opxy::u32 at = vocaltune::kHeader + storage[5];
    check("freeze area valid after prepare", storage[at] == vocaltune::kFreezeMagic && storage[at + 2] == vocaltune::kFreezeValid &&
          storage[at + 1] == vocaltune::freeze_key(pad));
    check("analysis fits 2 MiB", vocaltune::analysis_words(view) * 4u <= 2097152u);

    std::vector<double> live, frozen;
    vocaltune::Tune live_pad = pad;
    live_pad.freeze = 0;
    const unsigned nl = play(view, analysis, vocaltune::pack_tune(live_pad), live);
    const unsigned nf = play(view, analysis, value, frozen);
    const double d = diff_db(live, frozen);
    std::printf("frozen blocks %u of %u, live blocks frozen %u, frozen vs live %.1f dB\n", nf, unsigned(frozen.size() / 64), nl, d);
    check("live pad never plays frozen", nl == 0);
    check("frozen pad plays frozen", nf > frozen.size() / 64 / 2);
    check("frozen matches live", d < -60.0);
    check("caption Frozen after prepare", caption(value, whole, lv0) == "Frozen");

    // Re-freeze (kit 025d): change the formant. The caption shows Frz, audio
    // plays live until the GUI frames finish the new render, then Frozen.
    vocaltune::Tune pad2 = pad;
    pad2.formant = 0;
    std::vector<double> a, b, l2;
    opxy::PadSettings v2 = value;
    opxy::DrumControl sh = {3, 0, true, true, false};
    for (int i = 0; i < 6; ++i) vocaltune::drum_control(v2, sh);  // five presets wrap, one more steps -3 to 0
    check("formant presses wrap to 0", vocaltune::decode(v2).formant == 0);
    const std::string c1 = caption(v2, whole, lv0);
    std::printf("after change: [%s]\n", c1.c_str());
    check("caption Frz after a change", c1.compare(0, 4, "Frz ") == 0);
    const unsigned n1 = play(view, analysis, v2, a);
    check("changed settings play live before the render", n1 == 0);
    const unsigned frames1 = gui_frames_until_frozen(v2, whole, lv0, analysis, storage);
    std::printf("re-render: %u GUI frames\n", frames1);
    check("GUI frames re-render", frames1 < 100000 && storage[at + 2] == vocaltune::kFreezeValid &&
          storage[at + 1] == vocaltune::freeze_key(pad2));
    check("caption Frozen after the render", caption(v2, whole, lv0) == "Frozen");
    const unsigned n2 = play(view, analysis, v2, b);
    pad2.freeze = 0;
    play(view, analysis, vocaltune::pack_tune(pad2), l2);
    const double d2 = diff_db(l2, b);
    std::printf("re-freeze: before render frozen %u, after %u, vs live %.1f dB\n", n1, n2, d2);
    check("re-freeze plays frozen", n2 > b.size() / 64 / 2);
    check("re-frozen matches live", d2 < -60.0);
    const unsigned blocks0 = vocaltune::g_gui_blocks;
    gui_frames_until_frozen(v2, whole, lv0, analysis, storage, 10);
    check("an unchanged pad renders nothing", vocaltune::g_gui_blocks == blocks0);
    sdk_sample_gui_frames = 0;

    // Kit 025 per key: two samples assigned to pads with different settings
    // each prepare with their own pad, not the last one touched.
    {
        static opxy::i16 pcm_b[kFrames - 4410];
        sung(pcm_b, kFrames - 4410);
        opxy::SampleView vb = {pcm_b, kFrames - 4410, kRate, 1};
        vocaltune::Tune pa = {2, 1, 2, 1, vocaltune::kModeOneshot, 1, 1};
        vocaltune::Tune pb = {7, 0, 3, 2, vocaltune::kModeOneshot, 4, 1};
        opxy::SampleAssignment as = {};
        as.frames = kFrames; as.rate = kRate; as.replacing = true; as.previous = vocaltune::pack_tune(pa);
        vocaltune::sample_assign(as);
        as.frames = vb.frames; as.previous = vocaltune::pack_tune(pb);
        vocaltune::sample_assign(as);
        std::vector<opxy::u32> sa, sb;
        opxy::SampleAnalysis aa, ab;
        check("key A prepares", analyze(view, sa, aa));
        check("key B prepares", analyze(vb, sb, ab));
        const opxy::u32 ha = vocaltune::kHeader + sa[5], hb = vocaltune::kHeader + sb[5];
        check("key A frozen with pad A", sa[ha + 1] == vocaltune::freeze_key(pa) && sa[ha + 2] == vocaltune::kFreezeValid);
        check("key B frozen with pad B", sb[hb + 1] == vocaltune::freeze_key(pb) && sb[hb + 2] == vocaltune::kFreezeValid);
        std::vector<double> fa, fb;
        check("key A plays frozen", play(view, aa, vocaltune::pack_tune(pa), fa) > fa.size() / 128);
        check("key B plays frozen", play(vb, ab, vocaltune::pack_tune(pb), fb) > fb.size() / 128);

        // The render covers the whole sample, so any start trim plays it at
        // once.
        vocaltune::Tune pc = pa;
        std::vector<double> c2, cl, l2b;
        const opxy::u32 trim = 22050;
        const unsigned m2 = play(view, aa, vocaltune::pack_tune(pc), c2, trim);
        vocaltune::Tune pcl = pc; pcl.freeze = 0;
        play(view, aa, vocaltune::pack_tune(pcl), cl, trim);
        double dd = 0, ds = 0;
        for (size_t i = 256; i + trim < fa.size() && i < c2.size(); ++i) {
            const double x = fa[i + trim], y = c2[i];
            dd += (x - y) * (x - y); ds += x * x;
        }
        const double dt = ds > 0 ? 10 * std::log10(dd / ds + 1e-30) : 0;
        std::printf("trimmed start: %u frozen, vs the untrimmed render %.1f dB, vs a live trimmed start %.1f dB\n", m2, dt,
                    diff_db(cl, c2));
        check("trimmed start plays frozen at once", m2 > c2.size() / 128);
        check("trimmed frozen reads the render from the trim", dt < -60.0);

        // Kit 025d: the live formant knob is part of the freeze, so frozen
        // sounds like live: the old render plays live until the GUI frames
        // render again with the knob, then it plays frozen and matches.
        const opxy::i32 knob = 0x40000000 - 0x08000000;  // about -1.5 semitones
        opxy::SampleRegion reg = {trim, view.frames, 1u << 27, false, 0};
        opxy::i32 lv[8] = {0x40000000, 0x40000000, 0x40000000, 0x40000000, 0x40000000, knob, 0x7fffffff, 0x7fffffff};
        const unsigned k2 = play(view, aa, vocaltune::pack_tune(pc), l2b, 0, 0, knob);
        check("a moved formant knob plays live before the render", k2 == 0);
        sdk_sample_gui_frames = view.frames;
        check("caption Frz for a moved knob", caption(vocaltune::pack_tune(pc), reg, lv).compare(0, 4, "Frz ") == 0);
        const unsigned kf = gui_frames_until_frozen(vocaltune::pack_tune(pc), reg, lv, aa, sa);
        std::vector<double> kz, kl;
        const unsigned k3 = play(view, aa, vocaltune::pack_tune(pc), kz, 0, 0, knob);
        play(view, aa, vocaltune::pack_tune(pcl), kl, 0, 0, knob);
        std::printf("formant knob: %u GUI frames, frozen %u, vs live %.1f dB\n", kf, k3, diff_db(kl, kz));
        check("formant knob re-render plays frozen and matches live", kf < 100000 && k3 > kz.size() / 128 && diff_db(kl, kz) < -60.0);

        // A transpose plays live (formant-correct), the render stays valid.
        std::vector<double> tr, trl;
        const unsigned nt = play(view, aa, vocaltune::pack_tune(pc), tr, trim, 7, knob);
        play(view, aa, vocaltune::pack_tune(pcl), trl, trim, 7, knob);
        check("transposed key plays live", nt <= 64 + trim / 64 + 1 && diff_db(trl, tr) < -60.0);
        check("render kept after a transposed note", sa[ha + 2] == vocaltune::kFreezeValid);

        // Captions: the main (no Shift) state and the Shift rows.
        opxy::DrumPanel panel;
        std::memset(&panel, 0, sizeof panel);
        vocaltune::drum_panel(vocaltune::pack_tune(pc), reg, lv, panel);
        std::printf("caption: main [%s] shift [%s] [%s]\n", panel.main, panel.shifted[0], panel.shifted[1]);
        check("caption Frozen when frozen", std::strcmp(panel.main, "Frozen") == 0 &&
              std::strncmp(panel.shifted[0], "Frozen ", 7) == 0);
        check("caption Live when off", caption(vocaltune::pack_tune(pcl), reg, lv) == "Live");
        sdk_sample_gui_frames = 12345;
        check("caption Frz 0% for an unprepared sample", caption(vocaltune::pack_tune(pc), reg, lv) == "Frz 0%");
        for (int i = 0; i < 700; ++i) caption(vocaltune::pack_tune(pc), reg, lv);
        check("caption Error when nothing moves", caption(vocaltune::pack_tune(pc), reg, lv) == "Error");
        sdk_sample_gui_frames = view.frames;
        check("Error clears", caption(vocaltune::pack_tune(pc), reg, lv) == "Frozen");
        bool short_caps = std::strlen(panel.main) <= 8;
        for (unsigned r = 0; r < 2; ++r) if (std::strlen(panel.shifted[r]) > 15) short_caps = false;
        vocaltune::Tune wide = {1, 2, 2, 2, vocaltune::kModeOneshot, 1, 1};
        std::memset(&panel, 0, sizeof panel);
        vocaltune::drum_panel(vocaltune::pack_tune(wide), reg, lv, panel);
        if (std::strlen(panel.main) > 8) short_caps = false;
        for (unsigned r = 0; r < 2; ++r) if (std::strlen(panel.shifted[r]) > 15) short_caps = false;
        std::printf("widest caption: main [%s] shift [%s] [%s]\n", panel.main, panel.shifted[0], panel.shifted[1]);
        check("main caption at most 8 and Shift rows at most 15 characters", short_caps);
        sdk_sample_gui_frames = 0;
    }

    // Kit 025d device pattern: a 3 s sample prepared at the defaults (freeze
    // off), the pad made heavy, one plain K2 press and no note: GUI frames
    // alone go Frz NN% to Frozen, and the next note plays the render.
    {
        static opxy::i16 pcm3[3 * 44100];
        sung(pcm3, 3 * 44100);
        opxy::SampleView v3 = {pcm3, 3 * 44100, kRate, 1};
        opxy::SampleAssignment as3 = {};
        as3.frames = v3.frames; as3.rate = kRate; as3.replacing = false;
        opxy::PadSettings pv = vocaltune::sample_assign(as3);
        std::vector<opxy::u32> s3;
        opxy::SampleAnalysis a3;
        check("short sample prepares", analyze(v3, s3, a3));
        sdk_sample_gui_frames = v3.frames;
        const opxy::u32 tb = 22050, te = v3.frames - 22050;
        opxy::SampleRegion reg = {tb, te, 1u << 27, false, 0};
        opxy::i32 lv[8] = {0x40000000, 0x40000000, 0x40000000, 0x40000000, 0x40000000, 0x40000000, 0x7fffffff, 0x7fffffff};
        check("short: Live by default", caption(pv, reg, lv) == "Live");
        opxy::DrumControl kf = {2, 0, true, true, false};  // Shift K3 press: a harmony
        vocaltune::drum_control(pv, kf);
        opxy::DrumControl k2 = {3, 0, true, false, false};  // kit 025e: the plain K4 press
        vocaltune::drum_control(pv, k2);
        const std::string c0 = caption(pv, reg, lv);
        std::printf("short: K4 press: [%s]\n", c0.c_str());
        check("short: K4 press shows Frz at once", c0.compare(0, 4, "Frz ") == 0);
        const unsigned fr = gui_frames_until_frozen(pv, reg, lv, a3, s3);
        std::printf("short: Frozen after %u GUI frames, no note\n", fr);
        check("short: GUI frames alone reach Frozen", fr < 1000);
        std::vector<double> fz, lz;
        vocaltune::Tune tl = vocaltune::decode(pv);
        tl.freeze = 0;
        const unsigned nz = play(v3, a3, pv, fz, 0);
        play(v3, a3, vocaltune::pack_tune(tl), lz, 0);
        std::printf("short frozen blocks %u, vs live %.1f dB\n", nz, diff_db(lz, fz));
        check("short: first note plays the render", nz > fz.size() / 128);
        check("short: render matches live", diff_db(lz, fz) < -60.0);
        vocaltune::drum_control(pv, k2);
        check("short: K4 again goes Live", caption(pv, reg, lv) == "Live" && play(v3, a3, pv, fz, tb) == 0);
        sdk_sample_gui_frames = 0;
    }

    // Budget: with little room left the freeze is dropped but the pitch
    // words (tuning) are still asked for.
    {
        sdk_sample_analysis_room_bytes = 200000u;
        const opxy::u32 w = vocaltune::analysis_words(view);
        check("no room: pitch words only", w == vocaltune::pitch_words(view));
        sdk_sample_analysis_room_bytes = 2097152u;
        check("room: freeze asked", vocaltune::analysis_words(view) > vocaltune::pitch_words(view));
        // Recorded-vocal scale: 5 s samples, 2 MiB shared. Count how many freeze.
        static opxy::i16 five[5 * 44100];
        opxy::SampleView v5 = {five, 5 * 44100, kRate, 1};
        opxy::u32 room = 2097152u, frozen_keys = 0, keys = 0;
        for (; keys < 8; ++keys) {
            sdk_sample_analysis_room_bytes = room;
            const opxy::u32 w5 = vocaltune::analysis_words(v5);
            if (w5 * 4u > room) break;
            if (w5 > vocaltune::pitch_words(v5)) ++frozen_keys;
            room -= w5 * 4u;
        }
        std::printf("budget: 8 keys of 5 s mono 44.1 kHz: %u frozen, %u tuned (pitch only %u bytes each)\n",
                    frozen_keys, keys, vocaltune::pitch_words(v5) * 4u);
        check("every 5 s key keeps tuning", keys == 8);
        check("several 5 s keys freeze", frozen_keys >= 4);
        sdk_sample_analysis_room_bytes = 0xffffffffu;
    }

    if (failures) { std::printf("%d freeze checks failed\n", failures); return 1; }
    std::puts("vocal freeze ok");
    return 0;
}

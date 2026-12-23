// Host checks for Vocal Tune. Synthesizes a vowel, proves pitch snap and
// formant shift, and writes before/after files under renders/.
#include "../sample.cpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

static const unsigned kRate = 44100;
static const unsigned kFrames = 44100;
static const double kPi = 3.141592653589793;

static void neutral_params(opxy::i32 p[8]) {
    for (unsigned i = 0; i < 8; ++i) p[i] = 0x40000000;
    p[6] = 0x7fffffff;
    p[7] = 0x7fffffff;
}

static void synth_vowel(opxy::i16* dst, unsigned frames, double f0, double formant, double sweep) {
    double y1 = 0, y2 = 0;
    double r = 0.975;
    double w = 2 * kPi * formant / kRate;
    double c1 = 2 * r * std::cos(w);
    double c2 = r * r;
    double phase = 0;
    for (unsigned i = 0; i < frames; ++i) {
        double freq = f0 + sweep * (double(i) / frames);
        phase += freq / kRate;
        double x = 0;
        if (phase >= 1) {
            phase -= 1;
            x = 0.85;
        }
        double y = x + c1 * y1 - c2 * y2;
        y2 = y1;
        y1 = y;
        if (y > 1) y = 1;
        if (y < -1) y = -1;
        dst[i] = opxy::i16(y * 16000);
    }
}

static bool analyze(const opxy::SampleView& view, opxy::u32* storage, opxy::u32 words) {
    vocaltune::Preparation job;
    if (vocaltune::pitch_words(view) == 0 || vocaltune::pitch_words(view) > words) return false;
    if (!vocaltune::prepare_begin(job, view, storage, words)) return false;
    opxy::u32 cursor = 0;
    opxy::PrepareStatus status = opxy::PrepareStatus::prepare_running;
    for (int guard = 0; guard < 100000 && status == opxy::PrepareStatus::prepare_running; ++guard)
        status = vocaltune::prepare_step(job, 1000, cursor);
    opxy::SampleAnalysis out;
    return status == opxy::PrepareStatus::prepare_done && vocaltune::prepared(job, out);
}

static opxy::PadSettings tune_pad(int key, int scale, double amount, double formant_norm) {
    int amount_step = int(amount * 15.0 + 0.5);
    int formant = int(formant_norm * 24.0 + 0.5);
    if (amount_step < 0) amount_step = 0;
    if (amount_step > 15) amount_step = 15;
    if (formant < 0) formant = 0;
    if (formant > 24) formant = 24;
    return vocaltune::pack_pad(unsigned(key), unsigned(scale), unsigned(amount_step), unsigned(formant));
}

static const opxy::i32* g_live = 0;

static void render_take(vocaltune::Voice& voice, const opxy::SampleView& view, const opxy::u32* storage,
                        opxy::PadSettings settings, opxy::i32* audio, unsigned frames, opxy::i32 pitch_cents) {
    vocaltune::start(voice);
    opxy::u32 dummy_pitch[64];
    for (unsigned i = 0; i < 64; ++i) dummy_pitch[i] = 0;
    opxy::SampleAnalysis analysis;
    analysis.sample = view;
    analysis.words = storage;
    analysis.word_count = vocaltune::kHeader + storage[5];
    analysis.info = storage[5];
    unsigned blocks = frames / 64;
    for (unsigned b = 0; b < blocks; ++b) {
        opxy::SampleBlock block;
        opxy::i32 params[8];
        neutral_params(params);
        if (g_live) for (unsigned i = 0; i < 8; ++i) params[i] = g_live[i];
        block.output = audio + b * 64;
        block.parameters = params;
        block.pitch = dummy_pitch;
        block.transport.bpm_x10 = 0;
        block.transport.ticks96 = 0;
        block.transport.playing = false;
        block.region.begin = 0;
        block.region.end = view.frames;
        block.region.level = 1u << 27;
        block.region.reverse = false;
        block.region.pitch_cents = pitch_cents;
        block.analysis = storage[0] == vocaltune::kMagic ? &analysis : 0;
        block.settings = settings;
        block.output_channels = 1;
        block.track_transpose = 0;
        block.drum_transpose = 0;
        vocaltune::render_sample(voice, block);
    }
}

static double measure_hz(const opxy::i32* audio, unsigned frames) {
    const unsigned start = frames / 5;
    const unsigned n = frames - start;
    const int min_lag = int(kRate / 500);
    const int max_lag = int(kRate / 70);
    double best = -1e300;
    int lag = min_lag;
    for (int L = min_lag; L <= max_lag; ++L) {
        double c = 0;
        unsigned limit = n - unsigned(L);
        for (unsigned i = 0; i < limit; i += 2)
            c += double(audio[start + i]) * double(audio[start + i + unsigned(L)]);
        if (c > best) { best = c; lag = L; }
    }
    double c0 = 0, c1 = 0, c2 = 0;
    unsigned limit = n - unsigned(lag + 1);
    for (unsigned i = 0; i < limit; i += 2) {
        c0 += double(audio[start + i]) * double(audio[start + i + unsigned(lag - 1)]);
        c1 += double(audio[start + i]) * double(audio[start + i + unsigned(lag)]);
        c2 += double(audio[start + i]) * double(audio[start + i + unsigned(lag + 1)]);
    }
    double denom = 2 * (c0 - 2 * c1 + c2);
    double delta = denom != 0 ? (c0 - c2) / denom : 0;
    if (delta > 0.5) delta = 0.5;
    if (delta < -0.5) delta = -0.5;
    return double(kRate) / (double(lag) + delta);
}

static double goertzel(const opxy::i32* audio, unsigned frames, double freq) {
    const unsigned start = frames / 5;
    const unsigned n = frames - start;
    double coeff = 2 * std::cos(2 * kPi * freq / kRate);
    double s1 = 0, s2 = 0;
    for (unsigned i = 0; i < n; i += 2) {
        double s0 = double(audio[start + i]) + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return s1 * s1 + s2 * s2 - coeff * s1 * s2;
}

// Full-rate tone energy. `goertzel` steps two samples and is what the
// formant check was tuned against; these harmony tones need the real Hertz.
static double tone_energy(const opxy::i32* audio, unsigned frames, double freq) {
    const unsigned start = frames / 5;
    const unsigned n = frames - start;
    double coeff = 2 * std::cos(2 * kPi * freq / kRate);
    double s1 = 0, s2 = 0;
    for (unsigned i = 0; i < n; ++i) {
        double s0 = double(audio[start + i]) + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return s1 * s1 + s2 * s2 - coeff * s1 * s2;
}

static double band_energy(const opxy::i32* audio, unsigned frames, double center) {
    double sum = 0;
    for (int delta = -80; delta <= 80; delta += 10) sum += goertzel(audio, frames, center + delta);
    return sum;
}

static void proof_path(char* out, int cap, const char* name) {
    std::snprintf(out, cap, "%s", __FILE__);
    int slashes = 0;
    for (int i = int(std::strlen(out)) - 1; i >= 0; --i) {
        if (out[i] != '/') continue;
        if (++slashes == 4) {
            std::snprintf(out + i + 1, cap - (i + 1), "renders/%s", name);
            return;
        }
    }
    std::snprintf(out, cap, "/tmp/%s", name);
}

static void write_wav(const char* path, const opxy::i32* audio, unsigned frames) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return;
    unsigned data_bytes = frames * 2;
    unsigned riff = 36 + data_bytes;
    unsigned short ch = 1, bits = 16;
    unsigned rate = kRate, byte_rate = kRate * 2, block = 2;
    std::fwrite("RIFF", 1, 4, f);
    std::fwrite(&riff, 4, 1, f);
    std::fwrite("WAVEfmt ", 1, 8, f);
    unsigned fmt = 16;
    unsigned short pcm = 1;
    std::fwrite(&fmt, 4, 1, f);
    std::fwrite(&pcm, 2, 1, f);
    std::fwrite(&ch, 2, 1, f);
    std::fwrite(&rate, 4, 1, f);
    std::fwrite(&byte_rate, 4, 1, f);
    std::fwrite(&block, 2, 1, f);
    std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f);
    std::fwrite(&data_bytes, 4, 1, f);
    for (unsigned i = 0; i < frames; ++i) {
        int s = audio[i] >> 14;
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        short v = short(s);
        std::fwrite(&v, 2, 1, f);
    }
    std::fclose(f);
}

static bool near_hz(double got, double want, double tol, const char* name) {
    double err = std::fabs(got - want) / want;
    if (err > tol) {
        std::printf("FAIL %s: %.2f Hz, wanted %.2f Hz\n", name, got, want);
        return false;
    }
    std::printf("ok %s: %.2f Hz (target %.2f)\n", name, got, want);
    return true;
}

// 1 dB is a ratio of about 1.122. Unity playback should sit inside that of
// the same PCM written with the engine's sample shift (14 bits).
static bool within_db(double ratio, double db, const char* name) {
    double limit = std::pow(10.0, db / 20.0);
    if (!(ratio > 1.0 / limit && ratio < limit)) {
        std::printf("FAIL %s: ratio %.4f, limit %.2f dB\n", name, ratio, db);
        return false;
    }
    std::printf("ok %s: ratio %.4f\n", name, ratio);
    return true;
}

static void level_vs_pcm(const opxy::i32* audio, const opxy::i16* pcm, unsigned begin, unsigned count,
                         double& ratio_rms, double& ratio_peak) {
    double as = 0, rs = 0;
    opxy::i32 ap = 0, rp = 0;
    for (unsigned i = 0; i < count; ++i) {
        opxy::i32 y = audio[begin + i];
        opxy::i32 x = opxy::i32(pcm[begin + i]) << 14;
        as += double(y) * double(y);
        rs += double(x) * double(x);
        opxy::i32 ay = y < 0 ? -y : y;
        opxy::i32 ax = x < 0 ? -x : x;
        if (ay > ap) ap = ay;
        if (ax > rp) rp = ax;
    }
    ratio_rms = std::sqrt(as / (rs + 1.0));
    ratio_peak = double(ap) / (double(rp) + 1.0);
}

static double corr_span(const opxy::i32* audio, const opxy::i16* pcm, int pcm_index, unsigned begin, unsigned count,
                        int pcm_step) {
    double dot = 0, a = 0, b = 0;
    for (unsigned i = 0; i < count; ++i) {
        int src = pcm_index + int(i) * pcm_step;
        double x = src >= 0 ? double(opxy::i32(pcm[src]) << 14) : 0;
        double y = double(audio[begin + i]);
        dot += y * x;
        a += y * y;
        b += x * x;
    }
    return dot / (std::sqrt(a * b) + 1.0);
}

static opxy::i32 peak_delta(const opxy::i32* audio, unsigned begin, unsigned count) {
    opxy::i32 peak = 0;
    if (count < 2) return 0;
    for (unsigned i = 1; i < count; ++i) {
        opxy::i32 d = audio[begin + i] - audio[begin + i - 1];
        if (d < 0) d = -d;
        if (d > peak) peak = d;
    }
    return peak;
}

static double hz_from_cents(double midi_cents) {
    return 440.0 * std::pow(2.0, (midi_cents - 6900.0) / 1200.0);
}

struct Play {
    opxy::u32 begin;
    opxy::u32 end;
    bool reverse;
    opxy::PadSettings settings;
    bool restart;
};

static void play_block(vocaltune::Voice& voice, const opxy::SampleView& view, const opxy::u32* storage,
                       opxy::i32* out, const Play& play) {
    if (play.restart) vocaltune::start(voice);
    opxy::u32 dummy_pitch[64];
    for (unsigned i = 0; i < 64; ++i) dummy_pitch[i] = 0;
    opxy::SampleAnalysis analysis;
    analysis.sample = view;
    analysis.words = storage;
    analysis.word_count = vocaltune::kHeader + storage[5];
    analysis.info = storage[5];
    opxy::SampleBlock block;
    opxy::i32 params[8];
    neutral_params(params);
    if (g_live) for (unsigned i = 0; i < 8; ++i) params[i] = g_live[i];
    block.output = out;
    block.parameters = params;
    block.pitch = dummy_pitch;
    block.transport.bpm_x10 = 0;
    block.transport.ticks96 = 0;
    block.transport.playing = false;
    block.region.begin = play.begin;
    block.region.end = play.end;
    block.region.level = 1u << 27;
    block.region.reverse = play.reverse;
    block.region.pitch_cents = 0;
    block.analysis = storage[0] == vocaltune::kMagic ? &analysis : 0;
    block.settings = play.settings;
    block.output_channels = 1;
    block.track_transpose = 0;
    block.drum_transpose = 0;
    vocaltune::render_sample(voice, block);
}

static double rms_span(const opxy::i32* audio, unsigned begin, unsigned count) {
    double s = 0;
    for (unsigned i = 0; i < count; ++i) {
        double y = double(audio[begin + i]);
        s += y * y;
    }
    return std::sqrt(s / double(count));
}

static opxy::u32 track_sum(const opxy::u32* storage) {
    opxy::u32 n = vocaltune::kHeader + storage[5];
    opxy::u32 sum = 2166136261u;
    for (opxy::u32 i = 0; i < n; ++i) sum = sum * 16777619u + storage[i];
    return sum;
}

static double reference_ns() {
    static opxy::i32 table[256], output[64];
    for (int i = 0; i < 256; ++i) table[i] = (i < 128 ? i : 255 - i) * 16777216 - 1073741824;
    opxy::u32 phase = 0;
    opxy::i32 low = 0;
    volatile opxy::i32 sink = 0;
    double best = 1e300;
    for (int run = 0; run < 5; ++run) {
        auto begin = std::chrono::steady_clock::now();
        for (int block = 0; block < 4000; ++block) {
            for (int i = 0; i < 64; ++i) {
                phase += 42852281u;
                low += (table[phase >> 24] - low) >> 4;
                output[i] = low;
            }
            sink = sink + output[block & 63];
        }
        double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
        if (ns < best) best = ns;
    }
    return best / 4000.0;
}

static double machine_ns(vocaltune::Voice& voice, const opxy::SampleView& view, const opxy::u32* storage,
                         unsigned amount) {
    opxy::i32 params[8] = {0x40000000, 0x40000000, 0x40000000, 0x40000000,
                           0x40000000, 0x40000000, 0x7fffffff, 0x7fffffff};
    opxy::i32 block_out[64];
    opxy::u32 dummy_pitch[64];
    for (unsigned i = 0; i < 64; ++i) dummy_pitch[i] = 0;
    opxy::SampleAnalysis analysis;
    analysis.sample = view;
    analysis.words = storage;
    analysis.word_count = vocaltune::kHeader + storage[5];
    analysis.info = storage[5];
    volatile opxy::i32 sink = 0;
    double best = 1e300;
    for (int run = 0; run < 5; ++run) {
        vocaltune::start(voice);
        auto begin = std::chrono::steady_clock::now();
        for (int b = 0; b < 400; ++b) {
            opxy::SampleBlock block;
            block.output = block_out;
            block.parameters = params;
            block.pitch = dummy_pitch;
            block.transport.bpm_x10 = 1200;
            block.transport.ticks96 = opxy::u32(b);
            block.transport.playing = true;
            block.region.begin = 0;
            block.region.end = view.frames;
            block.region.level = 1u << 27;
            block.region.reverse = false;
            block.region.pitch_cents = 0;
            block.analysis = &analysis;
            block.settings = vocaltune::pack_pad(0, 0, amount, 24);
            block.output_channels = 1;
            block.track_transpose = 0;
            block.drum_transpose = 0;
            vocaltune::render_sample(voice, block);
            sink = sink + block_out[b & 63];
        }
        double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
        if (ns < best) best = ns;
    }
    return best / 400.0;
}

// Cover every possible grain weight, the PCM limits and both sides of a tie.
static bool check_grain_rounding() {
    for (int w = 1; w <= 2800; ++w) {
        for (int sample : {-32768, -32767, -1, 0, 1, 32766, 32767}) {
            for (int offset : {0, w / 2 - 1, w / 2, w / 2 + 1, w - 1}) {
                const int sum = sample * w + offset;
                if (sum < -32768 * w || sum > 32767 * w) continue;
                const int expected = sum < 0 ? -((-sum + w / 2) / w) : (sum + w / 2) / w;
                if (vocaltune::normalize_grains(sum, opxy::u32(w)) != expected) return false;
            }
        }
    }
    return true;
}

int main() {
    bool ok = check_grain_rounding();
    if (!ok) std::printf("FAIL grain rounding\n");
    int transition_delta = 0;
    int splice_delta = 0;
    double reverse_corr_report = 0;
    double reverse_rms_report = 0;
    opxy::u32 a4 = opxy::u32(std::lround(44100.0 / 440.0 * 256.0));
    opxy::i32 midi = vocaltune::period_to_midi_cents(a4, 44100);
    std::printf("A4 midi cents %d (period q8 %u)\n", midi, a4);
    if (std::abs(midi - 6900) > 8) {
        std::printf("FAIL pitch math\n");
        ok = false;
    }
    opxy::u32 p190 = opxy::u32(std::lround(44100.0 / 190.0 * 256.0));
    opxy::i32 m190 = vocaltune::period_to_midi_cents(p190, 44100);
    opxy::i32 snap = vocaltune::snap_cents(m190, 0, 0, 600);
    std::printf("190 Hz midi %d snap %+d cents\n", m190, snap);
    if (snap < 30 || snap > 80) {
        std::printf("FAIL snap of 190 Hz onto C major\n");
        ok = false;
    }
    opxy::u32 halved = vocaltune::scale_period_q8(a4, 1200);
    if (halved < a4 / 2 - 40 || halved > a4 / 2 + 40) {
        std::printf("FAIL octave ratio %u -> %u\n", a4, halved);
        ok = false;
    }

    opxy::SampleAssignment recorded = {};
    recorded.recorded = true;
    recorded.frames = 1000;
    recorded.rate = 44100;
    char name[4] = {'a', 'b', 'c', 'd'};
    recorded.filename = name;
    recorded.filename_bytes = 4;
    const opxy::PadSettings defaults = vocaltune::sample_defaults();
    {
        const vocaltune::Tune d = vocaltune::decode(defaults);
        if (d.key || d.scale || d.feel != 3 || d.voices || d.mode != 1 || d.formant) {
            std::printf("FAIL default fields\n");
            ok = false;
        }
    }
    // Kit 025b: the defaults are a Live word (freeze off until K2).
    if (vocaltune::decode(defaults).freeze != 0 || vocaltune::pack_tune(vocaltune::decode(defaults)) != defaults) {
        std::printf("FAIL defaults\n");
        ok = false;
    }
    if (vocaltune::sample_assign(recorded) != defaults) {
        std::printf("FAIL recorded assign\n");
        ok = false;
    }
    recorded.recorded = false;
    if (vocaltune::sample_assign(recorded) != defaults) {
        std::printf("FAIL file assign\n");
        ok = false;
    }
    recorded.replacing = true;
    recorded.previous = 9;
    recorded.recorded = true;
    if (vocaltune::sample_assign(recorded) != 9) {
        std::printf("FAIL replace keeps settings\n");
        ok = false;
    }
    {
        // Kit 006 drum page map.
        opxy::PadSettings pad = defaults;
        opxy::DrumControl ev = {};
        auto send = [&](unsigned knob, bool shifted, bool pressed, int dir) {
            opxy::DrumControl e2 = {};
            e2.knob = knob; e2.shifted = shifted; e2.pressed = pressed; e2.direction = dir;
            vocaltune::drum_control(pad, e2);
            return vocaltune::decode(pad);
        };
        (void)ev;
        vocaltune::Tune t = send(1, true, false, 1);
        if (t.key != 1) { std::printf("FAIL shift K2 turn key\n"); ok = false; }
        t = send(1, true, false, -1); t = send(1, true, false, -1);
        if (t.key != 11) { std::printf("FAIL key wrap\n"); ok = false; }
        static const unsigned kFeelCycle[4] = {0, 1, 2, 3};
        for (unsigned i = 0; i < 4; ++i) {
            t = send(1, true, true, 0);
            if (t.feel != kFeelCycle[i]) { std::printf("FAIL strength press %u -> %u\n", i, t.feel); ok = false; }
        }
        t = send(2, true, false, 1);
        if (t.scale != 1) { std::printf("FAIL scale turn to minor\n"); ok = false; }
        t = send(2, true, false, 1);
        if (t.scale != 2) { std::printf("FAIL scale turn to chromatic\n"); ok = false; }
        t = send(2, true, false, 1);
        if (t.scale != 0) { std::printf("FAIL scale wraps to major\n"); ok = false; }
        for (unsigned i = 1; i <= 3; ++i) {
            t = send(2, true, true, 0);
            if (t.voices != i % 3) { std::printf("FAIL harmony press %u\n", i); ok = false; }
        }
        for (unsigned i = 1; i <= 5; ++i) {
            t = send(3, true, true, 0);
            if (t.formant != i % 5) { std::printf("FAIL formant preset press %u\n", i); ok = false; }
        }
        t = send(3, true, false, 1);
        if (t.formant != 0 || t.mode != 1) { std::printf("FAIL shift K4 turn must stay stock volume\n"); ok = false; }
        // Kit 025e: plain K2 and plain K4 presses both toggle freeze; K4
        // turns step the play mode.
        t = send(1, false, true, 0);
        if (t.mode != 1 || t.freeze != 1) { std::printf("FAIL K2 press to Frz\n"); ok = false; }
        t = send(3, false, true, 0);
        if (t.mode != 1 || t.freeze != 0) { std::printf("FAIL K4 press to Live\n"); ok = false; }
        t = send(3, false, true, 0);
        if (t.mode != 1 || t.freeze != 1) { std::printf("FAIL K4 press to Frz\n"); ok = false; }
        t = send(1, false, true, 0);
        if (t.mode != 1 || t.freeze != 0) { std::printf("FAIL K2 press to Live\n"); ok = false; }
        // Kit 025g: Shift K1 press toggles freeze; nothing else is bound there.
        { const auto before = t;
          t = send(0, true, true, 0);
          if (t.freeze != 1 || t.formant != before.formant || t.mode != before.mode || t.feel != before.feel)
              { std::printf("FAIL Shift K1 press to Frz\n"); ok = false; }
          t = send(0, true, true, 0);
          if (t.freeze != 0) { std::printf("FAIL Shift K1 press to Live\n"); ok = false; }
          t = send(0, true, false, 1);
          if (t.freeze != 0 || t.mode != before.mode) { std::printf("FAIL Shift K1 turn must do nothing\n"); ok = false; } }
        t = send(3, false, false, 1);
        if (t.mode != 2) { std::printf("FAIL K4 turn to loop\n"); ok = false; }
        t = send(3, false, false, 1);
        if (t.mode != 0) { std::printf("FAIL K4 turn to key\n"); ok = false; }
        t = send(3, false, false, 1);
        if (t.mode != 1) { std::printf("FAIL K4 turn to oneshot\n"); ok = false; }
        t = send(3, false, false, 1);
        if (t.mode != 2 || t.key != 11 || t.feel != 3) { std::printf("FAIL K4 turn keeps the rest\n"); ok = false; }
        // Every field round-trips through the 16-bit word.
        for (unsigned k = 0; k < 12; ++k) for (unsigned sc = 0; sc < 3; ++sc) for (unsigned f = 0; f < 4; ++f)
        for (unsigned v = 0; v < 3; ++v) for (unsigned m = 0; m < 3; ++m) for (unsigned fo = 0; fo < 5; ++fo) {
            vocaltune::Tune in = {k, sc, f, v, m, fo};
            vocaltune::Tune out = vocaltune::decode(vocaltune::pack_tune(in));
            if (out.key != k || out.scale != sc || out.feel != f || out.voices != v || out.mode != m || out.formant != fo) {
                std::printf("FAIL round trip\n"); ok = false;
            }
        }
        // Legacy words keep their key and feel and fold onto the three scales.
        vocaltune::Tune old = vocaltune::decode(vocaltune::pack_pad(4, 2, 9, 12));
        if (old.key != 4 || old.scale != 1 || old.feel != 3 || old.voices != 2 || old.mode != 1 || old.formant != 0) {
            std::printf("FAIL legacy decode\n"); ok = false;
        }
        if (vocaltune::decode(vocaltune::pack_pad(0, 6, 0, 24)).scale != 2 ||
            vocaltune::decode(vocaltune::pack_pad(0, 6, 0, 24)).formant != 2) {
            std::printf("FAIL legacy chromatic and formant\n"); ok = false;
        }
        opxy::DrumPanel panel = {};
        opxy::SampleRegion region = {};
        opxy::i32 live[8] = {0x40000000, 0x40000000, 0x40000000, 0x40000000,
                             0x40000000, 0x40000000, 0x7fffffff, 0x7fffffff};
        vocaltune::Tune cap = {9, 1, 2, 2, 2, 3};
        vocaltune::drum_panel(vocaltune::pack_tune(cap), region, live, panel);
        std::printf("captions [%s] [%s]\n", panel.shifted[0], panel.shifted[1]);
        if (std::strcmp(panel.shifted[0], "Live A Medium") != 0 || std::strcmp(panel.shifted[1], "Minor +2 F-6") != 0 ||
            !panel.repeat || panel.level != 0x7fffffffu) {
            std::printf("FAIL captions\n"); ok = false;
        }
        live[7] = 0x20000000;
        cap.mode = 0;
        vocaltune::drum_panel(vocaltune::pack_tune(cap), region, live, panel);
        if (panel.repeat || panel.level != 0x20000000u) { std::printf("FAIL panel volume and mode\n"); ok = false; }
        for (unsigned k = 0; k < 12; ++k) for (unsigned f = 0; f < 4; ++f) for (unsigned sc = 0; sc < 3; ++sc) {
            vocaltune::Tune w = {k, sc, f, 2, 0, 1};
            vocaltune::drum_panel(vocaltune::pack_tune(w), region, live, panel);
            if (std::strlen(panel.shifted[0]) > 15 || std::strlen(panel.shifted[1]) > 15) {
                std::printf("FAIL caption length\n"); ok = false;
            }
        }
    }
    static const unsigned kLegacy[5] = {0, 5, 10, 12, 15};
    for (unsigned i = 0; i < 5; ++i) {
        if (vocaltune::pad_voices(kLegacy[i]) != 0) {
            std::printf("FAIL legacy nibble %u grew a backing voice\n", kLegacy[i]);
            ok = false;
        }
    }
    if (vocaltune::pad_voices(11) || vocaltune::pad_voices(13) || vocaltune::pad_voices(14)) {
        std::printf("FAIL reserved nibble is not silent of harmony\n");
        ok = false;
    }
    if (vocaltune::harmony_interval(0, 0, 2) != 400 || vocaltune::harmony_interval(0, 0, 4) != 700) {
        std::printf("FAIL major 3rd/5th %d %d\n", vocaltune::harmony_interval(0, 0, 2),
                    vocaltune::harmony_interval(0, 0, 4));
        ok = false;
    }
    if (vocaltune::harmony_interval(0, 2, 2) != 300 || vocaltune::harmony_interval(1, 0, 2) != 300 ||
        vocaltune::harmony_interval(1, 0, 4) != 700) {
        std::printf("FAIL diatonic walk\n");
        ok = false;
    }
    if (vocaltune::harmony_interval(6, 0, 2) != 400 || vocaltune::harmony_interval(6, 0, 4) != 700) {
        std::printf("FAIL chromatic +4/+7\n");
        ok = false;
    }
    if (vocaltune::harmony_interval(7, 0, 2) != 400 || vocaltune::harmony_interval(7, 0, 4) != 800) {
        std::printf("FAIL whole tone walk\n");
        ok = false;
    }
    if (vocaltune::harmony_interval(3, 0, 2) != 400 || vocaltune::harmony_interval(3, 0, 4) != 900) {
        std::printf("FAIL major pentatonic walk\n");
        ok = false;
    }
    static opxy::i16 pcm[kFrames];
    static opxy::i32 audio[kFrames];
    static opxy::u32 storage[2048];
    synth_vowel(pcm, kFrames, 190, 800, 0);
    opxy::SampleView view = {pcm, kFrames, kRate, 1};
    if (!analyze(view, storage, 2048)) {
        std::printf("FAIL analysis\n");
        return 1;
    }
    unsigned voiced = 0;
    for (opxy::u32 i = 0; i < storage[5]; ++i) if (storage[8 + i] & (1u << 20)) ++voiced;
    std::printf("voiced hops %u / %u\n", voiced, storage[5]);
    if (voiced * 2 < storage[5]) {
        std::printf("FAIL most hops unvoiced\n");
        ok = false;
    }

    vocaltune::Voice voice;
    vocaltune::initialize(voice, view);
    render_take(voice, view, storage, tune_pad(0, 0, 0, 0.5), audio, kFrames, 0);
    double dry_hz = measure_hz(audio, kFrames);
    ok = near_hz(dry_hz, 190, 0.04, "open 190") && ok;
    char path[512];
    proof_path(path, 512, "before-190.wav");
    write_wav(path, audio, kFrames);

    render_take(voice, view, storage, tune_pad(0, 0, 1, 0.5), audio, kFrames, 0);
    double tuned_hz = measure_hz(audio, kFrames);
    ok = near_hz(tuned_hz, 195.9977, 0.06, "snap to G3") && ok;
    if (!(std::fabs(tuned_hz - 195.9977) < std::fabs(tuned_hz - 190))) {
        std::printf("FAIL corrected pitch is not closer to G3 than to the source\n");
        ok = false;
    }
    proof_path(path, 512, "after-g3.wav");
    write_wav(path, audio, kFrames);

    bool bounded = true;
    for (unsigned i = 0; i < kFrames; ++i)
        if (audio[i] > vocaltune::kPeak || audio[i] < -vocaltune::kPeak) bounded = false;
    if (!bounded) {
        std::printf("FAIL peak\n");
        ok = false;
    }

    render_take(voice, view, storage, tune_pad(0, 0, 0, 0.5), audio, kFrames, 0);
    double open_hz = measure_hz(audio, kFrames);
    ok = near_hz(open_hz, 190, 0.06, "amount 0 keeps 190") && ok;

    // The pitch track is already built. A new key or scale is another playback
    // of that same track: nothing here calls prepare again.
    const opxy::u32 track_before = track_sum(storage);
    render_take(voice, view, storage, tune_pad(0, 6, 1, 0.5), audio, kFrames, 0);
    double chroma_hz = measure_hz(audio, kFrames);
    ok = near_hz(chroma_hz, 184.997, 0.04, "chromatic from the same track") && ok;
    if (!(std::fabs(chroma_hz - 184.997) < std::fabs(chroma_hz - 195.9977))) {
        std::printf("FAIL chromatic snap stayed on G3\n");
        ok = false;
    }
    if (track_sum(storage) != track_before) {
        std::printf("FAIL playback rewrote the pitch track\n");
        ok = false;
    }

    vocaltune::start(voice);
    {
        opxy::u32 dummy_pitch[64];
        for (unsigned i = 0; i < 64; ++i) dummy_pitch[i] = 0;
        opxy::SampleAnalysis analysis;
        analysis.sample = view;
        analysis.words = storage;
        analysis.word_count = vocaltune::kHeader + storage[5];
        analysis.info = storage[5];
        const unsigned switch_at = (kRate / 2) / 64;
        const unsigned blocks = kFrames / 64;
        for (unsigned b = 0; b < blocks; ++b) {
            opxy::SampleBlock block;
            opxy::i32 params[8] = {0x40000000, 0x40000000, 0x40000000, 0x40000000,
                               0x40000000, 0x40000000, 0x7fffffff, 0x7fffffff};
            block.output = audio + b * 64;
            block.parameters = params;
            block.pitch = dummy_pitch;
            block.transport.bpm_x10 = 0;
            block.transport.ticks96 = 0;
            block.transport.playing = false;
            block.region.begin = 0;
            block.region.end = view.frames;
            block.region.level = 1u << 27;
            block.region.reverse = false;
            block.region.pitch_cents = 0;
            block.analysis = &analysis;
            block.settings = b < switch_at ? tune_pad(0, 0, 1, 0.5) : tune_pad(0, 6, 1, 0.5);
            block.output_channels = 1;
            block.track_transpose = 0;
            block.drum_transpose = 0;
            vocaltune::render_sample(voice, block);
        }
    }
    double switched_hz = measure_hz(audio + kRate / 2, kFrames / 2);
    ok = near_hz(switched_hz, chroma_hz, 0.03, "scale change during playback") && ok;
    if (track_sum(storage) != track_before) {
        std::printf("FAIL a live scale change rewrote the pitch track\n");
        ok = false;
    }

    // Every key on C's major scale, then every scale, must reach the tone the
    // snap math names. Two keys that share a nearest tone may share a pitch.
    // Keys whose tones differ must not.
    opxy::u32 period190 = opxy::u32(std::lround(44100.0 / 190.0 * 256.0));
    opxy::i32 midi190 = vocaltune::period_to_midi_cents(period190, 44100);
    double key_hz[12];
    int key_distinct = 0;
    for (int key = 0; key < 12; ++key) {
        render_take(voice, view, storage, tune_pad(key, 0, 1, 0.5), audio, kFrames, 0);
        key_hz[key] = measure_hz(audio, kFrames);
        opxy::i32 target = midi190 + vocaltune::snap_cents(midi190, opxy::u32(key), 0, 600);
        double want = hz_from_cents(double(target));
        char name[32];
        std::snprintf(name, 32, "key %d", key);
        ok = near_hz(key_hz[key], want, 0.05, name) && ok;
        bool seen = false;
        for (int p = 0; p < key; ++p)
            if (std::fabs(key_hz[p] - key_hz[key]) < 1.5) seen = true;
        if (!seen) ++key_distinct;
    }
    std::printf("key pitches distinct %d\n", key_distinct);
    if (key_distinct < 2 || std::fabs(key_hz[0] - key_hz[1]) < 3.0) {
        std::printf("FAIL key changes did not move the output pitch\n");
        ok = false;
    }
    // The shift encoder writes the same pad word render_sample reads.
    {
        opxy::PadSettings keyed = vocaltune::sample_defaults();
        opxy::DrumControl key_turn = {};
        key_turn.knob = 1;
        key_turn.shifted = true;
        key_turn.direction = 1;
        vocaltune::drum_control(keyed, key_turn);
        render_take(voice, view, storage, keyed, audio, kFrames, 0);
        double knob_hz = measure_hz(audio, kFrames);
        if (std::fabs(knob_hz - key_hz[1]) > 1.5) {
            std::printf("FAIL shift key knob %.2f Hz, key 1 render %.2f Hz\n", knob_hz, key_hz[1]);
            ok = false;
        } else {
            std::printf("ok shift key knob: %.2f Hz\n", knob_hz);
        }
    }

    // Reverse through the same PSOLA path. Unity feel should follow the
    // sample played backward, without a level jump.
    {
        Play rev = {};
        rev.begin = 0;
        rev.end = view.frames;
        rev.reverse = true;
        rev.settings = tune_pad(0, 0, 0, 0.5);
        rev.restart = true;
        unsigned blocks = kFrames / 64;
        for (unsigned b = 0; b < blocks; ++b) {
            rev.restart = b == 0;
            play_block(voice, view, storage, audio + b * 64, rev);
        }
        bool rev_bounded = true;
        for (unsigned i = 0; i < kFrames; ++i)
            if (audio[i] > vocaltune::kPeak || audio[i] < -vocaltune::kPeak) rev_bounded = false;
        if (!rev_bounded) {
            std::printf("FAIL reverse peak\n");
            ok = false;
        }
        const unsigned mid = kFrames / 4;
        double rev_corr = corr_span(audio, pcm, int(kFrames - 1 - mid), mid, kFrames / 2, -1);
        double fwd_corr = corr_span(audio, pcm, int(mid), mid, kFrames / 2, 1);
        double rev_rms = 1, rev_peak = 1;
        level_vs_pcm(audio, pcm, mid, kFrames / 2, rev_rms, rev_peak);
        std::printf("reverse correlation %.4f (forward would be %.4f) rms %.4f\n", rev_corr, fwd_corr, rev_rms);
        reverse_corr_report = rev_corr;
        reverse_rms_report = rev_rms;
        if (!(rev_corr > 0.9 && rev_corr > fwd_corr + 0.5)) {
            std::printf("FAIL reverse playback does not follow the reversed waveform\n");
            ok = false;
        }
        ok = within_db(rev_rms, 1.0, "reverse rms") && ok;
        rev.settings = tune_pad(0, 0, 1, 0.5);
        rev.restart = true;
        for (unsigned b = 0; b < blocks; ++b) {
            rev.restart = b == 0;
            play_block(voice, view, storage, audio + b * 64, rev);
        }
        bool hard_bounded = true;
        for (unsigned i = 0; i < kFrames; ++i)
            if (audio[i] > vocaltune::kPeak || audio[i] < -vocaltune::kPeak) hard_bounded = false;
        double hard_rms = 1, hard_peak = 1;
        level_vs_pcm(audio, pcm, mid, kFrames / 2, hard_rms, hard_peak);
        std::printf("reverse hard rms %.4f\n", hard_rms);
        if (!hard_bounded || !(hard_rms < 1.5)) {
            std::printf("FAIL reverse hard level\n");
            ok = false;
        }
    }

    // Trims: a later start plays that later audio, an end that crosses the
    // playhead goes quiet without wrapping, and widening it resumes there.
    {
        Play trim = {};
        trim.begin = 4000;
        trim.end = 24000;
        trim.reverse = false;
        trim.settings = tune_pad(0, 0, 0, 0.5);
        trim.restart = true;
        const unsigned ntrim = 16000 / 64;
        for (unsigned b = 0; b < ntrim; ++b) {
            trim.restart = b == 0;
            play_block(voice, view, storage, audio + b * 64, trim);
        }
        double trim_corr = corr_span(audio, pcm, 4000, 0, 8000, 1);
        std::printf("trim start correlation %.4f frame %u\n", trim_corr, voice.engine.frame);
        if (trim_corr < 0.9 || voice.engine.frame < 4000) {
            std::printf("FAIL trimmed start did not follow the later waveform\n");
            ok = false;
        }
        vocaltune::start(voice);
        trim.begin = 0;
        trim.end = view.frames;
        const unsigned cut_blocks = 100;
        for (unsigned b = 0; b < cut_blocks; ++b) {
            trim.restart = b == 0;
            play_block(voice, view, storage, audio + b * 64, trim);
        }
        trim.end = 6400;
        trim.restart = false;
        for (unsigned b = 0; b < 20; ++b) play_block(voice, view, storage, audio + (cut_blocks + b) * 64, trim);
        // Kit 006: the cut fades over 10 ms instead of stopping hard.
        bool cut_silent = true;
        for (unsigned i = (cut_blocks + 10) * 64; i < (cut_blocks + 20) * 64; ++i)
            if (audio[i] != 0) cut_silent = false;
        opxy::u32 parked = voice.engine.frame;
        std::printf("trim cut frame %u silent %d\n", parked, cut_silent ? 1 : 0);
        if (!cut_silent || parked < 6000 || parked > 7000) {
            std::printf("FAIL end trim wrapped or kept playing\n");
            ok = false;
        }
        trim.end = view.frames;
        for (unsigned b = 0; b < 40; ++b) play_block(voice, view, storage, audio + b * 64, trim);
        double resume = corr_span(audio, pcm, int(parked) + 256, 256, 2000, 1);
        double wrapped = corr_span(audio, pcm, 256, 256, 2000, 1);
        std::printf("trim resume correlation %.4f wrapped %.4f\n", resume, wrapped);
        if (!(resume > 0.85 && resume > wrapped + 0.4)) {
            std::printf("FAIL widening the end did not continue from the playhead\n");
            ok = false;
        }
        trim.begin = 9000;
        trim.end = 4000;
        bool inverted_silent = true;
        opxy::u32 before_invert = voice.engine.frame;
        for (unsigned b = 0; b < 8; ++b) play_block(voice, view, storage, audio + b * 64, trim);
        for (unsigned i = 0; i < 8 * 64; ++i) if (audio[i] != 0) inverted_silent = false;
        if (!inverted_silent || voice.engine.frame != before_invert) {
            std::printf("FAIL inverted trim frame %u -> %u\n", before_invert, voice.engine.frame);
            ok = false;
        } else {
            std::printf("ok inverted trim holds the playhead\n");
        }
        vocaltune::start(voice);
        trim.begin = 0;
        trim.end = view.frames;
        trim.restart = true;
        for (unsigned b = 0; b < 40; ++b) {
            trim.restart = b == 0;
            play_block(voice, view, storage, audio + b * 64, trim);
        }
        opxy::u32 at_head = voice.engine.frame;
        trim.begin = at_head + 2000;
        trim.restart = false;
        // Kit 006 K2 fix: a start moved past the playhead jumps to the new start.
        bool sounded = false;
        for (unsigned b = 0; b < 8; ++b) {
            play_block(voice, view, storage, audio + b * 64, trim);
            for (unsigned i = 0; i < 64; ++i) if (audio[b * 64 + i] != 0) sounded = true;
        }
        if (!sounded || voice.engine.frame < at_head + 2000) {
            std::printf("FAIL start trim past the playhead frame %u -> %u\n", at_head, voice.engine.frame);
            ok = false;
        } else {
            std::printf("ok start trim past the playhead jumps to %u\n", voice.engine.frame);
        }
        const opxy::u32 moved = voice.engine.frame;
        trim.begin = 0;
        for (unsigned b = 0; b < 30; ++b) play_block(voice, view, storage, audio + b * 64, trim);
        if (voice.engine.frame < moved) {
            std::printf("FAIL restoring the start rewound the playhead\n");
            ok = false;
        } else {
            std::printf("ok restoring the start keeps playing forward\n");
        }
    }

    // Hard feel glides across a key change. Measured on a sine so the glottal
    // edge does not hide the click: peak sample-to-sample delta around the
    // change, against a splice of the two settled notes.
    {
        static opxy::i16 sine[kFrames];
        static opxy::u32 sine_track[2048];
        static opxy::i32 steady_g[kFrames];
        static opxy::i32 steady_fs[kFrames];
        for (unsigned i = 0; i < kFrames; ++i) {
            double w = 2 * kPi * 190.0 * double(i) / double(kRate);
            sine[i] = opxy::i16(std::sin(w) * 12000.0);
        }
        opxy::SampleView sine_view = {sine, kFrames, kRate, 1};
        if (!analyze(sine_view, sine_track, 2048)) {
            std::printf("FAIL click-test analysis\n");
            return 1;
        }
        vocaltune::Voice sine_voice;
        vocaltune::initialize(sine_voice, sine_view);
        const unsigned switch_at = (kRate / 4) / 64 * 64;
        render_take(sine_voice, sine_view, sine_track, tune_pad(0, 0, 1, 0.5), steady_g, kFrames, 0);
        render_take(sine_voice, sine_view, sine_track, tune_pad(1, 0, 1, 0.5), steady_fs, kFrames, 0);
        unsigned blocks = kFrames / 64;
        for (unsigned b = 0; b < blocks; ++b) {
            Play live = {};
            live.begin = 0;
            live.end = sine_view.frames;
            live.reverse = false;
            live.settings = b * 64 < switch_at ? tune_pad(0, 0, 1, 0.5) : tune_pad(1, 0, 1, 0.5);
            live.restart = b == 0;
            play_block(sine_voice, sine_view, sine_track, audio + b * 64, live);
        }
        opxy::i32 splice = 0;
        for (unsigned i = 1; i < kFrames; ++i) {
            opxy::i32 d = steady_fs[i] - steady_g[i - 1];
            if (d < 0) d = -d;
            if (d > splice) splice = d;
        }
        opxy::i32 live_spike = peak_delta(audio, switch_at, 1200);
        opxy::i32 steady_spike = peak_delta(steady_g, switch_at, 1200);
        std::printf("transition delta %d splice %d steady %d\n", live_spike, splice, steady_spike);
        transition_delta = int(live_spike);
        splice_delta = int(splice);
        if (!(splice > steady_spike * 4 && live_spike * 3 < splice && live_spike < steady_spike * 4)) {
            std::printf("FAIL note transition is not smoother than a hard splice\n");
            ok = false;
        }
        opxy::i32 target = midi190 + vocaltune::snap_cents(midi190, 1, 0, 600);
        double arrived = measure_hz(audio + switch_at + 2000, 8000);
        ok = near_hz(arrived, hz_from_cents(double(target)), 0.05, "hard glide arrives") && ok;
    }

    synth_vowel(pcm, kFrames, 207.65, 800, 0);
    view.data = pcm;
    if (!analyze(view, storage, 2048)) {
        std::printf("FAIL scale-sweep analysis\n");
        return 1;
    }
    vocaltune::initialize(voice, view);
    opxy::u32 period207 = opxy::u32(std::lround(44100.0 / 207.65 * 256.0));
    opxy::i32 midi207 = vocaltune::period_to_midi_cents(period207, 44100);
    double scale_hz[3];
    int scale_distinct = 0;
    static const unsigned kScaleMasks[3] = {0, 1, 6};
    for (int scale = 0; scale < 3; ++scale) {
        vocaltune::Tune st = {0, unsigned(scale), 3, 0, 1, 0};
        render_take(voice, view, storage, vocaltune::pack_tune(st), audio, kFrames, 0);
        scale_hz[scale] = measure_hz(audio, kFrames);
        opxy::i32 target = midi207 + vocaltune::snap_cents(midi207, 0, kScaleMasks[scale], 600);
        double want = hz_from_cents(double(target));
        char name[32];
        std::snprintf(name, 32, "scale %d", scale);
        ok = near_hz(scale_hz[scale], want, 0.05, name) && ok;
        bool seen = false;
        for (int p = 0; p < scale; ++p)
            if (std::fabs(scale_hz[p] - scale_hz[scale]) < 1.5) seen = true;
        if (!seen) ++scale_distinct;
    }
    std::printf("scale pitches distinct %d\n", scale_distinct);
    if (scale_distinct < 2 || std::fabs(scale_hz[0] - scale_hz[1]) < 3.0) {
        std::printf("FAIL scale changes did not move the output pitch\n");
        ok = false;
    }
    {
        vocaltune::Tune base = {0, 0, 3, 0, 1, 0};
        opxy::PadSettings scaled = vocaltune::pack_tune(base);
        opxy::DrumControl scale_turn = {};
        scale_turn.knob = 2;
        scale_turn.shifted = true;
        scale_turn.direction = 1;
        vocaltune::drum_control(scaled, scale_turn);
        if (vocaltune::decode(scaled).scale != 1 || vocaltune::decode(scaled).formant != 0) {
            std::printf("FAIL scale knob moved formant\n");
            ok = false;
        }
        render_take(voice, view, storage, scaled, audio, kFrames, 0);
        double knob_hz = measure_hz(audio, kFrames);
        if (std::fabs(knob_hz - scale_hz[1]) > 1.5) {
            std::printf("FAIL shift scale knob %.2f Hz, scale 1 render %.2f Hz\n", knob_hz, scale_hz[1]);
            ok = false;
        } else {
            std::printf("ok shift scale knob: %.2f Hz\n", knob_hz);
        }
    }

    synth_vowel(pcm, kFrames, 146.832, 800, 0);
    view.data = pcm;
    if (!analyze(view, storage, 2048)) {
        std::printf("FAIL formant analysis\n");
        return 1;
    }
    vocaltune::initialize(voice, view);
    render_take(voice, view, storage, tune_pad(0, 0, 0, 0.5), audio, kFrames, 0);
    double f0_plain = measure_hz(audio, kFrames);
    double e800 = band_energy(audio, kFrames, 800);
    double e1600 = band_energy(audio, kFrames, 1600);
    proof_path(path, 512, "formant-flat.wav");
    write_wav(path, audio, kFrames);

    opxy::i32 formant_live[8];
    neutral_params(formant_live);
    formant_live[5] = 0x7fffffff;
    g_live = formant_live;
    render_take(voice, view, storage, tune_pad(0, 0, 0, 0.5), audio, kFrames, 0);
    g_live = 0;
    double f0_shift = measure_hz(audio, kFrames);
    double up800 = band_energy(audio, kFrames, 800);
    double up1600 = band_energy(audio, kFrames, 1600);
    proof_path(path, 512, "formant-up.wav");
    write_wav(path, audio, kFrames);
    double before_ratio = e1600 / (e800 + 1);
    double after_ratio = up1600 / (up800 + 1);
    std::printf("formant ratio 1600/800 before %.4f after %.4f\n", before_ratio, after_ratio);
    std::printf("formant f0 %.2f -> %.2f\n", f0_plain, f0_shift);
    ok = near_hz(f0_plain, 146.832, 0.07, "formant carrier") && ok;
    ok = near_hz(f0_shift, f0_plain, 0.08, "formant keeps pitch") && ok;
    if (!(after_ratio > before_ratio * 8.0)) {
        std::printf("FAIL formant energy did not move up by about an octave\n");
        ok = false;
    }

    opxy::SampleView empty = {0, 0, 44100, 1};
    vocaltune::initialize(voice, empty);
    opxy::i32 silence[64];
    opxy::i32 zero_params[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    opxy::u32 dummy_pitch[64] = {0};
    opxy::SampleBlock block;
    block.output = silence;
    block.parameters = zero_params;
    block.pitch = dummy_pitch;
    block.transport.bpm_x10 = 0;
    block.transport.ticks96 = 0;
    block.transport.playing = false;
    block.region.begin = 0;
    block.region.end = 0;
    block.region.level = 1u << 27;
    block.region.reverse = false;
    block.region.pitch_cents = 0;
    block.analysis = 0;
    block.settings = 0;
    block.output_channels = 1;
    block.track_transpose = 0;
    block.drum_transpose = 0;
    vocaltune::start(voice);
    vocaltune::render_sample(voice, block);
    for (unsigned i = 0; i < 64; ++i) if (silence[i] != 0) ok = false;

    // Full stock-length take through render_sample. The first four seconds are
    // a quarter of the later level, so a playhead that restarts after 65536
    // frames cannot show the later level. Analysis runs once, before the
    // pad's key and scale are chosen.
    const unsigned kFull = 882000;
    const unsigned kOut = 882048; // 13782 blocks of 64, past the last source frame
    static opxy::i16 pcm_full[882000];
    static opxy::i32 audio_full[882048];
    static opxy::u32 storage_full[4096];
    synth_vowel(pcm_full, kFull, 190, 800, 0);
    for (unsigned i = 0; i < 4 * kRate; ++i) pcm_full[i] = opxy::i16(pcm_full[i] / 4);
    opxy::SampleView full_view = {pcm_full, kFull, kRate, 1};
    if (vocaltune::analysis_words(full_view) * 4u > 2097152u || vocaltune::pitch_words(full_view) > 4096u) {
        std::printf("FAIL 20s pitch track and freeze do not fit the analysis budget\n");
        return 1;
    }
    if (!analyze(full_view, storage_full, 4096)) {
        std::printf("FAIL 20s analysis\n");
        return 1;
    }
    std::printf("20s hops %u words %u\n", storage_full[5], vocaltune::kHeader + storage_full[5]);
    vocaltune::initialize(voice, full_view);
    render_take(voice, full_view, storage_full, tune_pad(0, 0, 0, 0.5), audio_full, kOut, 0);
    bool full_bounded = true;
    for (unsigned i = 0; i < kOut; ++i) {
        if (audio_full[i] > vocaltune::kPeak || audio_full[i] < -vocaltune::kPeak) full_bounded = false;
    }
    if (!full_bounded) {
        std::printf("FAIL 20s peak\n");
        ok = false;
    }
    bool past_end_silent = true;
    for (unsigned i = kFull; i < kOut; ++i) if (audio_full[i] != 0) past_end_silent = false;
    if (!past_end_silent || !voice.engine.finished || voice.engine.frame < kFull) {
        std::printf("FAIL 20s playhead frame %u finished %u\n", voice.engine.frame, voice.engine.finished);
        ok = false;
    } else {
        std::printf("ok 20s playhead frame %u\n", voice.engine.frame);
    }
    double early_rms = rms_span(audio_full, kRate / 2, kRate);
    double late_rms = rms_span(audio_full, 8 * kRate, kRate);
    double tail_rms = rms_span(audio_full, 19 * kRate, kRate / 2);
    std::printf("level early %.0f late %.0f tail %.0f\n", early_rms, late_rms, tail_rms);
    if (!(late_rms > early_rms * 3.2 && late_rms < early_rms * 5.0 && tail_rms > early_rms * 3.0)) {
        std::printf("FAIL playback did not reach the louder part of the 20s take\n");
        ok = false;
    }
    double unity_rms = 1, unity_peak = 1, unity_rms_q = 1, unity_peak_q = 1;
    double unity_dot = 0, unity_a = 0, unity_b = 0;
    for (unsigned i = 6 * kRate; i < 7 * kRate; ++i) {
        double y = double(audio_full[i]);
        double x = double(opxy::i32(pcm_full[i]) << 14);
        unity_dot += y * x;
        unity_a += y * y;
        unity_b += x * x;
    }
    double unity_corr = unity_dot / (std::sqrt(unity_a * unity_b) + 1.0);
    std::printf("unity correlation %.4f\n", unity_corr);
    if (unity_corr < 0.95) {
        std::printf("FAIL unity playback does not follow the recorded waveform\n");
        ok = false;
    }
    level_vs_pcm(audio_full, pcm_full, 6 * kRate, kRate, unity_rms, unity_peak);
    level_vs_pcm(audio_full, pcm_full, kRate, kRate, unity_rms_q, unity_peak_q);
    ok = within_db(unity_rms, 1.0, "unity rms, loud section") && ok;
    ok = within_db(unity_peak, 1.0, "unity peak, loud section") && ok;
    ok = within_db(unity_rms_q, 1.0, "unity rms, quiet section") && ok;
    double late_hz = measure_hz(audio_full + 10 * kRate, kRate);
    ok = near_hz(late_hz, 190, 0.04, "20s amount 0 at 10s") && ok;

    const opxy::u32 full_track = track_sum(storage_full);
    render_take(voice, full_view, storage_full, tune_pad(0, 0, 1, 0.5), audio_full, kOut, 0);
    bool tuned_bounded = true;
    for (unsigned i = 0; i < kOut; ++i) {
        if (audio_full[i] > vocaltune::kPeak || audio_full[i] < -vocaltune::kPeak) tuned_bounded = false;
    }
    if (!tuned_bounded) {
        std::printf("FAIL tuned 20s peak\n");
        ok = false;
    }
    double tuned_late = measure_hz(audio_full + 10 * kRate, kRate);
    ok = near_hz(tuned_late, 195.9977, 0.06, "20s snap at 10s") && ok;
    double tuned_rms = 1, tuned_peak = 1;
    level_vs_pcm(audio_full, pcm_full, 6 * kRate, kRate, tuned_rms, tuned_peak);
    ok = within_db(tuned_rms, 1.0, "tuned rms stays with the input") && ok;
    if (track_sum(storage_full) != full_track) {
        std::printf("FAIL retune rebuilt the pitch track\n");
        ok = false;
    }
    double tail_tuned = rms_span(audio_full, 19 * kRate, kRate / 2);
    if (!(tail_tuned > early_rms * 3.0)) {
        std::printf("FAIL tuned playback dropped the end of the take\n");
        ok = false;
    }

    {
        static opxy::i16 sine[kFrames];
        static opxy::u32 sine_track[2048];
        static opxy::i32 plain[kFrames];
        static opxy::i32 lifted[kFrames];
        for (unsigned i = 0; i < kFrames; ++i) {
            double w = 2 * kPi * 190.0 * double(i) / double(kRate);
            sine[i] = opxy::i16(std::sin(w) * 8000.0);
        }
        opxy::SampleView sine_view = {sine, kFrames, kRate, 1};
        if (!analyze(sine_view, sine_track, 2048)) {
            std::printf("FAIL harmony analysis\n");
            ok = false;
        } else {
            vocaltune::Voice hv;
            vocaltune::initialize(hv, sine_view);
            const unsigned use = kFrames / 2;
            render_take(hv, sine_view, sine_track, vocaltune::pack_pad(0, 0, 0, 12), plain, use, 0);
            render_take(hv, sine_view, sine_track, vocaltune::pack_pad(0, 0, 1, 12), lifted, use, 0);
            const double plain_f = tone_energy(plain, use, 190);
            const double plain_2 = tone_energy(plain, use, 380);
            const double harm_f = tone_energy(lifted, use, 190);
            const double harm_2 = tone_energy(lifted, use, 380);
            std::printf("harmony octave energy f0 %.3f -> %.3f, 2f0 %.3f -> %.3f\n",
                        plain_f, harm_f, plain_2, harm_2);
            if (!(harm_f > plain_f * 0.35) || !(harm_2 > plain_2 * 4.0 && harm_2 > harm_f * 0.15)) {
                std::printf("FAIL octave double did not add the octave\n");
                ok = false;
            }
            bool bounded = true;
            for (unsigned i = 0; i < use; ++i)
                if (lifted[i] > vocaltune::kPeak || lifted[i] < -vocaltune::kPeak) bounded = false;
            if (!bounded) {
                std::printf("FAIL octave double passed the half-scale peak\n");
                ok = false;
            }
            render_take(hv, sine_view, sine_track, vocaltune::pack_pad(0, 0, 15, 12), plain, use, 0);
            render_take(hv, sine_view, sine_track, vocaltune::pack_pad(0, 0, 9, 12), lifted, use, 0);
            const double third = tone_energy(lifted, use, 246.94);
            const double fifth = tone_energy(lifted, use, 293.66);
            const double third_plain = tone_energy(plain, use, 246.94);
            const double fifth_plain = tone_energy(plain, use, 293.66);
            std::printf("harmony diatonic 3rd %.3f (was %.3f) 5th %.3f (was %.3f)\n",
                        third, third_plain, fifth, fifth_plain);
            if (!(third > third_plain * 3.0) || !(fifth > fifth_plain * 3.0)) {
                std::printf("FAIL diatonic 3rd and 5th\n");
                ok = false;
            }
            render_take(hv, sine_view, sine_track, vocaltune::pack_pad(0, 6, 15, 12), plain, use, 0);
            render_take(hv, sine_view, sine_track, vocaltune::pack_pad(0, 6, 9, 12), lifted, use, 0);
            const double chrom3 = tone_energy(lifted, use, 233.08);
            const double chrom5 = tone_energy(lifted, use, 277.18);
            const double chrom3_plain = tone_energy(plain, use, 233.08);
            const double chrom5_plain = tone_energy(plain, use, 277.18);
            std::printf("harmony chromatic +4 %.3f (was %.3f) +7 %.3f (was %.3f)\n",
                        chrom3, chrom3_plain, chrom5, chrom5_plain);
            if (!(chrom3 > chrom3_plain * 3.0) || !(chrom5 > chrom5_plain * 3.0)) {
                std::printf("FAIL chromatic +4/+7\n");
                ok = false;
            }
            unsigned blocks = use / 64;
            unsigned mid = blocks / 2;
            opxy::i32 delta_before = 0;
            opxy::i32 delta_at = 0;
            for (unsigned b = 0; b < blocks; ++b) {
                Play live = {};
                live.begin = 0;
                live.end = sine_view.frames;
                live.settings = b < mid ? vocaltune::pack_pad(0, 0, 0, 12) : vocaltune::pack_pad(0, 0, 1, 12);
                live.restart = b == 0;
                play_block(hv, sine_view, sine_track, plain + b * 64, live);
            }
            delta_before = peak_delta(plain, (mid - 2) * 64, 64);
            delta_at = peak_delta(plain, mid * 64 - 32, 96);
            std::printf("harmony engage delta %d against %d\n", delta_at, delta_before);
            if (delta_before > 0 && delta_at > delta_before * 8) {
                std::printf("FAIL harmony engage clicked\n");
                ok = false;
            }
        }
    }

    double ref = reference_ns();
    synth_vowel(pcm, kFrames, 190, 800, 0);
    view.data = pcm;
    view.frames = kFrames;
    analyze(view, storage, 2048);
    vocaltune::initialize(voice, view);
    double cost = machine_ns(voice, view, storage, 15);
    double instructions = 590.0 * cost / ref;
    std::printf("CPU estimate %.0f Blackfin instructions per voice block (host scaled, count 0)\n", instructions);
    // Kit 006 behaviour on the new pad word and the live slots.
    {
        vocaltune::Tune c_major = {0, 0, 3, 0, 1, 0};
        vocaltune::Tune cs_major = {1, 0, 3, 0, 1, 0};
        vocaltune::Tune open_feel = {0, 0, 0, 0, 1, 0};
        render_take(voice, view, storage, vocaltune::pack_tune(c_major), audio, kFrames, 0);
        ok = near_hz(measure_hz(audio, kFrames), 195.9977, 0.06, "new word C major") && ok;
        render_take(voice, view, storage, vocaltune::pack_tune(cs_major), audio, kFrames, 0);
        ok = near_hz(measure_hz(audio, kFrames), 184.997, 0.06, "new word key C#") && ok;
        render_take(voice, view, storage, vocaltune::pack_tune(open_feel), audio, kFrames, 0);
        ok = near_hz(measure_hz(audio, kFrames), 190, 0.06, "new word Open strength") && ok;

        Play p = {};
        p.begin = 0; p.end = view.frames; p.settings = vocaltune::pack_tune(c_major);
        for (unsigned b = 0; b < 200; ++b) { p.restart = b == 0; play_block(voice, view, storage, audio + b * 64, p); }
        double loud = 0;
        for (unsigned i = 6400; i < 12800; ++i) loud += double(audio[i]) * audio[i];
        opxy::i32 quiet_live[8];
        neutral_params(quiet_live);
        quiet_live[7] = 0x20000000;
        g_live = quiet_live;
        for (unsigned b = 0; b < 200; ++b) { p.restart = b == 0; play_block(voice, view, storage, audio + b * 64, p); }
        g_live = 0;
        double soft = 0;
        for (unsigned i = 6400; i < 12800; ++i) soft += double(audio[i]) * audio[i];
        double vol_ratio = std::sqrt(soft / (loud + 1e-9));
        std::printf("volume slot rms ratio %.3f\n", vol_ratio);
        if (vol_ratio < 0.1 || vol_ratio > 0.5) { std::printf("FAIL live volume slot\n"); ok = false; }

        // Start moved past the playhead mid note keeps playing from the new start.
        p.begin = 0; p.end = view.frames;
        for (unsigned b = 0; b < 50; ++b) { p.restart = b == 0; play_block(voice, view, storage, audio + b * 64, p); }
        p.begin = 20000; p.restart = false;
        double after = 0;
        for (unsigned b = 0; b < 40; ++b) play_block(voice, view, storage, audio + b * 64, p);
        for (unsigned i = 640; i < 2560; ++i) after += double(audio[i]) * audio[i];
        std::printf("start past playhead frame %u\n", voice.engine.frame);
        if (voice.engine.frame < 20000 || after < loud * 0.05 * (1920.0 / 6400.0)) {
            std::printf("FAIL start trim past the playhead went silent\n"); ok = false;
        }

        // Loop mode wraps; oneshot fades out at the end.
        vocaltune::Tune looped = c_major; looped.mode = 2;
        p.begin = 8000; p.end = 12000; p.settings = vocaltune::pack_tune(looped);
        for (unsigned b = 0; b < 160; ++b) { p.restart = b == 0; play_block(voice, view, storage, audio + b * 64, p); }
        double tail = 0;
        for (unsigned i = 8000; i < 10240; ++i) tail += double(audio[i]) * audio[i];
        if (tail < 1.0) { std::printf("FAIL loop did not wrap\n"); ok = false; }
        p.settings = vocaltune::pack_tune(c_major);
        for (unsigned b = 0; b < 160; ++b) { p.restart = b == 0; play_block(voice, view, storage, audio + b * 64, p); }
        double edge = 0, body = 0;
        for (unsigned i = 3980; i < 4000; ++i) { double a = std::fabs(double(audio[i])); if (a > edge) edge = a; }
        for (unsigned i = 1000; i < 3000; ++i) { double a = std::fabs(double(audio[i])); if (a > body) body = a; }
        double after_end = 0;
        for (unsigned i = 4200; i < 6000; ++i) after_end += std::fabs(double(audio[i]));
        std::printf("end fade edge %.0f body %.0f\n", edge, body);
        if (edge > body * 0.15 || after_end != 0) { std::printf("FAIL oneshot end fade\n"); ok = false; }
    }

    double cost_one = machine_ns(voice, view, storage, 4);
    double one_i = 590.0 * cost_one / ref;
    std::printf("CPU estimate %.0f Blackfin instructions per voice block (host scaled, count 1)\n", one_i);
    double cost_two = machine_ns(voice, view, storage, 9);
    double two_i = 590.0 * cost_two / ref;
    std::printf("CPU estimate %.0f Blackfin instructions per voice block (host scaled, count 2)\n", two_i);

    char report[512];
    proof_path(report, 512, "report.txt");
    FILE* rf = std::fopen(report, "w");
    if (rf) {
        std::fprintf(rf, "dry_hz %.2f\ntuned_hz %.2f\nopen_hz %.2f\n", dry_hz, tuned_hz, open_hz);
        std::fprintf(rf, "formant_f0 %.2f %.2f\nformant_ratio %.4f %.4f\n", f0_plain, f0_shift, before_ratio, after_ratio);
        std::fprintf(rf, "cpu_instructions %.0f\n", instructions);
        std::fprintf(rf, "cpu_count1 %.0f\n", one_i);
        std::fprintf(rf, "cpu_count2 %.0f\n", two_i);
        std::fprintf(rf, "snap_cents %d\n", snap);
        std::fprintf(rf, "unity_rms_ratio %.4f\n", unity_rms);
        std::fprintf(rf, "unity_peak_ratio %.4f\n", unity_peak);
        std::fprintf(rf, "unity_correlation %.4f\n", unity_corr);
        std::fprintf(rf, "tuned_rms_ratio %.4f\n", tuned_rms);
        std::fprintf(rf, "analysis_budget %u\n", 2097152u);
        std::fprintf(rf, "reverse_correlation %.4f\n", reverse_corr_report);
        std::fprintf(rf, "reverse_rms_ratio %.4f\n", reverse_rms_report);
        std::fprintf(rf, "transition_delta %d\n", transition_delta);
        std::fprintf(rf, "splice_delta %d\n", splice_delta);
        std::fprintf(rf, "voice_bytes %u\n", unsigned(sizeof(vocaltune::Engine)));
        std::fclose(rf);
    }
    if (!ok) std::printf("FAIL vocal tune checks\n");
    return ok ? 0 : 1;
}

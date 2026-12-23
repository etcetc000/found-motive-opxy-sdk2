// Kit 007 host checks for Vocal Tune: clicks between notes on a sung sweep,
// and the sign of the formant presets.
#include "../sample.cpp"
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
const unsigned kRate = 44100;
const unsigned kFrames = 2 * 44100;
const double kPi = 3.141592653589793;
int failures = 0;

void check(const char* what, bool ok) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

// A sung line with no discontinuities of its own: phase-continuous harmonics
// under two vowel formants, legato steps between six notes (40 ms slides),
// 5.5 Hz vibrato of 25 cents, and a soft breath in the level.
void sung_sweep(opxy::i16* dst, unsigned frames) {
    const double notes[6] = {196.0, 223.0, 245.0, 264.0, 241.0, 216.0};  // a little off the scale
    const unsigned per = frames / 6;
    double phase = 0, cents_prev = 0;
    for (unsigned i = 0; i < frames; ++i) {
        const unsigned n = i / per < 6 ? i / per : 5;
        const double into = double(i - n * per) / kRate;
        double f = notes[n];
        if (n > 0 && into < 0.04) {
            const double t = into / 0.04;
            const double s = t * t * (3 - 2 * t);
            f = notes[n - 1] * std::pow(notes[n] / notes[n - 1], s);
        }
        f *= std::pow(2.0, 25.0 * std::sin(2 * kPi * 5.5 * i / kRate) / 1200.0);
        (void)cents_prev;
        phase += f / kRate;
        if (phase > 1e6) phase -= 1e6;
        double y = 0;
        for (int h = 1; h * f < 4000.0; ++h) {
            const double hz = h * f;
            const double a = 1.0 / (1.0 + std::pow((hz - 700.0) / 150.0, 2)) + 0.5 / (1.0 + std::pow((hz - 1200.0) / 200.0, 2)) + 0.08 / h;
            y += a * std::sin(2 * kPi * h * phase);
        }
        const double level = 0.8 + 0.2 * std::sin(2 * kPi * 0.7 * i / kRate);
        dst[i] = opxy::i16(std::fmax(-1.0, std::fmin(1.0, 0.18 * y * level)) * 32000);
    }
}

bool analyze(const opxy::SampleView& view, std::vector<opxy::u32>& storage) {
    const opxy::u32 words = vocaltune::analysis_words(view);
    if (!words) return false;
    storage.assign(words, 0);
    vocaltune::Preparation job;
    if (!vocaltune::prepare_begin(job, view, storage.data(), words)) return false;
    opxy::u32 cursor = 0;
    opxy::PrepareStatus status = opxy::PrepareStatus::prepare_running;
    for (int guard = 0; guard < 1000000 && status == opxy::PrepareStatus::prepare_running; ++guard)
        status = vocaltune::prepare_step(job, 1000, cursor);
    opxy::SampleAnalysis out;
    return status == opxy::PrepareStatus::prepare_done && vocaltune::prepared(job, out);
}

void render(const opxy::SampleView& view, std::vector<opxy::u32>& storage, unsigned feel, unsigned formant,
            std::vector<double>& out) {
    vocaltune::Voice voice;
    vocaltune::initialize(voice, view);
    vocaltune::start(voice);
    vocaltune::Tune t = {};
    t.freeze = 1;
    t.key = 0; t.scale = 0; t.feel = feel; t.voices = 0; t.mode = 1; t.formant = formant;
    const opxy::PadSettings settings = vocaltune::pack_tune(t);
    opxy::SampleAnalysis analysis;
    analysis.sample = view;
    analysis.words = storage.data();
    analysis.word_count = vocaltune::kHeader + storage[5];
    analysis.info = storage[5];
    opxy::u32 pitch[64] = {};
    opxy::i32 audio[64];
    out.assign(view.frames, 0.0);
    for (unsigned b = 0; b < view.frames / 64; ++b) {
        opxy::SampleBlock block;
        opxy::i32 params[8] = {0x40000000, 0x40000000, 0x40000000, 0x40000000,
                               0x40000000, 0x40000000, 0x7fffffff, 0x7fffffff};
        block.output = audio;
        block.parameters = params;
        block.pitch = pitch;
        block.transport.bpm_x10 = 0;
        block.transport.ticks96 = 0;
        block.transport.playing = false;
        block.region.begin = 0;
        block.region.end = view.frames;
        block.region.level = 1u << 27;
        block.region.reverse = false;
        block.region.pitch_cents = 0;
        block.analysis = &analysis;
        block.settings = settings;
        block.output_channels = 1;
        block.track_transpose = 0;
        block.drum_transpose = 0;
        vocaltune::render_sample(voice, block);
        for (unsigned i = 0; i < 64; ++i) out[b * 64 + i] = audio[i] / 2147483648.0;
    }
}

// Click energy: the part of the second difference that stands above four
// times its local RMS (a 1024-sample window), as a share of all
// second-difference energy. Smooth audio scores near 0. `events` counts
// samples above eight times the local RMS.
double click_energy(const std::vector<double>& y, unsigned from, unsigned to, unsigned& events) {
    std::vector<double> e(y.size(), 0.0), sum(y.size() + 1, 0.0);
    for (size_t n = 2; n < y.size(); ++n) e[n] = std::fabs(y[n] - 2 * y[n - 1] + y[n - 2]);
    for (size_t n = 0; n < y.size(); ++n) sum[n + 1] = sum[n] + e[n] * e[n];
    double over = 0, all = 0;
    events = 0;
    for (unsigned n = from; n < to; ++n) {
        const unsigned a = n > 512 ? n - 512 : 0, b = n + 512 < y.size() ? n + 512 : unsigned(y.size());
        const double ref = std::sqrt((sum[b] - sum[a]) / double(b - a)) + 1e-9;
        const double excess = e[n] - 4 * ref;
        if (excess > 0) over += excess * excess;
        if (e[n] > 8 * ref) ++events;
        all += e[n] * e[n];
    }
    return all > 0 ? over / all : 0;
}

// Spectral centroid in Hz from a plain DFT over a few hundred bins.
double centroid(const std::vector<double>& y, unsigned from, unsigned n) {
    double num = 0, den = 0;
    for (unsigned k = 4; k < 300; ++k) {
        const double hz = double(k) * kRate / n;
        double re = 0, im = 0;
        for (unsigned i = 0; i < n; ++i) {
            const double w = 0.5 - 0.5 * std::cos(2 * kPi * i / n);
            re += w * y[from + i] * std::cos(2 * kPi * k * i / n);
            im += w * y[from + i] * std::sin(2 * kPi * k * i / n);
        }
        const double p = re * re + im * im;
        num += hz * p;
        den += p;
    }
    return num / den;
}
}

int main() {
    static opxy::i16 pcm[kFrames];
    sung_sweep(pcm, kFrames);
    opxy::SampleView view = {pcm, kFrames, kRate, 1};
    std::vector<opxy::u32> storage;
    if (!analyze(view, storage)) {
        std::printf("FAIL analysis\n");
        return 1;
    }
    std::vector<double> dry(kFrames);
    for (unsigned i = 0; i < kFrames; ++i) dry[i] = pcm[i] / 32768.0;
    unsigned ev = 0;
    const double base = click_energy(dry, 4096, kFrames - 4096, ev);
    std::printf("sung sweep input: click energy %.5f, events %u\n", base, ev);

    const char* names[4] = {"open", "subtle", "medium", "hard"};
    for (unsigned feel = 0; feel < 4; ++feel) {
        std::vector<double> out;
        render(view, storage, feel, 0, out);
        unsigned events = 0;
        const double c = click_energy(out, 4096, kFrames - 4096, events);
        std::printf("feel %s: click energy %.5f, events %u\n", names[feel], c, events);
        check("tuned sweep has no clicks between notes", c < 0.002 && events < 10);
    }

    // Formant presets: index 1 +3, 2 +6, 3 -6, 4 -3 semitones.
    const opxy::u32 up3 = vocaltune::formant_q12(300), down3 = vocaltune::formant_q12(-300);
    const opxy::u32 up6 = vocaltune::formant_q12(600), down6 = vocaltune::formant_q12(-600);
    std::printf("formant ratio q12: +3 %u, -3 %u, +6 %u, -6 %u\n", up3, down3, up6, down6);
    check("-3 lowers formants", down3 < 4096 && up3 > 4096);
    check("-6 lowers formants", down6 < down3 && up6 > up3);
    check("-3 is the inverse of +3", std::fabs(double(up3) * down3 / (4096.0 * 4096.0) - 1.0) < 0.01);
    check("-6 is the inverse of +6", std::fabs(double(up6) * down6 / (4096.0 * 4096.0) - 1.0) < 0.01);
    check("-12 is half", vocaltune::formant_q12(-1200) == 2048 && vocaltune::formant_q12(1200) == 8192);
    double c[5];
    const unsigned order[5] = {3, 4, 0, 1, 2};  // -6, -3, 0, +3, +6
    for (unsigned k = 0; k < 5; ++k) {
        std::vector<double> out;
        render(view, storage, 3, order[k], out);
        c[k] = centroid(out, 8192, 8192);
    }
    std::printf("centroid Hz: -6 %.0f, -3 %.0f, 0 %.0f, +3 %.0f, +6 %.0f\n", c[0], c[1], c[2], c[3], c[4]);
    check("formant presets order from -6 to +6", c[0] < c[1] && c[1] < c[2] && c[2] < c[3] && c[3] < c[4]);

    if (failures) {
        std::printf("%d vocal click checks failed\n", failures);
        return 1;
    }
    std::puts("vocal clicks ok");
    return 0;
}

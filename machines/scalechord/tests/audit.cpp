#include <string>
// Strict host audit: every key and scale, octave edges, every variation on
// every degree, overlaps, held notes, polyphony, sequencer replay, reload.
#include "../player.cpp"
#include <ctime>
#include <cstdio>
#include <cstring>

namespace {
int failures = 0;

void check(const char* what, bool ok) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

// Tests were written against the kit 006 list. Kit 007 puts drop at index 1,
// so a legacy index past triad moves up by one.
unsigned legacy(unsigned variation) { return variation ? variation + 1 : 0; }

opxy::player::Controls knobs(unsigned key, unsigned mode, unsigned scale, unsigned variation) {
    opxy::player::Controls controls = {{0, 0, 0, 0}, 53};
    controls.value[0] = opxy::player::control_center(key, 12);
    controls.value[1] = opxy::player::control_center(mode, 3);
    controls.value[2] = opxy::player::control_center(scale, 21);
    controls.value[3] = opxy::player::control_center(legacy(variation), 7);
    return controls;
}

const int kScales[7][8] = {
    {7, 0, 2, 4, 5, 7, 9, 11},
    {7, 0, 2, 3, 5, 7, 8, 10},
    {7, 0, 2, 3, 5, 7, 9, 10},
    {7, 0, 2, 4, 5, 7, 9, 10},
    {7, 0, 2, 3, 5, 7, 8, 11},
    {5, 0, 2, 4, 7, 9, 0, 0},
    {5, 0, 3, 5, 7, 10, 0, 0},
};

bool in_scale(int pitch, int key, int scale) {
    const int rel = (pitch % 12 - key + 12) % 12;
    for (int i = 0; i < kScales[scale][0]; ++i)
        if (kScales[scale][i + 1] == rel) return true;
    return false;
}

int snap_ref(int note, int key, int scale) {
    if (note < 0 || note > 127) return -1;
    for (int up = 0; up < 12; ++up) {
        const int out = note + up;
        if (out > 127) return -1;
        if (in_scale(out, key, scale)) return out;
    }
    return -1;
}

int walk(int pitch, int steps, int key, int scale) {
    const int n = kScales[scale][0];
    for (int i = 0; i < steps; ++i) {
        int next = pitch + 1;
        while (next < pitch + 24 && !in_scale(next, key, scale)) ++next;
        pitch = next;
        (void)n;
    }
    return pitch;
}

void expect_chord(int* out, int& count, int root, int variation, int key, int scale) {
    const int third_steps = variation == 2 ? 1 : variation == 3 ? 3 : 2;
    int notes[8];
    int n = 0;
    notes[n++] = root;
    int third = walk(root, third_steps, key, scale);
    if (variation == 4) third -= 1;
    if (third >= 0 && third <= 127) notes[n++] = third;
    const int fifth = walk(root, 4, key, scale);
    if (fifth >= 0 && fifth <= 127) notes[n++] = fifth;
    if (variation == 1) {
        const int seventh = walk(root, 6, key, scale);
        if (seventh >= 0 && seventh <= 127) notes[n++] = seventh;
    }
    if (variation == 5) {
        const int ninth = walk(root, 1, key, scale) + 12;
        if (ninth >= 0 && ninth <= 127) notes[n++] = ninth;
    }
    for (int i = 1; i < n; ++i)
        for (int j = i; j > 0 && notes[j - 1] > notes[j]; --j) {
            const int swap = notes[j];
            notes[j] = notes[j - 1];
            notes[j - 1] = swap;
        }
    count = 0;
    for (int i = 0; i < n; ++i) {
        if (notes[i] < 0 || notes[i] > 127) continue;
        if (count && out[count - 1] == notes[i]) continue;
        out[count++] = notes[i];
    }
}

void copy_plan(int* out, int& count, const opxy::player::Plan& plan) {
    count = static_cast<int>(plan.count);
    for (int i = 0; i < count; ++i) out[i] = plan.tones[i].pitch;
}

bool same(const int* pitches, int count, const opxy::player::Plan& plan) {
    if (static_cast<int>(plan.count) != count) return false;
    for (int i = 0; i < count; ++i)
        if (plan.tones[i].pitch != pitches[i] || plan.tones[i].delay != 0) return false;
    return true;
}
}

int main() {
    check("state fits the player slot", sizeof(scalechord::State) <= opxy::player::state_bytes);
    check("state stays a few words", sizeof(scalechord::State) <= 32);

    opxy::player::Plan plan;
    const std::clock_t started = std::clock();
    unsigned played = 0;

    for (unsigned key = 0; key < 12; ++key) {
        for (unsigned scale = 0; scale < 7; ++scale) {
            scalechord::State state = {};
            opxy::player::Controls controls = knobs(key, 0, scale, 0);
            opxy::player::Display shown;
            scalechord::display(state, controls, shown);
            unsigned dots = 0;
            for (int pc = 0; pc < 12; ++pc)
                if (in_scale(pc, static_cast<int>(key), static_cast<int>(scale))) dots |= 1u << pc | 1u << (pc + 12);
            // Dots are root-relative: interval 0 is the key, not pitch class 0.
            unsigned relative = 0;
            for (int i = 0; i < kScales[scale][0]; ++i) {
                const int interval = kScales[scale][i + 1];
                relative |= 1u << interval | 1u << (interval + 12);
            }
            if (shown.lit != relative) {
                std::printf("FAIL dots key %u scale %u mask %u\n", key, scale, shown.lit);
                ++failures;
            }
            (void)dots;
            for (unsigned note = 0; note <= 127; ++note) {
                const int expect = snap_ref(static_cast<int>(note), static_cast<int>(key), static_cast<int>(scale));
                const bool took = scalechord::press(state, controls, note, 100, plan);
                ++played;
                if (expect < 0) {
                    if (took) {
                        std::printf("FAIL took unsoundable %u in key %u scale %u\n", note, key, scale);
                        ++failures;
                        note = 128;
                    }
                    continue;
                }
                if (!took || plan.count != 1 || plan.tones[0].pitch != expect || plan.tones[0].velocity != 100 ||
                    plan.tones[0].delay != 0) {
                    std::printf("FAIL snap key %u scale %u note %u -> %d got %u (took %d)\n", key, scale, note, expect,
                                plan.count ? plan.tones[0].pitch : 0, took ? 1 : 0);
                    ++failures;
                    note = 128;
                }
            }
            controls = knobs(key, 2, scale, 0);
            for (unsigned note = 0; note <= 127; note += 17) {
                if (scalechord::press(state, controls, note, 90, plan)) {
                    std::printf("FAIL off mode took note %u\n", note);
                    ++failures;
                }
            }
        }
    }

    // Top and bottom, and the semitone that crosses an octave.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 0, 0, 0);
        check("MIDI 0 stays C", scalechord::press(state, controls, 0, 90, plan) && plan.tones[0].pitch == 0);
        check("MIDI 127 stays B", scalechord::press(state, controls, 127, 90, plan) && plan.tones[0].pitch == 127);
        check("MIDI 128 passes through", !scalechord::press(state, controls, 128, 90, plan));
        check("MIDI 255 passes through", !scalechord::press(state, controls, 255, 90, plan));
        check("C# at the octave rises to D", scalechord::press(state, controls, 13, 90, plan) && plan.tones[0].pitch == 14);
        check("B at the octave stays", scalechord::press(state, controls, 23, 90, plan) && plan.tones[0].pitch == 23);
        controls = knobs(11, 0, 0, 0);
        check("G at the top of B major passes through", !scalechord::press(state, controls, 127, 90, plan));
        check("C0 rises toward C# in B major", scalechord::press(state, controls, 0, 90, plan) && plan.tones[0].pitch == 1);
        check("8-bit velocity folds to MIDI", scalechord::press(state, controls, 11, 200, plan) && plan.tones[0].velocity == 100);
    }

    // Every variation of every degree, in every scale, from a root with room
    // and again from a root near the top of MIDI.
    for (unsigned scale = 0; scale < 7; ++scale) {
        const int degrees = kScales[scale][0];
        for (int degree = 0; degree < degrees; ++degree) {
            for (unsigned variation = 0; variation < 6; ++variation) {
                const int root = 60 + kScales[scale][degree + 1];
                int expect[8];
                int count = 0;
                expect_chord(expect, count, root, static_cast<int>(variation), 0, static_cast<int>(scale));
                scalechord::State state = {};
                opxy::player::Controls controls = knobs(0, 1, scale, variation);
                const bool took = scalechord::press(state, controls, static_cast<unsigned>(root), 80, plan);
                if (!took || !same(expect, count, plan) || plan.tones[0].velocity != 80) {
                    std::printf("FAIL chord scale %u degree %d variation %u\n", scale, degree, variation);
                    ++failures;
                }
                check("release asks stock to note-off the recorded pitches", !scalechord::release(state, static_cast<unsigned>(root)));
            }
        }
    }

    // Drop (kit 007): every diatonic chord in every key and scale is the
    // triad with its fifth one octave down, under the root, at the played
    // velocity, and a recorded drop chord rebuilds the same notes.
    for (unsigned scale = 0; scale < 7; ++scale)
        for (int key = 0; key < 12; ++key) {
            const int degrees = kScales[scale][0];
            for (int degree = 0; degree < degrees; ++degree) {
                const int root = 48 + ((key + kScales[scale][degree + 1]) % 12);
                int triad[8];
                int n = 0;
                expect_chord(triad, n, root, 0, key, static_cast<int>(scale));
                int expect[8];
                int count = 0;
                expect[count++] = triad[2] - 12;
                expect[count++] = triad[0];
                expect[count++] = triad[1];
                scalechord::State state = {};
                opxy::player::Controls controls = knobs(static_cast<unsigned>(key), 1, scale, 0);
                controls.value[3] = opxy::player::control_center(1, 7);
                const bool took = scalechord::press(state, controls, static_cast<unsigned>(root), 37, plan);
                bool ok = took && n == 3 && same(expect, count, plan);
                for (unsigned i = 0; ok && i < plan.count; ++i) ok = plan.tones[i].velocity == 37;
                int recorded[8];
                int rc = 0;
                copy_plan(recorded, rc, plan);
                ok = ok && scalechord::press(state, controls, static_cast<unsigned>(root), 37, plan) && same(recorded, rc, plan);
                if (!ok) {
                    std::printf("FAIL drop key %d scale %u degree %d\n", key, scale, degree);
                    ++failures;
                }
            }
        }
    {
        const int cdrop[] = {55, 60, 64};
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 0);
        controls.value[3] = opxy::player::control_center(1, 7);
        check("C major drop is G below, C, E", scalechord::press(state, controls, 60, 90, plan) && same(cdrop, 3, plan));
        opxy::player::Display shown;
        scalechord::display(state, controls, shown);
        check("drop is named on screen", std::string(shown.text).find("drop") != std::string::npos);
    }

    // Literal C major rows, so a shared bug in the reference walker still fails.
    {
        const int rows[7][6][4] = {
            {{60, 64, 67, -1}, {60, 64, 67, 71}, {60, 62, 67, -1}, {60, 65, 67, -1}, {60, 63, 67, -1}, {60, 64, 67, 74}},
            {{62, 65, 69, -1}, {62, 65, 69, 72}, {62, 64, 69, -1}, {62, 67, 69, -1}, {62, 64, 69, -1}, {62, 65, 69, 76}},
            {{64, 67, 71, -1}, {64, 67, 71, 74}, {64, 65, 71, -1}, {64, 69, 71, -1}, {64, 66, 71, -1}, {64, 67, 71, 77}},
            {{65, 69, 72, -1}, {65, 69, 72, 76}, {65, 67, 72, -1}, {65, 71, 72, -1}, {65, 68, 72, -1}, {65, 69, 72, 79}},
            {{67, 71, 74, -1}, {67, 71, 74, 77}, {67, 69, 74, -1}, {67, 72, 74, -1}, {67, 70, 74, -1}, {67, 71, 74, 81}},
            {{69, 72, 76, -1}, {69, 72, 76, 79}, {69, 71, 76, -1}, {69, 74, 76, -1}, {69, 71, 76, -1}, {69, 72, 76, 83}},
            {{71, 74, 77, -1}, {71, 74, 77, 81}, {71, 72, 77, -1}, {71, 76, 77, -1}, {71, 73, 77, -1}, {71, 74, 77, 84}},
        };
        const int roots[] = {60, 62, 64, 65, 67, 69, 71};
        for (int degree = 0; degree < 7; ++degree) {
            for (unsigned variation = 0; variation < 6; ++variation) {
                int expect[4];
                int count = 0;
                for (int i = 0; i < 4 && rows[degree][variation][i] >= 0; ++i) expect[count++] = rows[degree][variation][i];
                scalechord::State state = {};
                opxy::player::Controls controls = knobs(0, 1, 0, variation);
                scalechord::press(state, controls, static_cast<unsigned>(roots[degree]), 70, plan);
                if (!same(expect, count, plan)) {
                    std::printf("FAIL literal degree %d variation %u\n", degree, variation);
                    ++failures;
                }
            }
        }
    }

    // Overlapping chords keep the pitches each press returned.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 0);
        int first[8], second[8];
        int first_count = 0, second_count = 0;
        scalechord::press(state, controls, 60, 90, plan);
        copy_plan(first, first_count, plan);
        scalechord::press(state, controls, 64, 40, plan);
        copy_plan(second, second_count, plan);
        check("C and E overlap as different chords", first_count == 3 && second_count == 3 && first[0] == 60 && second[0] == 64);
        check("releasing C does not invent pitches", !scalechord::release(state, 60));
        check("releasing E does not invent pitches", !scalechord::release(state, 64));
        check("the first plan is still the notes that were sent", first[1] == 64 && first[2] == 67 && second[1] == 67 && second[2] == 71);
    }

    // Held notes are not retuned when the key or scale moves.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 0);
        scalechord::press(state, controls, 60, 90, plan);
        const opxy::player::Plan held = plan;
        controls = knobs(2, 1, 1, 1);
        opxy::player::Display shown;
        scalechord::display(state, controls, shown);
        check("held plan is unchanged after the knobs move",
              plan.count == held.count && plan.tones[0].pitch == held.tones[0].pitch &&
                  plan.tones[1].pitch == held.tones[1].pitch && plan.tones[2].pitch == held.tones[2].pitch);
        check("the screen follows the new key without a new note-on", std::strncmp(shown.text, "D minor", 7) == 0);
        check("release still defers to the notes that were sent", !scalechord::release(state, 60));
        scalechord::press(state, controls, 62, 90, plan);
        check("the next key uses the new scale", plan.count == 4 && plan.tones[0].pitch == 62 && plan.tones[3].pitch == 72);
    }

    // Rapid on/off of alternating keys.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 0);
        bool ok = true;
        for (unsigned i = 0; i < 500; ++i) {
            const unsigned note = (i & 1) ? 64u : 60u;
            if (!scalechord::press(state, controls, note, 90, plan) || plan.count != 3) ok = false;
            if (scalechord::release(state, note)) ok = false;
        }
        check("rapid chord on/off", ok);
    }

    // Eight sounding plans fit. The ninth is the player's plan, and note_taken
    // is what the adapter uses to pass that key to the instrument.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 0);
        unsigned roots[8];
        for (unsigned i = 0; i < 8; ++i) {
            roots[i] = 48 + kScales[0][i < 7 ? i + 1 : 1];
            check("voice within the chord buffer", scalechord::press(state, controls, roots[i], 90, plan) && plan.count <= opxy::player::max_tones);
        }
        check("eight held chords fill the stock records", opxy::player::note_taken(true, plan.count, 7));
        check("the ninth chord is not taken", !opxy::player::note_taken(true, plan.count, 8));
        for (unsigned i = 0; i < 8; ++i) check("each root releases through stock", !scalechord::release(state, roots[i]));
    }

    // Sequencer playback is press() of the recorded root. Reloading clears
    // State and keeps the parameter words.
    {
        scalechord::State live = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 1);
        scalechord::press(live, controls, 62, 90, plan);
        int recorded[8];
        int count = 0;
        copy_plan(recorded, count, plan);
        check("playback rebuilds the recorded chord", scalechord::press(live, controls, 62, 90, plan) && same(recorded, count, plan));
        scalechord::State reloaded = {};
        check("project reload with the saved knob rebuilds it",
              scalechord::press(reloaded, controls, 62, 90, plan) && same(recorded, count, plan));
        controls.value[3] = opxy::player::control_center(0, 7);
        scalechord::press(live, controls, 64, 90, plan);
        check("a live degree keeps the shape it learned", plan.count == 4 && plan.tones[0].pitch == 64);
        scalechord::State lost = {};
        opxy::player::Controls saved = knobs(0, 1, 0, 0);
        const int etriad[] = {64, 67, 71};
        scalechord::press(lost, saved, 64, 90, plan);
        check("project reload without the pack uses the saved variation for every degree", same(etriad, 3, plan));
        opxy::u8 table[7] = {2, 0, 3, 4, 5, 6, 2};
        scalechord::pack_variations(table, saved.value[0], saved.value[1]);
        scalechord::State packed = {};
        const int esus[] = {64, 65, 71};
        scalechord::press(packed, saved, 64, 90, plan);
        check("reload with the pack restores that degree", same(esus, 3, plan));
    }

    const double seconds = double(std::clock() - started) / CLOCKS_PER_SEC;
    check("the key and scale matrix finishes quickly", seconds < 2.0);
    if (failures) std::printf("%d audit failures after %u snaps in %.3fs\n", failures, played, seconds);
    else std::printf("audit %u snaps in %.3fs, state %u bytes\n", played, seconds, static_cast<unsigned>(sizeof(scalechord::State)));
    return failures ? 1 : 0;
}

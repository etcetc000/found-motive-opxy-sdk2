// Host vectors for the Scale Chord player. sdk.py check compiles this the
// same way as machines/chords/tests on the note-player branch.
#include "../player.cpp"
#include <cstdio>
#include <string>

namespace {
int failures = 0;

opxy::i32 step_at(unsigned index, unsigned count) {
    return static_cast<opxy::i32>((2ull * index + 1) * 0x40000000ull / count);
}

void check(const char* what, bool ok) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

void expect(const char* what, const opxy::player::Plan& plan, const int* pitches, unsigned count, unsigned velocity) {
    bool ok = plan.count == count;
    for (unsigned i = 0; ok && i < count; ++i)
        ok = plan.tones[i].pitch == pitches[i] && plan.tones[i].delay == 0 && plan.tones[i].velocity == velocity;
    if (!ok) {
        ++failures;
        std::printf("FAIL %s:", what);
        for (unsigned i = 0; i < plan.count; ++i)
            std::printf(" %u@%u v%u", plan.tones[i].pitch, plan.tones[i].delay, plan.tones[i].velocity);
        std::printf("\n");
    }
}

// Tests were written against the kit 006 list. Kit 007 puts drop at index 1,
// so a legacy index past triad moves up by one.
unsigned legacy(unsigned variation) { return variation ? variation + 1 : 0; }

opxy::player::Controls knobs(unsigned key, unsigned mode, unsigned scale, unsigned variation) {
    opxy::player::Controls controls = {{0, 0, 0, 0}, 53};
    controls.value[0] = step_at(key, 12);
    controls.value[1] = step_at(mode, 3);
    controls.value[2] = step_at(scale, 21);
    controls.value[3] = step_at(legacy(variation), 7);
    return controls;
}

opxy::u32 scale_mask(const unsigned* intervals, unsigned count) {
    opxy::u32 mask = 0;
    for (unsigned octave = 0; octave < 2; ++octave)
        for (unsigned i = 0; i < count; ++i) mask |= 1u << (octave * 12u + intervals[i]);
    return mask;
}
}

int main() {
    opxy::player::Plan plan;
    const unsigned major_iv[] = {0, 2, 4, 5, 7, 9, 11};
    const unsigned dorian_iv[] = {0, 2, 3, 5, 7, 9, 10};
    const opxy::u32 major_dots = scale_mask(major_iv, 7);
    const opxy::u32 dorian_dots = scale_mask(dorian_iv, 7);

    // Snap up. In-scale notes stay. Others rise to the next scale note.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 0, 0, 0);
        check("C stays", scalechord::press(state, controls, 60, 90, plan) && plan.count == 1 && plan.tones[0].pitch == 60);
        check("C# rises to D", scalechord::press(state, controls, 61, 90, plan) && plan.tones[0].pitch == 62);
        check("F# rises to G", scalechord::press(state, controls, 66, 40, plan) && plan.tones[0].pitch == 67 && plan.tones[0].velocity == 40);
        check("A# rises to B", scalechord::press(state, controls, 70, 90, plan) && plan.tones[0].pitch == 71);
        check("scale release is stock", !scalechord::release(state, 67));
        controls = knobs(0, 0, 1, 0);
        check("E rises to F in C minor", scalechord::press(state, controls, 64, 90, plan) && plan.tones[0].pitch == 65);
        check("Eb stays in C minor", scalechord::press(state, controls, 63, 90, plan) && plan.tones[0].pitch == 63);
        check("A rises to Bb in C minor", scalechord::press(state, controls, 69, 90, plan) && plan.tones[0].pitch == 70);
        controls = knobs(2, 0, 0, 0);
        check("C rises to C# in D major", scalechord::press(state, controls, 60, 90, plan) && plan.tones[0].pitch == 61);
        check("F# stays in D major", scalechord::press(state, controls, 66, 90, plan) && plan.tones[0].pitch == 66);
        controls = knobs(0, 0, 5, 0);
        check("F rises to G in C major pentatonic", scalechord::press(state, controls, 65, 90, plan) && plan.tones[0].pitch == 67);
        check("A# rises to C in C major pentatonic", scalechord::press(state, controls, 70, 90, plan) && plan.tones[0].pitch == 72);
        controls = knobs(0, 0, 6, 0);
        check("D rises to Eb in C minor pentatonic", scalechord::press(state, controls, 62, 90, plan) && plan.tones[0].pitch == 63);
        controls = knobs(0, 0, 0, 0);
        check("F# under the top of the keyboard rises to G", scalechord::press(state, controls, 126, 90, plan) && plan.tones[0].pitch == 127);
        controls = knobs(6, 0, 0, 0);
        check("a snap that would pass 127 is not taken", !scalechord::press(state, controls, 127, 90, plan));
    }

    // Off lets the instrument play the key unchanged.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 2, 0, 0);
        check("off passes the note through", !scalechord::press(state, controls, 61, 90, plan) && plan.count == 0);
        check("off release passes through", !scalechord::release(state, 61));
        opxy::player::Display shown;
        scalechord::display(state, controls, shown);
        check("off line", std::string(shown.text) == "C major  off");
    }

    // Diatonic triads. C major is the reference row. A minor, F# major,
    // harmonic minor, dorian and mixolydian cover other keys.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 0);
        struct { unsigned note; int pitches[3]; const char* name; } chords[] = {
            {60, {60, 64, 67}, "C maj"}, {62, {62, 65, 69}, "D min"}, {64, {64, 67, 71}, "E min"},
            {65, {65, 69, 72}, "F maj"}, {67, {67, 71, 74}, "G maj"}, {69, {69, 72, 76}, "A min"},
            {71, {71, 74, 77}, "B dim"},
        };
        for (unsigned i = 0; i < 7; ++i) {
            scalechord::press(state, controls, chords[i].note, 90, plan);
            expect(chords[i].name, plan, chords[i].pitches, 3, 90);
        }
        check("D an octave up is still minor", scalechord::press(state, controls, 74, 90, plan) && plan.tones[0].pitch == 74 &&
                                                    plan.tones[1].pitch == 77 && plan.tones[2].pitch == 81);
    }
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(9, 1, 1, 0);
        struct { unsigned note; int pitches[3]; const char* name; } chords[] = {
            {57, {57, 60, 64}, "A min"}, {59, {59, 62, 65}, "B dim"}, {60, {60, 64, 67}, "C maj"},
            {62, {62, 65, 69}, "D min"}, {64, {64, 67, 71}, "E min"}, {65, {65, 69, 72}, "F maj"},
            {67, {67, 71, 74}, "G maj"},
        };
        for (unsigned i = 0; i < 7; ++i) {
            scalechord::press(state, controls, chords[i].note, 100, plan);
            expect(chords[i].name, plan, chords[i].pitches, 3, 100);
        }
    }
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(6, 1, 0, 0);
        struct { unsigned note; int pitches[3]; const char* name; } chords[] = {
            {54, {54, 58, 61}, "F# maj"}, {56, {56, 59, 63}, "G# min"}, {58, {58, 61, 65}, "A# min"},
            {59, {59, 63, 66}, "B maj"},  {61, {61, 65, 68}, "C# maj"}, {63, {63, 66, 70}, "D# min"},
            {65, {65, 68, 71}, "E# dim"},
        };
        for (unsigned i = 0; i < 7; ++i) {
            scalechord::press(state, controls, chords[i].note, 90, plan);
            expect(chords[i].name, plan, chords[i].pitches, 3, 90);
        }
    }
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 4, 0);
        const int aug[] = {63, 67, 71};
        scalechord::press(state, controls, 63, 90, plan);
        expect("Eb augmented in C harmonic minor", plan, aug, 3, 90);
        controls = knobs(0, 1, 2, 0);
        const int dorian[] = {60, 63, 67};
        scalechord::press(state, controls, 60, 90, plan);
        expect("C dorian triad is minor", plan, dorian, 3, 90);
        controls = knobs(7, 1, 3, 0);
        const int mix[] = {67, 71, 74};
        scalechord::press(state, controls, 67, 90, plan);
        expect("G mixolydian triad is major", plan, mix, 3, 90);
        controls = knobs(0, 1, 5, 0);
        const int pent[] = {60, 64, 69};
        scalechord::press(state, controls, 60, 90, plan);
        expect("C major pentatonic degree is C E A", plan, pent, 3, 90);
    }

    // Variations, including the C major row of sevenths.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 1);
        struct { unsigned note; int pitches[4]; const char* name; } sevenths[] = {
            {60, {60, 64, 67, 71}, "C maj7"}, {62, {62, 65, 69, 72}, "D min7"}, {64, {64, 67, 71, 74}, "E min7"},
            {65, {65, 69, 72, 76}, "F maj7"}, {67, {67, 71, 74, 77}, "G 7"},    {69, {69, 72, 76, 79}, "A min7"},
            {71, {71, 74, 77, 81}, "B m7b5"},
        };
        for (unsigned i = 0; i < 7; ++i) {
            scalechord::press(state, controls, sevenths[i].note, 90, plan);
            expect(sevenths[i].name, plan, sevenths[i].pitches, 4, 90);
        }
        controls = knobs(0, 1, 4, 1);
        const int cminmaj[] = {60, 63, 67, 71};
        scalechord::press(state, controls, 60, 90, plan);
        expect("C harmonic minor tonic is minmaj7", plan, cminmaj, 4, 90);
    }
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(7, 1, 3, 1);
        const int g7[] = {67, 71, 74, 77};
        scalechord::press(state, controls, 67, 90, plan);
        expect("G mixolydian seventh is G7", plan, g7, 4, 90);
    }
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 2);
        const int sus2[] = {60, 62, 67};
        scalechord::press(state, controls, 60, 90, plan);
        expect("C sus2", plan, sus2, 3, 90);
        const int dsus2[] = {62, 64, 69};
        scalechord::press(state, controls, 62, 90, plan);
        expect("D sus2", plan, dsus2, 3, 90);
    }
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 3);
        const int sus4[] = {60, 65, 67};
        scalechord::press(state, controls, 60, 90, plan);
        expect("C sus4", plan, sus4, 3, 90);
        const int dsus4[] = {62, 67, 69};
        scalechord::press(state, controls, 62, 90, plan);
        expect("D sus4", plan, dsus4, 3, 90);
    }
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 4);
        const int low[] = {60, 63, 67};
        scalechord::press(state, controls, 60, 90, plan);
        expect("C lowered third is minor", plan, low, 3, 90);
        const int dlow[] = {62, 64, 69};
        scalechord::press(state, controls, 62, 90, plan);
        expect("D lowered third", plan, dlow, 3, 90);
    }
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 5);
        const int add9[] = {60, 64, 67, 74};
        scalechord::press(state, controls, 60, 90, plan);
        expect("C add9", plan, add9, 4, 90);
        const int dadd[] = {62, 65, 69, 76};
        scalechord::press(state, controls, 62, 90, plan);
        expect("D minor add9", plan, dadd, 4, 90);
    }
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 1);
        const int high[] = {127};
        scalechord::press(state, controls, 126, 90, plan);
        expect("chord tones above 127 are dropped", plan, high, 1, 90);
    }

    // The knob sets the last degree when the next note arrives. Until a degree
    // has been played, the knob is the variation of every degree.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 0);
        const int dmin[] = {62, 65, 69};
        scalechord::press(state, controls, 62, 90, plan);
        expect("D starts as a triad", plan, dmin, 3, 90);
        controls.value[3] = step_at(2, 7);
        opxy::player::Display shown;
        scalechord::display(state, controls, shown);
        check("the screen follows the variation knob", std::string(shown.text) == "C major  D min7");
        const int emin[] = {64, 67, 71};
        scalechord::press(state, controls, 64, 90, plan);
        expect("E keeps its triad when the knob was aimed at D", plan, emin, 3, 90);
        const int dmin7[] = {62, 65, 69, 72};
        scalechord::press(state, controls, 62, 90, plan);
        expect("D is now min7", plan, dmin7, 4, 90);
        const int cmaj[] = {60, 64, 67};
        scalechord::press(state, controls, 60, 90, plan);
        expect("C is still a triad", plan, cmaj, 3, 90);

        scalechord::State again = {};
        opxy::player::Controls saved = knobs(0, 1, 0, 1);
        scalechord::press(again, saved, 62, 90, plan);
        expect("a fresh player uses the saved knob for D", plan, dmin7, 4, 90);
        scalechord::press(again, saved, 64, 90, plan);
        const int emin7[] = {64, 67, 71, 74};
        expect("a fresh player uses the saved knob for E", plan, emin7, 4, 90);
    }

    // Packing 7 x 3 bits into the Key and Mode words. The musical steps stay.
    {
        const opxy::u8 table[7] = {0, 2, 3, 4, 5, 6, 2};
        opxy::i32 key = step_at(0, 12), mode = step_at(1, 3);
        const opxy::i32 key_high = key & ~0xffff, mode_high = mode & ~0xffff;
        scalechord::pack_variations(table, key, mode);
        opxy::u8 back[7] = {};
        check("round trip", scalechord::unpack_variations(key, mode, back) &&
                            back[0] == 0 && back[1] == 2 && back[2] == 3 && back[3] == 4 && back[4] == 5 &&
                            back[5] == 6 && back[6] == 2);
        check("pack keeps the key step bits", (key & ~0xffff) == key_high && (mode & ~0xffff) == mode_high);
        for (unsigned v0 = 0; v0 < 7; ++v0)
            for (unsigned v1 = 0; v1 < 7; ++v1)
                for (unsigned v2 = 0; v2 < 7; ++v2) {
                    opxy::u8 in[7] = {static_cast<opxy::u8>(v0), static_cast<opxy::u8>(v1), static_cast<opxy::u8>(v2), 0, 5, 1, 4};
                    opxy::i32 a = step_at(4, 12), b = step_at(2, 3);
                    scalechord::pack_variations(in, a, b);
                    opxy::u8 out[7] = {9, 9, 9, 9, 9, 9, 9};
                    if (!scalechord::unpack_variations(a, b, out) || out[0] != in[0] || out[1] != in[1] || out[2] != in[2] ||
                        out[3] != in[3] || out[4] != in[4] || out[5] != in[5] || out[6] != in[6]) {
                        check("pack sweep", false);
                        v0 = v1 = v2 = 7;
                    }
                }
        opxy::u8 bad[7] = {7, 0, 0, 0, 0, 0, 0};
        opxy::i32 bad_key = 0, bad_mode = 0;
        scalechord::pack_variations(bad, bad_key, bad_mode);
        check("a 3-bit value past add9 is rejected", !scalechord::unpack_variations(bad_key, bad_mode, back));
        for (unsigned k = 0; k < 12; ++k)
            for (unsigned m = 0; m < 3; ++m)
                check("plain knob words are not a packed table",
                      !scalechord::unpack_variations(step_at(k, 12), step_at(m, 3), back));
        check("zero words are not a packed table", !scalechord::unpack_variations(0, 0, back));
        check("full-scale words are not a packed table",
              !scalechord::unpack_variations(0x7fffffff, 0x7fffffff, back));

        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 0);
        controls.value[0] = key;
        controls.value[1] = mode;
        const int dmin7[] = {62, 65, 69, 72};
        scalechord::press(state, controls, 62, 90, plan);
        expect("packed degree 1 plays min7 on a zeroed State", plan, dmin7, 4, 90);
        scalechord::State tonic = {};
        const int cmaj[] = {60, 64, 67};
        scalechord::press(tonic, controls, 60, 90, plan);
        expect("packed degree 0 stays a triad", plan, cmaj, 3, 90);
        scalechord::State third = {};
        const int esus[] = {64, 65, 71};
        scalechord::press(third, controls, 64, 90, plan);
        expect("packed degree 2 plays sus2", plan, esus, 3, 90);
        scalechord::State leading = {};
        const int bm7b5[] = {71, 74, 77, 81};
        scalechord::press(leading, controls, 71, 90, plan);
        expect("packed degree 6 plays m7b5", plan, bm7b5, 4, 90);
        check("F# still snaps as C major after packing", scalechord::press(tonic, controls, 66, 90, plan) && plan.count >= 1 &&
                                                              plan.tones[0].pitch == 67);
    }

    // The page: root-relative keyboard, two octaves, and the chord name.
    {
        scalechord::State state = {};
        opxy::player::Controls controls = knobs(0, 1, 0, 1);
        opxy::player::Display shown;
        scalechord::display(state, controls, shown);
        check("major dots before a note", shown.lit == major_dots && std::string(shown.text) == "C major");
        check("header before a note", std::string(shown.values[0]) == "C" && std::string(shown.values[1]) == "chord" &&
                                       std::string(shown.values[2]) == "major" && std::string(shown.values[3]) == "7th");
        scalechord::press(state, controls, 62, 90, plan);
        scalechord::display(state, controls, shown);
        check("D min7 on the line", std::string(shown.text) == "C major  D min7");
        controls = knobs(2, 1, 0, 0);
        scalechord::State other = {};
        scalechord::display(other, controls, shown);
        check("D major lights the same root-relative keys", shown.lit == major_dots && std::string(shown.text) == "D major");
        controls = knobs(0, 1, 2, 0);
        scalechord::display(other, controls, shown);
        check("dorian lights a different set", shown.lit == dorian_dots && shown.lit != major_dots);
        controls = knobs(6, 0, 2, 0);
        scalechord::press(other, controls, 66, 90, plan);
        scalechord::display(other, controls, shown);
        check("scale mode names the snapped note", std::string(shown.text) == "F# dorian  F#");
        check("scale header", std::string(shown.values[0]) == "F#" && std::string(shown.values[1]) == "scale" &&
                               std::string(shown.values[2]) == "dorian");
    }

    if (failures) std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}

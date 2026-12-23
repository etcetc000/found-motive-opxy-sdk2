// Host checks for custom knob ranges. The device adds one stock quantum per
// click and clamps at the ends. reshape_knobs turns that into one label.
#include <opxy/player.hpp>
#include <cstdio>

namespace {
int failures = 0;

void check(const char* what, bool ok) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

opxy::i32 add_quantum(opxy::i32 word, unsigned stock) {
    const unsigned quantum = 0x80000000u / stock;
    const unsigned sum = static_cast<unsigned>(word) + quantum;
    return sum > 0x7fffffffu ? 0x7fffffff : static_cast<opxy::i32>(sum);
}

opxy::i32 sub_quantum(opxy::i32 word, unsigned stock) {
    const unsigned quantum = 0x80000000u / stock;
    const unsigned value = static_cast<unsigned>(word);
    return value <= quantum ? 0 : static_cast<opxy::i32>(value - quantum);
}

struct Bank {
    opxy::i32 words[4];
    opxy::i32 memory[4];
    opxy::i32 raw[4];
    bool seen;
};

void service(Bank& bank, const opxy::u8* declared) {
    opxy::player::reshape_knobs(bank.words, bank.memory, bank.raw, declared, bank.seen);
    bank.seen = true;
}

void click(Bank& bank, int encoder, int direction, unsigned stock, const opxy::u8* declared) {
    // A GUI frame sees the center this layer wrote before the next detent.
    service(bank, declared);
    bank.words[encoder] = direction > 0 ? add_quantum(bank.words[encoder], stock)
                                        : sub_quantum(bank.words[encoder], stock);
    service(bank, declared);
}

unsigned at(const Bank& bank, int encoder, unsigned count) {
    return opxy::player::control_step(bank.words[encoder], count);
}
}

int main() {
    using opxy::player::control_center;
    using opxy::player::control_step;
    const opxy::u8 scalechord_steps[] = {12, 3, 0, 7};
    const opxy::u8 stock_steps[] = {0, 0, 0, 0};

    for (unsigned count = 2; count <= 16; ++count)
        for (unsigned index = 0; index < count; ++index) {
            const opxy::i32 word = control_center(index, count);
            if (control_step(word, count) != index || control_step(word | 0x5a5, count) != index) {
                check("center round trip", false);
                count = 17;
                break;
            }
        }
    for (unsigned index = 0; index < 64; ++index)
        check("64 centers", control_step(control_center(index, 64), 64) == index);
    check("negative word is the first step", control_step(-1, 12) == 0);
    check("full scale is the last step", control_step(0x7fffffff, 6) == 5);

    // Variation: seven clicks, one shape each, then the end holds.
    {
        Bank bank = {};
        service(bank, scalechord_steps);
        check("variation starts on triad", at(bank, 3, 7) == 0);
        for (unsigned step = 1; step <= 7; ++step) {
            click(bank, 3, +1, 2, scalechord_steps);
            const unsigned expect = step < 7 ? step : 6;
            if (at(bank, 3, 7) != expect) {
                std::printf("FAIL variation click %u landed on %u\n", step, at(bank, 3, 7));
                ++failures;
            }
        }
        const unsigned top = at(bank, 3, 7);
        bank.words[3] = bank.raw[3];
        service(bank, scalechord_steps);
        check("a repeated variation write does not walk", at(bank, 3, 7) == top);
        for (unsigned step = 0; step < 7; ++step) click(bank, 3, -1, 2, scalechord_steps);
        check("variation returns to triad and stays", at(bank, 3, 7) == 0);
        bank.words[3] = 0x7fffffff;
        service(bank, scalechord_steps);
        const unsigned once = at(bank, 3, 7);
        bank.words[3] = 0x7fffffff;
        service(bank, scalechord_steps);
        check("rewriting full scale without a new center does not walk", at(bank, 3, 7) == once && once == 1);
    }

    // Mode: three positions. The stock fourth click stays on Off.
    {
        Bank bank = {};
        service(bank, scalechord_steps);
        const unsigned seen[] = {0, 1, 2, 2};
        for (unsigned step = 0; step < 4; ++step) {
            if (step) click(bank, 1, +1, 4, scalechord_steps);
            if (at(bank, 1, 3) != seen[step]) {
                std::printf("FAIL mode click %u landed on %u\n", step, at(bank, 1, 3));
                ++failures;
            }
        }
        click(bank, 1, -1, 4, scalechord_steps);
        click(bank, 1, -1, 4, scalechord_steps);
        click(bank, 1, -1, 4, scalechord_steps);
        check("mode returns to scale and stays", at(bank, 1, 3) == 0);
    }

    // Key: one click per key across all 12, then the end holds.
    {
        Bank bank = {};
        service(bank, scalechord_steps);
        for (unsigned step = 0; step < 12; ++step) {
            if (at(bank, 0, 12) != step) {
                std::printf("FAIL key %u landed on %u\n", step, at(bank, 0, 12));
                ++failures;
            }
            click(bank, 0, +1, 64, scalechord_steps);
        }
        check("the 13th key click stays on B", at(bank, 0, 12) == 11);
    }

    // The scale encoder is continuous. Reshape must not touch it.
    {
        Bank bank = {};
        service(bank, scalechord_steps);
        const opxy::i32 samples[] = {0, 1, 0x10000000, 0x35550000, 0x7fffffff};
        for (unsigned i = 0; i < 5; ++i) {
            bank.words[2] = samples[i];
            service(bank, scalechord_steps);
            check("scale word is not reshaped", bank.words[2] == samples[i]);
        }
    }

    // A matching stock count, and a player that declares none, are left alone.
    {
        Bank bank = {};
        bank.words[1] = 0x30000000;
        bank.words[3] = 0x7fffffff;
        service(bank, stock_steps);
        check("stock player words stay", bank.words[1] == 0x30000000 && bank.words[3] == 0x7fffffff);
        bank.words[3] = 0;
        service(bank, stock_steps);
        check("a later stock write stays", bank.words[3] == 0);
    }

    // Low 16 bits survive a click, so a packed table is not cleared by the hook.
    {
        Bank bank = {};
        bank.words[0] = 0x0000abcd;
        bank.words[1] = 0x0000b4a0;
        service(bank, scalechord_steps);
        check("adopt keeps the low half", (bank.words[0] & 0xffff) == 0xabcd && (bank.words[1] & 0xffff) == 0xb4a0);
        click(bank, 0, +1, 64, scalechord_steps);
        click(bank, 1, +1, 4, scalechord_steps);
        check("a click keeps the low half", (bank.words[0] & 0xffff) == 0xabcd && (bank.words[1] & 0xffff) == 0xb4a0);
        check("the click still moved", at(bank, 0, 12) == 1 && at(bank, 1, 3) == 1);
    }

    // A stored center is adopted on the first look, and again when a project
    // writes centers back. A single quantum still steps.
    {
        Bank bank = {};
        bank.words[0] = control_center(5, 12);
        bank.words[1] = control_center(2, 3);
        bank.words[3] = control_center(4, 7);
        service(bank, scalechord_steps);
        check("reload adopts centers", at(bank, 0, 12) == 5 && at(bank, 1, 3) == 2 && at(bank, 3, 7) == 4);
        click(bank, 0, +1, 64, scalechord_steps);
        click(bank, 1, -1, 4, scalechord_steps);
        click(bank, 3, +1, 2, scalechord_steps);
        check("one click from a center steps", at(bank, 0, 12) == 6 && at(bank, 1, 3) == 1 && at(bank, 3, 7) == 5);
    }

    // Two knobs can take one click in the same pass.
    {
        Bank bank = {};
        service(bank, scalechord_steps);
        bank.words[0] = add_quantum(bank.words[0], 64);
        bank.words[1] = add_quantum(bank.words[1], 4);
        service(bank, scalechord_steps);
        check("key and mode both step", at(bank, 0, 12) == 1 && at(bank, 1, 3) == 1);
    }

    // A fast key spin counts at most 16 detents.
    {
        Bank bank = {};
        service(bank, scalechord_steps);
        for (int i = 0; i < 20; ++i) bank.words[0] = add_quantum(bank.words[0], 64);
        service(bank, scalechord_steps);
        check("twenty key quanta count as sixteen", at(bank, 0, 12) == 11);
    }

    check("silent control is taken", opxy::player::note_taken(true, 0, 8));
    check("ninth chord is not taken", !opxy::player::note_taken(true, 3, opxy::player::max_held));
    check("eighth chord is taken", opxy::player::note_taken(true, 8, 7));
    check("nine tones are not taken", !opxy::player::note_taken(true, 9, 0));
    check("a refused key is not taken", !opxy::player::note_taken(false, 1, 0));

    if (failures) std::printf("%d range failures\n", failures);
    return failures ? 1 : 0;
}

// Found Motive Looper. SDK 2 passes the low 23 bits of the control word.
// Each selected row is relative to its default, so zero restores the defaults.
#pragma once
#include <opxy/extension/LiveInput.hpp>
#include <opxy/time/Transport.hpp>

namespace looper::messages {
using opxy::u32;
using opxy::live_input::Controls;

struct Input {
    u32 choices[opxy::live_input::row_count];
    u32 held, presses, command, side;
    opxy::Transport transport;
};

constexpr u32 choice_mask = (1u << 18) - 1u;
constexpr u32 payload_limit = 1u << 15;

// The first two bits select the loop. The next three select its length.
// A field that decodes outside the length table marks a side message.
constexpr u32 marker(const Controls& c) {
    const auto& bars = c.rows[1];
    return (7u ^ bars.initial) >= bars.count ? 7u : bars.count ^ bars.initial;
}

constexpr bool compatible(const Controls& c) {
    return c.rows[0].count == 4 && c.rows[1].count >= 5 && c.rows[1].count < 8 &&
           opxy::live_input::valid_controls(c);
}

inline u32 pack_side(const Controls& c, u32 payload) {
    return (payload & 3u) | (marker(c) << 2) | ((payload & 0x7ffcu) << 3);
}

inline u32 pack_rows(const Controls& c, const u32* rows) {
    u32 word = 0, at = 0;
    for (u32 i = 0; i < opxy::live_input::row_count; ++i) {
        word |= (rows[i] ^ c.rows[i].initial) << at;
        at += opxy::live_input::width(c.rows[i].count);
    }
    return word & choice_mask;
}

inline u32 switches(bool held, u32 presses, u32 command) {
    return (u32(held) << 18) | ((presses & 7u) << 19) | ((command & 1u) << 22);
}

// Keep the last complete row selection while a clock or command message is visible.
struct Decoder {
    u32 last_rows = 0;

    Input read(const Controls& c, u32 word, const opxy::Transport& transport) {
        Input result{};
        result.transport = transport;
        result.held = (word >> 18) & 1u;
        result.presses = (word >> 19) & 7u;
        result.command = (word >> 22) & 1u;
        if (((word >> 2) & 7u) == marker(c)) {
            result.side = 0x80000000u | (word & 3u) | ((word >> 3) & 0x7ffcu);
        } else {
            last_rows = word & choice_mask;
        }
        u32 rest = last_rows;
        for (u32 i = 0; i < opxy::live_input::row_count; ++i) {
            const auto& row = c.rows[i];
            const u32 width = opxy::live_input::width(row.count);
            const u32 value = (rest & ((1u << width) - 1u)) ^ row.initial;
            result.choices[i] = value < row.count ? value : row.initial;
            rest >>= width;
        }
        return result;
    }
};
}

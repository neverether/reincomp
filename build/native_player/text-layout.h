#pragma once
#include "../../game/guest.h"
#include "../../runtime/cooperative_poll.h"
#include <cstring>
#include <utility>

// TMP_Text.SaveWordWrappingState in Global and JP 3.7.1. TextMeshPro saves
// this snapshot at each wrapping opportunity, including on every tab label.
// Keep text parsing, font selection, line breaking and rendering in TMP.
namespace text_layout {
extern "C" Memory *GAME_SUB(831bdc2c)(State &, addr_t, Memory *);
constexpr addr_t saveWrap = GAME_PC(831bdc2c);
constexpr addr_t initialized = GAME_PC(8798e924);
constexpr addr_t extentsType = GAME_PC(872bba68);

struct WrapState {
    unsigned char bytes[0x376];
    void copy(size_t to, addr_t from, size_t n) {
        std::memcpy(bytes + to, reinterpret_cast<const void *>(from), n);
    }
    // Gaps are fields SaveWordWrappingState leaves untouched. Commit only
    // the assigned runs through the runtime's guest write tracking.
    void write(addr_t dest) const {
        constexpr struct { unsigned begin, end; } runs[] = {
            {0,0x0c}, {0x10,0x1c}, {0x20,0x5c}, {0x64,0x7d}, {0x80,0x8c},
            {0x98,0x100}, {0x104,0x10e}, {0x110,0x190}, {0x1b0,0x268},
            {0x288,0x344}, {0x348,0x376}
        };
        for (auto run : runs)
            recomp::WriteGuestMemory(dest + run.begin, bytes + run.begin, run.end - run.begin);
    }
    // Expose the constant sizes to the compiler. A run-time loop here
    // emits a library memcpy for every spacing, color and counter field.
    template<size_t... I>
    void copyText(addr_t text, std::index_sequence<I...>) {
        (copy(fields[I].to, text + fields[I].from, fields[I].size), ...);
    }
    static constexpr struct Field { unsigned to, from, size; } fields[] = {
        {0x08,0x494,4}, {0x14,0x480,8}, {0x20,0x48c,8},
        {0x28,0x4a4,4}, {0x2c,0x4a0,4}, {0x30,0x4ac,4}, {0x34,0x4b8,4},
        {0x38,0x4b0,8}, {0x40,0x49c,4}, {0x44,0x260,4}, {0x48,0x338,8},
        {0x50,0x628,4}, {0x54,0x3c8,4}, {0x58,0x3d4,4}, {0x64,0x244,4},
        {0x68,0x5d8,4}, {0x6c,0x3ec,4}, {0x70,0x1d0,4}, {0x74,0x604,4},
        {0x78,0x4c0,4}, {0x7c,0x2ac,1}, {0x80,0x2e4,4}, {0x84,0x294,8},
        {0xf4,0x4d4,4}, {0xf8,0x140,8}, {0x104,0x248,10},
        // Formatting stacks, font and material references.
        {0x110,0x5b8,32}, {0x130,0x4d8,96}, {0x1b0,0x538,48},
        {0x1e0,0x570,40}, {0x208,0x1d8,32}, {0x228,0x3f8,32},
        {0x248,0x200,32}, {0x288,0x608,32}, {0x2a8,0x5e0,32},
        {0x320,0x268,32}, {0x340,0x690,4}, {0x348,0xe8,8},
        {0x350,0x680,8}, {0x358,0x100,12}, {0x364,0x4c4,16},
        {0x374,0x418,1}, {0x375,0x2c2,1}
    };
};

inline Memory *save(State &s, addr_t pc, Memory *m) {
    const addr_t text = s.gpr.x0.qword, dest = s.gpr.x1.qword;
    auto fallback = [&] { return GAME_SUB(831bdc2c)(s, pc, m); };
    auto ptr = [m](addr_t p) { return __remill_read_memory_64(m, p); };
    if (!text || !dest || __bunker_guest_poll_requested() ||
        !(__remill_read_memory_8(m, initialized) & 1)) return fallback();
    const auto slot = ptr(extentsType), klass = slot ? ptr(slot) : 0;
    if (!klass || ((__remill_read_memory_8(m, klass + 0x12f) & 2) &&
                   !__remill_read_memory_32(m, klass + 0xe0))) return fallback();
    const auto statics = ptr(klass + 0xb8), info = ptr(text + 0x350);
    const auto lines = info ? ptr(info + 0x50) : 0;
    const auto line = __remill_read_memory_32(m, text + 0x490);
    if (!statics || !lines || line > INT32_MAX || line >= ptr(lines + 0x18)) return fallback();
    WrapState state;
    // Character and line counters, metrics, spacing, style and colors.
    const uint32_t indices[] = {s.gpr.x2.dword, s.gpr.x3.dword};
    std::memcpy(state.bytes, indices, sizeof(indices));
    state.copy(0x10, info + 0x28, 4);
    state.copyText(text, std::make_index_sequence<sizeof(WrapState::fields)/sizeof(WrapState::Field)>{});
    state.copy(0x98, lines + 0x20 + size_t(line) * 0x5c, 0x5c);
    state.copy(0x2c8, statics + 0x10, 0x58);
    state.write(dest);
    s.gpr.pc.qword = s.gpr.x30.qword;
    return m;
}
}

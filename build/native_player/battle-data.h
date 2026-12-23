#pragma once
#include "../../game/guest.h"
#include "../../runtime/cooperative_poll.h"
#include <cstring>

// Activating a wave binds many state-machine nodes by name. In both 3.7.1
// players InternalDataStructure.FindDataWithName performs a linear scan of
// List<Data> with String.op_Equality. Scan in the same order, keeping no
// references between lookups (a new wave can replace the entire list).
namespace battle_data {
extern "C" Memory *GAME_SUB(83a0afc4)(State &, addr_t, Memory *);
constexpr addr_t findData = GAME_PC(83a0afc4);
constexpr addr_t initialized = GAME_PC(879945dc);

inline Memory *find(State &s, addr_t pc, Memory *m) {
    auto fallback = [&] { return GAME_SUB(83a0afc4)(s, pc, m); };
    auto ptr = [m](addr_t p) { return __remill_read_memory_64(m, p); };
    auto length = [m](addr_t p) { return __remill_read_memory_32(m, p + 0x10); };
    const auto owner = s.gpr.x0.qword, key = s.gpr.x1.qword;
    if (!owner || !key || __bunker_guest_poll_requested() || !(__remill_read_memory_8(m, initialized) & 1))
        return fallback();
    const auto list = ptr(owner + 0x18);
    if (!list) return fallback();
    const auto count = __remill_read_memory_32(m, list + 0x18);
    const auto items = ptr(list + 0x10);
    if (!items || count > ptr(items + 0x18)) return fallback();
    const auto size = length(key);
    addr_t found = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const auto row = ptr(items + 0x20 + sizeof(addr_t) * i);
        if (!row) return fallback(); // Preserve NullReferenceException.
        const auto name = ptr(row + 0x20);
        if (name == key || (name && length(name) == size &&
            !std::memcmp(reinterpret_cast<const void *>(name + 0x14),
                         reinterpret_cast<const void *>(key + 0x14), size_t(size) * sizeof(char16_t)))) {
            found = row;
            break;
        }
    }
    s.gpr.x0.qword = found;
    s.gpr.pc.qword = s.gpr.x30.qword;
    return m;
}
}

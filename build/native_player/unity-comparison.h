#pragma once
#include "../../game/guest.h"
#include "../../runtime/cooperative_poll.h"

// UnityEngine.Object comparisons in the pinned 3.7.1 players. UI layout and
// battle scripts repeatedly take the operator -> CompareBaseObjects ->
// IsNativeObjectAlive -> IntPtr.op_Inequality path.
namespace unity_object {
extern "C" Memory *GAME_SUB(8499d454)(State &, addr_t, Memory *);
extern "C" Memory *GAME_SUB(849a038c)(State &, addr_t, Memory *);
extern "C" Memory *GAME_SUB(8499f5ac)(State &, addr_t, Memory *);

constexpr addr_t objectType = GAME_PC(872bbc88);
constexpr addr_t compareReady = GAME_PC(8799e4bb);
constexpr addr_t aliveReady = GAME_PC(8799e4bc);

template <addr_t ready, recomp::Entry original, bool negate, bool unary = false>
inline Memory *compare(State &s, addr_t pc, Memory *m) {
    const auto lhs = s.gpr.x0.qword, rhs = unary ? 0 : s.gpr.x1.qword;
    auto initialized = [m](addr_t flag) { return __remill_read_memory_8(m, flag) & 1; };
    if (__bunker_guest_poll_requested() || !initialized(ready) || !initialized(compareReady))
        return original(s, pc, m);
    const auto slot = __remill_read_memory_64(m, objectType);
    const auto klass = slot ? __remill_read_memory_64(m, slot) : 0;
    if (!klass || ((__remill_read_memory_8(m, klass + 0x12f) & 2) &&
                   !__remill_read_memory_32(m, klass + 0xe0)))
        return original(s, pc, m);

    // Two wrappers compare by managed identity, even if destroyed. Only a
    // comparison with null reads m_CachedPtr. Unity can clear it at any time.
    bool equal = lhs == rhs;
    if ((lhs == 0) != (rhs == 0)) {
        if (!initialized(aliveReady)) return original(s, pc, m);
        equal = !__remill_read_memory_64(m, (lhs ? lhs : rhs) + 0x10);
    }
    s.gpr.x0.qword = equal != negate;
    s.gpr.pc.qword = s.gpr.x30.qword;
    return m;
}

inline void install() {
    recomp::AddGuestDirectEntry(GAME_PC(8499d454), compare<GAME_PC(8799e50b), GAME_SUB(8499d454), false>);
    recomp::AddGuestDirectEntry(GAME_PC(849a038c), compare<GAME_PC(8799e50c), GAME_SUB(849a038c), true>);
    recomp::AddGuestDirectEntry(GAME_PC(8499f5ac), compare<GAME_PC(8799e4ba), GAME_SUB(8499f5ac), true, true>);
}
}

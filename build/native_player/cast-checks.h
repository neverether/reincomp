#pragma once
#include "../../game/guest.h"
#include "../../runtime/cooperative_poll.h"
#include <cstdint>
#include <windows.h>
#ifndef __arm64ec__
#include <intrin.h>
#endif

// "Is this object a T?" goes from Object::IsInst to Class::IsAssignableFrom, which walks
// base classes, interfaces and generic arguments. Behaviour trees ask hundreds of times a
// frame, always about the same few classes. IL2CPP's classes are never changed or freed
// once initialized (the original does that on the first question), so the answer for a
// pair of them holds. The main thread keeps its answers here; others use the original.
extern "C" Memory *GAME_SUB(8257573c)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(825829b0)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(825858a8)(State &,addr_t,Memory *);
namespace cast_checks {
inline DWORD mainThread = 0;
inline bool onMainThread() {
#ifdef __arm64ec__
    return GetCurrentThreadId() == mainThread;
#else
    return __readgsdword(0x48) == mainThread; // the thread block, where GetCurrentThreadId looks too
#endif
}
// The functions here answer without reaching a poll, so not while one is asked for.
inline bool ready() { return onMainThread() && !__bunker_guest_poll_requested(); }
inline uint64_t word(uint64_t at) { return *reinterpret_cast<const volatile uint64_t *>(at); }
inline Memory *back(State &s, Memory *m) { s.gpr.pc.qword = s.gpr.x30.qword; return m; }
struct Answer { uint64_t to, from; }; // from: the class asked about, bit 0 the answer
inline Answer answers[4096];
inline Answer &slot(uint64_t to, uint64_t from) {
    return answers[(to * UINT64_C(0x9E3779B97F4A7C15) ^ from * UINT64_C(0xC2B2AE3D27D4EB4F)) >> 52];
}

// Class::IsAssignableFrom(to, from)
inline Memory *assignable(State &s, addr_t, Memory *m) {
    const uint64_t to = s.gpr.x0.qword, from = s.gpr.x1.qword;
    if (!to || !from || (from & 1) || !ready()) return GAME_SUB(8257573c)(s, GAME_PC(8257573c), m);
    const Answer &known = slot(to, from);
    if (known.to == to && (known.from & ~UINT64_C(1)) == from) {
        s.gpr.x0.qword = known.from & 1;
        return back(s, m);
    }
    const uint64_t caller = s.gpr.x30.qword, sp = s.gpr.sp.qword;
    m = GAME_SUB(8257573c)(s, GAME_PC(8257573c), m);
    if (s.gpr.pc.qword == caller && s.gpr.sp.qword == sp) slot(to, from) = {to, from | (s.gpr.x0.qword & 1)};
    return m;
}

// Object::IsInst(object, to): the object or null. COM-like proxies can answer for more
// classes than their own (klass+0x12f, bit 3): those stay with the original.
inline Memory *instance(State &s, addr_t, Memory *m) {
    const uint64_t object = s.gpr.x0.qword, to = s.gpr.x1.qword;
    if (object && to && ready()) {
        const uint64_t from = word(object);
        const Answer &known = slot(to, from);
        if (from && known.to == to && (known.from & ~UINT64_C(1)) == from) {
            const bool yes = known.from & 1;
            if (yes || !(*reinterpret_cast<const volatile uint8_t *>(from + 0x12f) & 8)) {
                if (!yes) s.gpr.x0.qword = 0;
                return back(s, m);
            }
        }
    }
    return GAME_SUB(825829b0)(s, GAME_PC(825829b0), m);
}

// Reflection::GetTypeObject(type). IL2CPP keeps every System.Type it has made in a table
// it only ever adds to, so they are neither freed nor (Boehm) moved. The type's own two
// words are compared too: a caller's temporary can hold another type at the same address.
struct Type { uint64_t at, data, bits, object; };
inline Type types[2048];
inline Memory *typeObject(State &s, addr_t, Memory *m) {
    const uint64_t at = s.gpr.x0.qword;
    if (!at || !ready()) return GAME_SUB(825858a8)(s, GAME_PC(825858a8), m);
    const uint64_t data = word(at), bits = word(at + 8);
    Type &type = types[(at * UINT64_C(0x9E3779B97F4A7C15)) >> 53];
    if (type.at == at && type.data == data && type.bits == bits) {
        s.gpr.x0.qword = type.object;
        return back(s, m);
    }
    const uint64_t caller = s.gpr.x30.qword, sp = s.gpr.sp.qword;
    m = GAME_SUB(825858a8)(s, GAME_PC(825858a8), m);
    if (s.gpr.pc.qword == caller && s.gpr.sp.qword == sp && s.gpr.x0.qword) type = {at, data, bits, s.gpr.x0.qword};
    return m;
}

// Called on the thread that runs the game.
inline void install() {
    mainThread = GetCurrentThreadId();
    recomp::AddGuestDirectEntry(GAME_PC(8257573c), assignable);
    recomp::AddGuestDirectEntry(GAME_PC(825829b0), instance);
    recomp::AddGuestDirectEntry(GAME_PC(825858a8), typeObject);
    // Game code calls the exported names, which only jump to the three above.
    recomp::AddGuestDirectEntry(GAME_PC(8254d1e4), assignable);
    recomp::AddGuestDirectEntry(GAME_PC(825c7184), assignable);
    recomp::AddGuestDirectEntry(GAME_PC(825c6fbc), instance);
    recomp::AddGuestDirectEntry(GAME_PC(8254dc04), typeObject);
    recomp::AddGuestDirectEntry(GAME_PC(825c6eec), typeObject);
}
}

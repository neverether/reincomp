#pragma once
#include "bone-chains.h"
#include "cast-checks.h"
#include <cstring>
#include <string_view>

// Hair and cloth (UTJ.SpringManager.UpdateDynamics) ask the engine for the places and turns of bones
// thousands of times for each character and frame. The compiled game asks these functions first
// (recompiler/web/player-methods.mjs), and does it the original way when they return false. While the
// springs of one character are updated, bone_chains knows the answers. At all other times, and for all
// other game code that asks, they come from the engine, without the way through IL2CPP's call tables.
extern "C" Memory *GAME_SUB(8370c7f8)(State &, addr_t, Memory *);
extern "C" Memory *GAME_SUB(8370db68)(State &, addr_t, Memory *);
namespace springs {
using bone_chains::V3;
using bone_chains::V4;
typedef void *P;
inline struct {
    void (*position)(P, V3 *), (*rotation)(P, V4 *), (*localRotation)(P, V4 *), (*turn)(P, V4 *);
    void (*point)(P, V3 *, V3 *), (*direction)(P, V3 *, V3 *), (*pointBack)(P, V3 *, V3 *), (*directionBack)(P, V3 *, V3 *);
    void (*between)(V3 *, V3 *, V4 *), (*inverse)(V4 *, V4 *), (*mix)(V4 *, V4 *, float, V4 *);
} engine;
// The engine's functions have the names it gives IL2CPP. They take the game's own object.
inline void learn(std::string_view name, void *function) {
    const auto is = [&](std::string_view wanted, auto &target) {
        if (name == wanted) target = reinterpret_cast<std::remove_reference_t<decltype(target)>>(function);
    };
    is("UnityEngine.Transform::get_position_Injected", engine.position);
    is("UnityEngine.Transform::get_rotation_Injected", engine.rotation);
    is("UnityEngine.Transform::get_localRotation_Injected", engine.localRotation);
    is("UnityEngine.Transform::set_localRotation_Injected", engine.turn);
    is("UnityEngine.Transform::TransformPoint_Injected", engine.point);
    is("UnityEngine.Transform::TransformDirection_Injected", engine.direction);
    is("UnityEngine.Transform::InverseTransformPoint_Injected", engine.pointBack);
    is("UnityEngine.Transform::InverseTransformDirection_Injected", engine.directionBack);
    is("UnityEngine.Quaternion::FromToRotation_Injected", engine.between);
    is("UnityEngine.Quaternion::Inverse_Injected", engine.inverse);
    is("UnityEngine.Quaternion::Lerp_Injected", engine.mix);
}

inline bool updating = false; // only written and read on the main thread
struct Update {
    const bool before = updating;
    Update() { bone_chains::forget(); updating = true; }
    ~Update() { updating = before; }
};
// The transform behind a game object. A destroyed one has none, and the original throws for it.
struct Asked {
    P object;
    const char *transform;
    explicit Asked(const State &s) : object(reinterpret_cast<P>(s.gpr.x0.qword)), transform(object ? *reinterpret_cast<const char *const *>(s.gpr.x0.qword + 0x10) : nullptr) {}
    explicit operator bool() const { return transform; }
};
inline float number(const State &s, int i) { float f; std::memcpy(&f, &s.simd.v[i], sizeof f); return f; }
inline V3 three(const State &s, int i) { return {number(s, i), number(s, i + 1), number(s, i + 2)}; }
inline V4 four(const State &s, int i) { return {number(s, i), number(s, i + 1), number(s, i + 2), number(s, i + 3)}; }
inline bool done(State &s) { s.gpr.pc.qword = s.gpr.x30.qword; return true; }
template<class T> inline bool give(State &s, const T &value) {
    float f[sizeof(T) / sizeof(float)];
    std::memcpy(f, &value, sizeof f);
    for (size_t i = 0; i < std::size(f); ++i) {
        const float lanes[4] = {f[i]}; // writing a number clears the rest of its register
        std::memcpy(&s.simd.v[i], lanes, sizeof lanes);
    }
    return done(s);
}
}
#define REINCOMP_ANSWER(name) extern "C" bool Native##name(State &s)
REINCOMP_ANSWER(TransformPosition) {
    using namespace springs;
    const Asked t(s);
    V3 out;
    if (!t || !engine.position) return false;
    if (!updating || !bone_chains::position(t.transform, out)) engine.position(t.object, &out);
    return give(s, out);
}
REINCOMP_ANSWER(TransformRotation) {
    using namespace springs;
    const Asked t(s);
    V4 out;
    if (!t || !engine.rotation) return false;
    if (!updating || !bone_chains::rotation(t.transform, out)) engine.rotation(t.object, &out);
    return give(s, out);
}
REINCOMP_ANSWER(TransformLocalRotation) {
    using namespace springs;
    const Asked t(s);
    V4 out;
    if (!t || !engine.localRotation) return false;
    engine.localRotation(t.object, &out);
    return give(s, out);
}
REINCOMP_ANSWER(TransformTurn) {
    using namespace springs;
    const Asked t(s);
    V4 in = four(s, 0);
    if (!t || !engine.turn) return false;
    engine.turn(t.object, &in);
    if (updating) bone_chains::turned(t.transform);
    return done(s);
}
#define REINCOMP_ANSWER_POINT(name, how) REINCOMP_ANSWER(name) { \
    using namespace springs; \
    const Asked t(s); \
    V3 in = three(s, 0), out; \
    if (!t || !engine.how) return false; \
    if (!updating || !bone_chains::how(t.transform, in, out)) engine.how(t.object, &in, &out); \
    return give(s, out); \
}
REINCOMP_ANSWER_POINT(TransformPoint, point)
REINCOMP_ANSWER_POINT(TransformDirection, direction)
REINCOMP_ANSWER_POINT(TransformPointBack, pointBack)
REINCOMP_ANSWER_POINT(TransformDirectionBack, directionBack)
REINCOMP_ANSWER(QuaternionBetween) {
    using namespace springs;
    V3 from = three(s, 0), to = three(s, 3);
    V4 out;
    if (!engine.between) return false;
    engine.between(&from, &to, &out);
    return give(s, out);
}
REINCOMP_ANSWER(QuaternionInverse) {
    using namespace springs;
    V4 in = four(s, 0), out;
    if (!engine.inverse) return false;
    engine.inverse(&in, &out);
    return give(s, out);
}
REINCOMP_ANSWER(QuaternionMix) {
    using namespace springs;
    V4 from = four(s, 0), to = four(s, 4), out;
    float share; // the ninth number is on the caller's stack
    std::memcpy(&share, reinterpret_cast<const void *>(s.gpr.sp.qword), sizeof share);
    if (!engine.mix) return false;
    engine.mix(&from, &to, share, &out);
    return give(s, out);
}
#undef REINCOMP_ANSWER
#undef REINCOMP_ANSWER_POINT

namespace springs {
// bone_chains follows the engine's own structures and arithmetic, so only for the engine it was written for.
inline bool sameEngine() {
    static const bool same = [] {
        const auto e = reinterpret_cast<const char *>(GetModuleHandleW(L"UnityPlayer.dll"));
        // the start of Transform::GetPosition and Transform::GetRotation
        static constexpr unsigned char start[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x40,0x48,0x8b,0x59,0x38};
        return e && !std::memcmp(e + 0xdee8a0, start, sizeof start) && !std::memcmp(e + 0xdee9e0, start, 15);
    }();
    return same;
}
inline Memory *updateDynamics(State &s, addr_t pc, Memory *m) {
    if (!cast_checks::onMainThread() || !sameEngine()) return GAME_SUB(8370c7f8)(s, pc, m);
    const Update update;
    return GAME_SUB(8370c7f8)(s, pc, m);
}
// Reaches UpdateDynamics by a plain branch, which no hook sees.
inline Memory *lateUpdate(State &s, addr_t pc, Memory *m) {
    if (!cast_checks::onMainThread() || !sameEngine()) return GAME_SUB(8370db68)(s, pc, m);
    const Update update;
    return GAME_SUB(8370db68)(s, pc, m);
}
inline void install() {
    recomp::AddGuestDirectEntry(GAME_PC(8370c7f8), updateDynamics);
    recomp::AddGuestDirectEntry(GAME_PC(8370db68), lateUpdate);
}
}

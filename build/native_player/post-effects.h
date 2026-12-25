#pragma once
#include "cast-checks.h"
#include <cstring>

// Unity's post-processing stack resets every setting and samples its eight colour curves
// again before every image. Both are done here directly, and a curve is only sampled
// again when its keys, or anything else that goes into the samples, have changed.
extern "C" Memory *GAME_SUB(83cd4148)(State &, addr_t, Memory *);
extern "C" Memory *GAME_SUB(843aeff4)(State &, addr_t, Memory *);
extern "C" Memory *GAME_SUB(83ccd3d0)(State &, addr_t, Memory *);
namespace post_effects {
using cast_checks::back;
using cast_checks::word;
inline uint32_t half(uint64_t at) { return *reinterpret_cast<const volatile uint32_t *>(at); }
template<class T> inline T *at(uint64_t p) { return reinterpret_cast<T *>(p); }
inline int32_t(*renderedFrameCount)() = nullptr;

// Spline: curve 0x10, loop 0x18, zero value 0x1c, range 0x20, looping curve 0x28, frame 0x30, 128 samples 0x38.
// The engine's curve (AnimationCurve+0x10): keys 0x38, their number 0x48, wrap modes 0x58 and 0x5c; a key has 28 bytes.
struct Spline {
    uint64_t spline, curve, engine, keys;
    uint32_t loop, zero, range, wrap[2];
    unsigned char key[16 * 28];
    float samples[128];
};
inline Spline splines[64];
inline Spline &slot(uint64_t spline) { return splines[(spline * UINT64_C(0x9E3779B97F4A7C15)) >> 58]; }
inline float *samples(uint64_t spline) {
    const uint64_t a = word(spline + 0x38);
    return a && word(a + 0x18) == 128 ? at<float>(a + 0x20) : nullptr;
}
inline bool same(const Spline &k, uint64_t spline) {
    if (k.spline != spline || k.curve != word(spline + 0x10) || k.loop != *at<uint8_t>(spline + 0x18) ||
        k.zero != half(spline + 0x1c) || k.range != half(spline + 0x20) || k.engine != word(k.curve + 0x10)) return false;
    const uint64_t e = k.engine;
    return e && word(e + 0x48) == k.keys && half(e + 0x58) == k.wrap[0] && half(e + 0x5c) == k.wrap[1] &&
           (!k.keys || !std::memcmp(k.key, at<void>(word(e + 0x38)), k.keys * 28));
}
inline void remember(uint64_t spline) {
    Spline &k = slot(spline);
    k.spline = 0;
    const uint64_t curve = word(spline + 0x10), e = curve ? word(curve + 0x10) : 0;
    const float *now = samples(spline);
    if (!e || !now || word(e + 0x48) > 16) return;
    k.curve = curve; k.engine = e; k.keys = word(e + 0x48);
    k.loop = *at<uint8_t>(spline + 0x18); k.zero = half(spline + 0x1c); k.range = half(spline + 0x20);
    k.wrap[0] = half(e + 0x58); k.wrap[1] = half(e + 0x5c);
    if (k.keys) std::memcpy(k.key, at<void>(word(e + 0x38)), k.keys * 28);
    std::memcpy(k.samples, now, sizeof(k.samples));
    k.spline = spline;
}
// The samples are put back every time: Interp mixes a volume's curve into this same array.
inline void restore(const Spline &k, uint64_t spline, int32_t frame) {
    std::memcpy(samples(spline), k.samples, sizeof(k.samples));
    *at<int32_t>(spline + 0x30) = frame;
}
inline Memory *cache(State &s, addr_t pc, Memory *m) {
    const uint64_t spline = s.gpr.x0.qword;
    const int32_t frame = int32_t(s.gpr.x1.dword);
    if (!spline || frame <= 0 || !cast_checks::ready()) return GAME_SUB(83cd4148)(s, pc, m);
    if (*at<int32_t>(spline + 0x30) == frame) return back(s, m);
    const Spline &k = slot(spline);
    if (same(k, spline) && samples(spline)) {
        restore(k, spline, frame);
        return back(s, m);
    }
    const uint64_t to = s.gpr.x30.qword, sp = s.gpr.sp.qword;
    m = GAME_SUB(83cd4148)(s, pc, m);
    if (s.gpr.pc.qword == to && s.gpr.sp.qword == sp) remember(spline);
    return m;
}

// ColorGradingRenderer.GetCurveTexture(hdr): settings 0x18, texture 0x20. The texture holds the samples of
// four curves, or of eight when hdr is false, and nothing else writes to it.
struct Texture { uint64_t renderer, texture, engine; uint32_t hdr; float samples[8][128]; };
inline Texture texture;
inline bool curves(uint64_t renderer, bool hdr, const float *(&from)[8], int &count) {
    static constexpr uint32_t at8[8] = {0x148, 0x150, 0x158, 0x160, 0x128, 0x130, 0x138, 0x140};
    const uint64_t settings = word(renderer + 0x18);
    if (!settings) return false;
    count = hdr ? 4 : 8;
    for (int i = 0; i < count; ++i) {
        const uint64_t parameter = word(settings + at8[i]), spline = parameter ? word(parameter + 0x18) : 0;
        if (!spline || !(from[i] = samples(spline))) return false;
    }
    return true;
}
inline Memory *curveTexture(State &s, addr_t pc, Memory *m) {
    const uint64_t renderer = s.gpr.x0.qword;
    const bool hdr = s.gpr.x1.dword & 1;
    const float *from[8];
    int count = 0;
    if (!renderer || !cast_checks::ready() || !curves(renderer, hdr, from, count)) return GAME_SUB(843aeff4)(s, pc, m);
    const uint64_t now = word(renderer + 0x20);
    if (now && texture.renderer == renderer && texture.texture == now && texture.hdr == hdr && texture.engine && word(now + 0x10) == texture.engine) {
        int i = 0;
        while (i < count && !std::memcmp(texture.samples[i], from[i], sizeof(texture.samples[i]))) ++i;
        if (i == count) { s.gpr.x0.qword = now; return back(s, m); }
    }
    const uint64_t to = s.gpr.x30.qword, sp = s.gpr.sp.qword;
    m = GAME_SUB(843aeff4)(s, pc, m);
    texture.renderer = 0;
    const uint64_t made = s.gpr.x0.qword;
    if (s.gpr.pc.qword == to && s.gpr.sp.qword == sp && made && made == word(renderer + 0x20)) {
        for (int i = 0; i < count; ++i) std::memcpy(texture.samples[i], from[i], sizeof(texture.samples[i]));
        texture.texture = made; texture.engine = word(made + 0x10); texture.hdr = hdr; texture.renderer = renderer;
    }
    return m;
}

// PostProcessManager.ReplaceData(layer): for every kind of effect the layer's settings (its bundles' dictionary, 0xa0)
// take the value of every parameter of the manager's defaults (a list, 0x28), through ParameterOverride<T>.SetValue.
// All its versions store one field and do nothing else, except that a SplineParameter also has its curve sampled.
struct Kind { uint64_t type; uint8_t at, bytes; bool spline; };
inline Kind kinds[64];
inline const Kind &kind(uint64_t type) {
    Kind &k = kinds[(type * UINT64_C(0x9E3779B97F4A7C15)) >> 58];
    if (k.type != type) {
        k = {type, 0, 0, false};
        switch (word(type + 0x1b0)) {
        case GAME_PC(848f5c84): k.at = 0x11; k.bytes = 1; break;                          // bool
        case GAME_PC(848f5e68): case GAME_PC(848f6048): case GAME_PC(848f6458): k.at = 0x14; k.bytes = 4; break; // int, an enum, float
        case GAME_PC(848f68c4): k.at = 0x14; k.bytes = 8; break;                          // Vector2
        case GAME_PC(848f6af0): k.at = 0x14; k.bytes = 12; break;                         // Vector3
        case GAME_PC(848f66bc): case GAME_PC(848f6d5c): k.at = 0x14; k.bytes = 16; break; // Color, Vector4
        case GAME_PC(83cd44a4): k.spline = true; [[fallthrough]];
        case GAME_PC(848f6268): k.at = 0x18; k.bytes = 8; break;                          // a reference
        }
    }
    return k;
}
inline void copy(char *to, const char *from, unsigned bytes) {
    switch (bytes) {
    case 1: *to = *from; break;
    case 4: std::memcpy(to, from, 4); break;
    case 8: std::memcpy(to, from, 8); break;
    case 12: std::memcpy(to, from, 8); std::memcpy(to + 8, from + 8, 4); break;
    case 16: std::memcpy(to, from, 16); break;
    }
}
inline uint64_t targetOf(uint64_t entries, uint32_t count, uint64_t type, uint32_t &hint) {
    for (uint32_t n = 0; n < count; ++n) {
        const uint32_t i = (hint + n) % count;
        const uint64_t e = entries + 0x20 + uint64_t(i) * 24;
        if (int32_t(half(e)) < 0) continue;
        const uint64_t bundle = word(e + 16), settings = bundle ? word(bundle + 0x18) : 0;
        if (settings && word(settings) == type) { hint = i + 1; return settings; }
    }
    return 0;
}
// A ReadOnlyCollection (0x10) over a List (items 0x10, size 0x18).
inline uint64_t parameters(uint64_t settings, uint32_t &count) {
    const uint64_t c = word(settings + 0x28), list = c ? word(c + 0x10) : 0, items = list ? word(list + 0x10) : 0;
    count = list ? half(list + 0x18) : 0;
    return items && count <= half(items + 0x18) ? items + 0x20 : 0;
}
template<class F> inline bool eachPair(uint64_t manager, uint64_t layer, F &&f) {
    const uint64_t list = word(manager + 0x28), dictionary = word(layer + 0xa0);
    if (!list || !dictionary) return false;
    const uint64_t items = word(list + 0x10), entries = word(dictionary + 0x18);
    const uint32_t number = half(list + 0x18), used = half(dictionary + 0x20);
    if (!items || !entries || number > half(items + 0x18) || used > half(entries + 0x18)) return false;
    uint32_t hint = 0;
    for (uint32_t i = 0; i < number; ++i) {
        const uint64_t base = word(items + 0x20 + 8 * uint64_t(i));
        const uint64_t target = base ? targetOf(entries, used, word(base), hint) : 0;
        if (!target) return false;
        uint32_t n, t;
        const uint64_t from = parameters(base, n), to = parameters(target, t);
        if (!from || !to || n != t) return false;
        for (uint32_t j = 0; j < n; ++j) {
            const uint64_t a = word(to + 8 * uint64_t(j)), b = word(from + 8 * uint64_t(j));
            if (!a || !b || word(a) != word(b) || !f(a, b, kind(word(b)))) return false;
        }
    }
    return true;
}
inline bool sampledAlready(uint64_t parameter, int32_t frame) {
    const uint64_t spline = word(parameter + 0x18);
    return !spline || *at<int32_t>(spline + 0x30) == frame || (samples(spline) && same(slot(spline), spline));
}
inline Memory *replaceData(State &s, addr_t pc, Memory *m) {
    const uint64_t manager = s.gpr.x0.qword, layer = s.gpr.x1.qword;
    if (!manager || !layer || !renderedFrameCount || !cast_checks::ready()) return GAME_SUB(83ccd3d0)(s, pc, m);
    const int32_t frame = renderedFrameCount();
    // Nothing is written until everything is known to be one of these.
    if (frame <= 0 || !eachPair(manager, layer, [&](uint64_t, uint64_t b, const Kind &k) { return k.bytes && (!k.spline || sampledAlready(b, frame)); })) {
        // The original samples every curve that was not sampled in this frame yet: those samples are worth keeping.
        uint64_t fresh[64];
        size_t count = 0;
        eachPair(manager, layer, [&](uint64_t, uint64_t b, const Kind &k) {
            if (k.spline && count < 64)
                if (const uint64_t spline = word(b + 0x18); spline && *at<int32_t>(spline + 0x30) != frame) fresh[count++] = spline;
            return true;
        });
        const uint64_t to = s.gpr.x30.qword, sp = s.gpr.sp.qword;
        m = GAME_SUB(83ccd3d0)(s, pc, m);
        if (s.gpr.pc.qword == to && s.gpr.sp.qword == sp)
            for (size_t i = 0; i < count; ++i) if (*at<int32_t>(fresh[i] + 0x30) == frame) remember(fresh[i]);
        return m;
    }
    eachPair(manager, layer, [&](uint64_t a, uint64_t b, const Kind &k) {
        copy(at<char>(a + k.at), at<char>(b + k.at), k.bytes);
        if (k.spline)
            if (const uint64_t spline = word(b + 0x18); spline && *at<int32_t>(spline + 0x30) != frame) restore(slot(spline), spline, frame);
        return true;
    });
    return back(s, m);
}

inline void install() {
    if (const auto engine = reinterpret_cast<const unsigned char *>(GetModuleHandleW(L"UnityPlayer.dll"))) {
        // Time.renderedFrameCount: sub rsp,28h; call GetTimeManager; mov eax,[rax+0D0h]
        const auto f = engine + 0x98c3d0;
        if (f[0] == 0x48 && f[1] == 0x83 && f[2] == 0xec && f[3] == 0x28 && f[4] == 0xe8 && f[9] == 0x8b && f[10] == 0x80 && half(uint64_t(f + 11)) == 0xd0)
            renderedFrameCount = reinterpret_cast<int32_t(*)()>(const_cast<unsigned char *>(f));
    }
    recomp::AddGuestDirectEntry(GAME_PC(83cd4148), cache);
    recomp::AddGuestDirectEntry(GAME_PC(843aeff4), curveTexture);
    recomp::AddGuestDirectEntry(GAME_PC(83ccd3d0), replaceData);
}
}

#pragma once
#include <cstdint>
#include <cstring>
#include <windows.h>
#ifndef __arm64ec__
#include <emmintrin.h>
#endif

// Unity looks up every property of every material it draws by comparing names one by one, in the
// object's sheet and then the material's. This is the same search, four names at a time.
namespace engine_lookup {
#ifdef __arm64ec__
inline void install() {} // the engine is emulated there, and keeps its own search
#else
struct Found { const char *data; int32_t at, count, where, unused; };
inline int find(const int32_t *names, int32_t from, int32_t to, int32_t name) {
    int64_t i = from;
    const __m128i wanted = _mm_set1_epi32(name);
    for (; i + 4 <= to; i += 4)
        if (const int hit = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i *>(names + i)), wanted))))
            return int(i) + __builtin_ctz(hit);
    for (; i < to; ++i)
        if (names[i] == name) return int(i);
    return -1;
}
template<class T> inline T field(const char *at, int offset) { T v; std::memcpy(&v, at + offset, sizeof v); return v; }
// A property sheet: the names' borders by kind 0x10, names 0x30, values 0x50 and their number 0x40, data 0x70.
inline bool sheet(Found *out, const char *s, int32_t name, int64_t kind, int where) {
    if (!field<uint64_t>(s, 0x40)) return false;
    const int i = find(field<const int32_t *>(s, 0x30), field<int32_t>(s, 0x10 + 4 * kind), field<int32_t>(s, 0x14 + 4 * kind), name);
    if (i < 0) return false;
    const uint32_t v = field<const uint32_t *>(s, 0x50)[i];
    *out = {field<const char *>(s, 0x70) + (v & 0xfffff), int32_t(v & 0xfffff), int32_t(v >> 20 & 0x3ff), where, 0};
    return true;
}
inline Found *lookup(Found *out, const char *object, const char *material, int32_t name, int32_t kind, const char *otherwise) {
    if (!sheet(out, object, name, kind, 0) && !sheet(out, material, name, kind, 1)) *out = {otherwise, -1, 1, 4, 0};
    return out;
}
inline void install() {
    char *const engine = reinterpret_cast<char *>(GetModuleHandleW(L"UnityPlayer.dll"));
    if (!engine) return;
    // The start of the original search. An engine file that differs here keeps its own.
    static constexpr unsigned char original[] = {
        0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,
        0xfa,0x49,0x8b,0xf0,0x48,0x63,0x54,0x24,0x50,0x48,0x8b,0xd9,0x48,0x83,0x7f,0x40,0x00};
    char *const at = engine + 0x8000b0;
    if (std::memcmp(at, original, sizeof original)) return;
    unsigned char jump[14] = {0xff, 0x25, 0, 0, 0, 0}; // jmp [rip+0], then the address
    const auto to = &lookup;
    std::memcpy(jump + 6, &to, sizeof to);
    DWORD old;
    if (!VirtualProtect(at, sizeof jump, PAGE_EXECUTE_READWRITE, &old)) return;
    std::memcpy(at, jump, sizeof jump);
    VirtualProtect(at, sizeof jump, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, sizeof jump);
}
#endif
}

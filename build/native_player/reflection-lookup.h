#pragma once
#include "../../game/guest.h"
#include "../../runtime/cooperative_poll.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string_view>

// Global 3.7.1's IL2CPP type table. Reflection queries in animation and UI
// repeatedly compare the same types along long hash probe chains. The caller
// still owns the table lock, computes the hash and reads the managed result.
// Hint only a bucket number, never an object, metadata or storage pointer.
extern "C" Memory *GAME_SUB(825a19fc)(State &, addr_t, Memory *);
extern "C" Memory *GAME_SUB(82586818)(State &, addr_t, Memory *);
extern "C" Memory *GAME_SUB(8257c728)(State &, addr_t, Memory *);
extern "C" Memory *GAME_SUB(8477089c)(State &, addr_t, Memory *);
extern "C" Memory *GAME_SUB(825858a8)(State &, addr_t, Memory *);
namespace reflection_lookup {
// ClassType.OnAfterDeserialize resolves the same assembly-qualified names
// for many battle components. IL2CPP walks the image from the first type
// each time. Remember just a definition index from a successful exact lookup.
constexpr addr_t findClass = GAME_PC(8257c728);
constexpr addr_t classReturn = GAME_PC(825787c4);
constexpr addr_t typeTable = GAME_PC(879a5ef0);
constexpr addr_t fromHandle = GAME_PC(8477089c);
constexpr addr_t handleReady = GAME_PC(8799c8d2);
constexpr addr_t systemType = GAME_PC(87360478);

// Component registration asks for System.Type for each receiver. The class
// and value-type branches of Class::FromIl2CppType read the definition
// index. A populated slot lets us go straight to the VM's locked lookup
// with the canonical byval_arg. Never cache a managed Type object.
inline Memory *handle(State &s, addr_t pc, Memory *m) {
    auto fallback = [&] { return GAME_SUB(8477089c)(s, pc, m); };
    auto ptr = [m](addr_t p) { return __remill_read_memory_64(m, p); };
    const auto type = s.gpr.x0.qword;
    if (!type || __bunker_guest_poll_requested() ||
        !(__remill_read_memory_8(m, handleReady) & 1)) return fallback();
    const auto kind = __remill_read_memory_8(m, type + 10);
    if (kind != 0x11 && kind != 0x12) return fallback();
    const auto slot = ptr(systemType), system = slot ? ptr(slot) : 0;
    if (!system || ((__remill_read_memory_8(m, system + 0x12f) & 2) &&
                    !__remill_read_memory_32(m, system + 0xe0))) return fallback();
    const auto index = __remill_read_memory_32(m, type);
    const auto table = ptr(typeTable);
    if (!table || index > INT32_MAX) return fallback();
    const auto klass = ptr(table + 8ull * index);
    if (!klass) return fallback();
    s.gpr.x0.qword = klass + 0x20;
    return GAME_SUB(825858a8)(s, GAME_PC(825858a8), m);
}

inline Memory *byName(State &s, addr_t pc, Memory *memory) {
    const auto image = s.gpr.x0.qword, name = s.gpr.x1.qword;
    auto read = [memory](addr_t p) { return __remill_read_memory_64(memory, p); };
    // Leave case folding, nested names and other callers to the original.
    if (s.gpr.x30.qword != classReturn || (s.gpr.x2.qword & 1) || !image || !name ||
        __bunker_guest_poll_requested() || read(name + 0xd0) != read(name + 0xd8))
        return GAME_SUB(8257c728)(s, pc, memory);

    // TypeNameParseInfo starts with two Android libc++ strings (inline or long).
    auto chars = [&](addr_t p) {
        return reinterpret_cast<const char *>((read(p) & 1) ? read(p + 16) : p + 1);
    };
    const auto ns = chars(name), type = chars(name + 24);
    const auto first = __remill_read_memory_32(memory, image + 0x18);
    const auto count = __remill_read_memory_32(memory, image + 0x1c);
    static std::array<std::atomic<uint32_t>, 256> hints{};
    auto &hint = hints[(std::hash<std::string_view>{}(type) ^ first) % hints.size()];
    const uint32_t index = hint.load(std::memory_order_relaxed) - 1;
    // Validate against the live VM table, including on collisions. Forwarded
    // types are outside the defining image's range and stay on the slow path.
    if (index - first < count) {
        const auto table = read(typeTable);
        const auto klass = table ? read(table + 8ull * index) : 0;
        if (klass && read(klass) == image && !read(klass + 0x50) &&
            !std::strcmp(type, reinterpret_cast<const char *>(read(klass + 0x10))) &&
            !std::strcmp(ns, reinterpret_cast<const char *>(read(klass + 0x18)))) {
            s.gpr.x0.qword = klass;
            s.gpr.pc.qword = classReturn;
            return memory;
        }
    }
    auto *result = GAME_SUB(8257c728)(s, pc, memory);
    const auto klass = s.gpr.x0.qword;
    if (s.gpr.pc.qword == classReturn && klass && read(klass) == image) {
        const auto definition = __remill_read_memory_32(memory, klass + 0x20); // byval_arg.data
        if (definition - first < count) hint.store(definition + 1, std::memory_order_relaxed);
    }
    return result;
}

constexpr addr_t findBucket = GAME_PC(825a19fc);
constexpr addr_t lookupReturn = GAME_PC(825a199c);
constexpr addr_t findReflectionType = GAME_PC(82586818);
constexpr addr_t reflectionReturn = GAME_PC(825858ec);

inline std::atomic<uint32_t> &bucketHint(addr_t type) {
    static std::array<std::atomic<uint32_t>, 1024> hints{};
    return hints[((type >> 3) ^ (type >> 13) ^ (type >> 23)) % hints.size()];
}

// Validate on every hit. The table can grow or reuse a slot, and the VM
// also accepts structurally equal types that have different addresses.
inline addr_t matchingBucket(Memory *m, addr_t table, addr_t type, uint32_t index) {
    if (index == UINT32_MAX || index >= __remill_read_memory_64(m, table + 0x50)) return 0;
    const auto buckets = __remill_read_memory_64(m, table + 0x48);
    const auto entry = buckets + uint64_t(index) * 24;
    if (!buckets || __remill_read_memory_32(m, entry) || __remill_read_memory_64(m, entry + 8) != type)
        return 0;
    return entry;
}

// Wave setup repeatedly asks for System.Type while adding components.
// This caller already holds the reflection lock. Resolve known types before
// hashing them again, reading the result from the current GC root array.
inline Memory *reflectionType(State &s, addr_t pc, Memory *m) {
    const auto table = s.gpr.x0.qword, key = s.gpr.x1.qword, out = s.gpr.x2.qword;
    if (s.gpr.x30.qword != reflectionReturn || __bunker_guest_poll_requested() || !table || !key || !out)
        return GAME_SUB(82586818)(s, pc, m);
    const auto type = __remill_read_memory_64(m, key);
    const auto index = bucketHint(type).load(std::memory_order_relaxed) - 1;
    const auto entry = type ? matchingBucket(m, table, type, index) : 0;
    if (!entry) return GAME_SUB(82586818)(s, pc, m);
    const auto values = __remill_read_memory_64(m, table + 0x78);
    if (!values) return GAME_SUB(82586818)(s, pc, m);
    const auto slot = __remill_read_memory_64(m, entry + 0x10);
    m = __remill_write_memory_64(m, out, __remill_read_memory_64(m, values + slot * 8));
    s.gpr.x0.qword = 1;
    s.gpr.pc.qword = reflectionReturn;
    return m;
}

inline Memory *find(State &s, addr_t pc, Memory *memory) {
    const auto table = s.gpr.x0.qword, key = s.gpr.x1.qword;
    // Restrict this to the read-only find in sub_825a194c and real type
    // keys. Insertions and the empty/deleted key tags use the original.
    if (s.gpr.x30.qword != lookupReturn || __bunker_guest_poll_requested() ||
        !table || !key || __remill_read_memory_32(memory, key))
        return GAME_SUB(825a19fc)(s, pc, memory);
    const auto type = __remill_read_memory_64(memory, key + 8);
    if (!type) return GAME_SUB(825a19fc)(s, pc, memory);

    auto &hint = bucketHint(type);
    const uint32_t index = hint.load(std::memory_order_relaxed) - 1;
    if (matchingBucket(memory, table, type, index)) {
        s.gpr.x0.qword = index;
        s.gpr.x1.qword = UINT64_MAX; // found, no insertion slot
        s.gpr.pc.qword = lookupReturn;
        return memory;
    }
    auto *result = GAME_SUB(825a19fc)(s, pc, memory);
    if (s.gpr.pc.qword == lookupReturn && s.gpr.x1.qword == UINT64_MAX && s.gpr.x0.qword < UINT32_MAX)
        hint.store(uint32_t(s.gpr.x0.qword) + 1, std::memory_order_relaxed);
    return result;
}
}

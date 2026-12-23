// Model the 3.7.1 image, class and TypeNameParseInfo fields the fast path reads.
#include "../../native_player/reflection-lookup.h"
#include <cassert>

namespace {
using namespace reflection_lookup;
addr_t table[8], result;
unsigned calls;
bool pending;
uint8_t handleInitialized;
addr_t typeSlot;
unsigned resolved;

struct String {
    char bytes[24]{};
    void set(const char *text) {
        auto n = std::strlen(text);
        if (n <= 22) {
            bytes[0] = char(n * 2);
            std::memcpy(bytes + 1, text, n + 1);
        } else {
            bytes[0] = 1;
            std::memcpy(bytes + 16, &text, sizeof(text));
        }
    }
};
struct Name {
    String ns, type;
    char unused[0xd0 - 48]{};
    addr_t begin{}, end{};
};
}

extern "C" uint32_t __bunker_guest_poll_requested() { return pending; }
extern "C" uint8_t __remill_read_memory_8(Memory *, addr_t address) {
    return address == handleReady ? handleInitialized : *reinterpret_cast<uint8_t *>(address);
}
extern "C" uint64_t __remill_read_memory_64(Memory *, addr_t address) {
    if (address == typeTable) return addr_t(table);
    if (address == systemType) return addr_t(&typeSlot);
    uint64_t value;
    std::memcpy(&value, reinterpret_cast<void *>(address), sizeof(value));
    return value;
}
extern "C" uint32_t __remill_read_memory_32(Memory *, addr_t address) {
    uint32_t value;
    std::memcpy(&value, reinterpret_cast<void *>(address), sizeof(value));
    return value;
}
extern "C" Memory *__remill_write_memory_64(Memory *m, addr_t address, uint64_t value) {
    std::memcpy(reinterpret_cast<void *>(address), &value, sizeof(value));
    return m;
}
extern "C" Memory *GAME_SUB(82586818)(State &, addr_t pc, Memory *memory) {
    assert(pc == findReflectionType);
    ++calls;
    return memory;
}
extern "C" Memory *GAME_SUB(8477089c)(State &, addr_t pc, Memory *memory) {
    assert(pc == fromHandle);
    ++calls;
    return memory;
}
extern "C" Memory *GAME_SUB(825858a8)(State &s, addr_t pc, Memory *memory) {
    assert(pc == GAME_PC(825858a8) && s.gpr.x0.qword == table[4]+0x20);
    ++resolved;
    s.gpr.pc.qword = s.gpr.x30.qword;
    return memory;
}
extern "C" Memory *GAME_SUB(8257c728)(State &s, addr_t pc, Memory *memory) {
    assert(pc == findClass);
    ++calls;
    s.gpr.x0.qword = result;
    s.gpr.pc.qword = s.gpr.x30.qword;
    return memory;
}

int main() {
    uint32_t image[8]{};
    image[6] = 2;
    image[7] = 4;
    const char *ns = "Adam.Framework.Gameplay.Paradigm";
    Name name;
    name.ns.set(ns);
    name.type.set("DataStructure");
    addr_t klass[11]{addr_t(image), 0, addr_t("DataStructure"), addr_t(ns), 4};
    table[4] = addr_t(klass);
    uint8_t system[0x130]{};
    typeSlot = addr_t(system);
    struct Type { uint32_t index; uint8_t pad[6],kind; } handleType{4,{},0x12};
    auto resolveHandle = [&](bool fast) {
        State s{};
        s.gpr.x0.qword = addr_t(&handleType);
        s.gpr.x30.qword = 0x1234;
        auto a = resolved, b = calls;
        handle(s, fromHandle, nullptr);
        assert(resolved == a+fast && calls == b+!fast);
        if (fast) assert(s.gpr.pc.qword == 0x1234);
    };
    resolveHandle(false);
    handleInitialized = 1;
    resolveHandle(true);
    handleType.kind = 0x11;
    resolveHandle(true);
    pending = true;
    resolveHandle(false);
    pending = false;
    system[0x12f] = 2;
    resolveHandle(false);
    system[0xe0] = 1;
    resolveHandle(true);
    handleType.index = 5;
    resolveHandle(false);
    handleType.index = UINT32_MAX;
    resolveHandle(false);
    handleType.kind = 0x15;
    handleType.index = 4;
    resolveHandle(false);
    auto lookup = [&](bool hit, bool fold = false, addr_t caller = classReturn) {
        State s{};
        s.gpr.x0.qword = addr_t(image);
        s.gpr.x1.qword = addr_t(&name);
        s.gpr.x2.qword = fold;
        s.gpr.x30.qword = caller;
        const unsigned before = calls;
        byName(s, findClass, nullptr);
        assert(s.gpr.pc.qword == caller && s.gpr.x0.qword == result);
        assert(calls == before + !hit);
    };
    lookup(false); // misses are never cached
    result = table[4];
    lookup(false);
    lookup(true);
    lookup(false, true);
    lookup(false, false, classReturn + 4);
    pending = true;
    lookup(false);
    pending = false;
    name.end = 24;
    lookup(false);
    name.end = 0;
    result = 0;
    name.ns.set("Other");
    lookup(false);
    name.ns.set(ns);
    klass[10] = 1; // nested class
    lookup(false);
    klass[10] = 0;
    image[7] = 2; // hint no longer in this image
    lookup(false);
    image[7] = 4;
    table[4] = 0;
    lookup(false);
    addr_t moved[11]{addr_t(image), 0, addr_t("Different"), addr_t(ns), 4};
    table[4] = addr_t(moved);
    lookup(false);
    moved[2] = klass[2];
    result = table[4];
    lookup(true); // return the current class, never the old address

    addr_t type = 0x4100;
    addr_t roots[2]{0x100, 0x200}, buckets[6]{0, 0, 0, 0, type, 1}, map[16]{};
    map[9] = addr_t(buckets);
    map[10] = 2;
    map[15] = addr_t(roots);
    bucketHint(type).store(2);
    auto resolve = [&](addr_t expected, addr_t caller = reflectionReturn) {
        State s{};
        addr_t out = 0;
        s.gpr.x0.qword = addr_t(map);
        s.gpr.x1.qword = addr_t(&type);
        s.gpr.x2.qword = addr_t(&out);
        s.gpr.x30.qword = caller;
        const auto before = calls;
        reflectionType(s, findReflectionType, nullptr);
        assert(calls == before + !expected && out == expected);
        if (expected) assert(s.gpr.pc.qword == reflectionReturn && s.gpr.x0.qword == 1);
    };
    resolve(0x200);
    buckets[5] = 0;
    resolve(0x100);
    roots[0] = 0x300;
    resolve(0x300);
    resolve(0, 0x1234);
    pending = true;
    resolve(0);
    pending = false;
    buckets[3] = 1;
    resolve(0); // deleted
    buckets[3] = 0;
    buckets[4] = 0x8000;
    resolve(0); // reused
    buckets[4] = type;
    map[10] = 1;
    resolve(0); // resized
}

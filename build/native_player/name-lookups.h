#pragma once
#include <atomic>
#include <cstdint>
#include <string>

// The add-ons ask for classes, fields and methods by name every time they look around, over
// every assembly. The game's metadata never changes, so each question goes to it once,
// whether or not there was an answer.
namespace name_lookups {
using P = void *;
struct Entry { uint64_t hash; P owner; int kind, count; P value; std::string first, second; };
static std::atomic<const Entry *> table[4096]; // entries are never taken away
static uint64_t mix(uint64_t h, const char *s) {
    for (; *s; ++s) h = (h ^ static_cast<unsigned char>(*s)) * 0x100000001b3;
    return h ^ (h >> 29);
}
template<class Ask> static P find(int kind, P owner, const char *first, const char *second, int count, Ask ask) {
    if (!owner || !first || !second) return ask();
    const uint64_t h = mix(mix((uintptr_t(owner) * 0x9e3779b97f4a7c15) ^ uint64_t(kind * 4099 + count), first) + 1, second);
    for (unsigned i = 0; i < 4; ++i) {
        auto &slot = table[(h + i) & 4095];
        const Entry *entry = slot.load(std::memory_order_acquire);
        if (!entry) {
            const P value = ask();
            const auto made = new Entry{h, owner, kind, count, value, first, second};
            if (!slot.compare_exchange_strong(entry, made, std::memory_order_acq_rel)) delete made;
            return value;
        }
        if (entry->hash == h && entry->owner == owner && entry->kind == kind && entry->count == count && entry->first == first && entry->second == second)
            return entry->value;
    }
    return ask();
}
}

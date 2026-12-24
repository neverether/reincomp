// engine-lookup.h and name-lookups.h must find what the slower searches they stand in for find.
//   g++ -std=c++17 -O2 -static build/native_player/tests/lookups.cpp
#include "../engine-lookup.h"
#include "../name-lookups.h"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <thread>
#include <vector>

[[noreturn]] static void fail(const char *what) { std::fprintf(stderr, "lookups: %s\n", what); std::exit(1); }

// A property sheet as the engine lays it out, with its properties sorted by kind but not by name.
struct Sheet {
    alignas(8) char bytes[0x78]{};
    std::vector<int32_t> names;
    std::vector<uint32_t> values;
    char data[8];
    template<class T> void set(int offset, T value) { std::memcpy(bytes + offset, &value, sizeof value); }
    Sheet(std::mt19937 &rng, bool empty) {
        int32_t border = 0;
        for (int kind = 0; kind < 5; ++kind) {
            set(0x10 + 4 * kind, border);
            if (!empty) border += int32_t(rng() % 14);
        }
        set(0x10 + 4 * 5, border);
        for (int32_t i = 0; i < border; ++i) names.push_back(int32_t(rng() % 60)), values.push_back(rng() & 0x3fffffff);
        set(0x30, names.data());
        set(0x50, values.data());
        set(0x40, uint64_t(border));
        set(0x70, static_cast<const char *>(data));
    }
};

int main() {
    std::mt19937 rng(5);
#ifndef __arm64ec__
    size_t found = 0;
    for (int round = 0; round < 4000; ++round) {
        const Sheet object(rng, round % 5 == 0), material(rng, round % 7 == 0);
        const char otherwise[4]{};
        for (int32_t kind = 0; kind < 5; ++kind) for (int32_t name = 0; name < 60; ++name) {
            engine_lookup::Found wanted{otherwise, -1, 1, 4, 0}, got;
            const Sheet *sheets[] = {&object, &material};
            for (int s = 0; s < 2 && wanted.where == 4; ++s) {
                int32_t from, to;
                std::memcpy(&from, sheets[s]->bytes + 0x10 + 4 * kind, 4);
                std::memcpy(&to, sheets[s]->bytes + 0x14 + 4 * kind, 4);
                for (int32_t i = from; i < to; ++i) if (sheets[s]->names[i] == name) {
                    const uint32_t v = sheets[s]->values[i];
                    wanted = {sheets[s]->data + v % (1 << 20), int32_t(v % (1 << 20)), int32_t(v >> 20), s, 0};
                    ++found;
                    break;
                }
            }
            if (engine_lookup::lookup(&got, object.bytes, material.bytes, name, kind, otherwise) != &got || std::memcmp(&got, &wanted, sizeof got))
                fail("another property than the engine finds");
        }
    }
    if (found < 10000) fail("hardly any property was found");
#endif

    // Threads ask for the same names at once, more of them than the table keeps. Every third has no answer.
    std::atomic<size_t> asked{0}, wrong{0};
    static char owners[8];
    const auto answer = [](int kind, int owner, int n, int count) {
        return n % 3 ? reinterpret_cast<void *>(uintptr_t(1 + kind + 10 * owner + 100 * count + 1000 * n)) : nullptr;
    };
    const auto ask = [&](unsigned seed) {
        std::mt19937 mine(seed);
        for (int i = 0; i < 200000; ++i) {
            const int kind = int(mine() % 3), owner = int(mine() % 8), n = int(mine() % 100), count = int(mine() % 4) - 1;
            const std::string first = "Name" + std::to_string(n), second = "Space" + std::to_string(n / 7);
            if (name_lookups::find(kind, owners + owner, first.c_str(), second.c_str(), count, [&] { ++asked; return answer(kind, owner, n, count); }) !=
                answer(kind, owner, n, count)) ++wrong;
        }
    };
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < 4; ++i) threads.emplace_back(ask, i);
    for (auto &t : threads) t.join();
    if (wrong) fail("a name got another's answer");
    if (asked > 700000) fail("hardly any answer was kept");
    // Questions without an owner or a name are not kept: they are for the game to reject.
    for (int i = 0; i < 2; ++i) if (name_lookups::find(0, nullptr, "a", "b", 0, [&] { return static_cast<void *>(owners + i); }) != owners + i) fail("kept an answer without an owner");
    std::printf("lookups: the same answers\n");
}

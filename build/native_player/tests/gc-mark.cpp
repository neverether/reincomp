// gc-mark.h must mark exactly the objects that a collector following one reference after the other marks. This
// builds the collector's tables at the game's addresses, fills a heap with random objects of every kind, and
// compares the marks, counts and lists of false pointers with a plain single-threaded walk.
//   g++ -std=c++17 -O2 -static -DADDRESS_SIZE_BITS=64 -Ithird_party/remill-include build/native_player/tests/gc-mark.cpp
#include "../gc-mark.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

using namespace gc_mark;
[[noreturn]] static void fail(const char *what) { std::fprintf(stderr, "gc mark: %s\n", what); std::exit(1); }

// The runtime's side: which function replaces the collector's, and calls into the game's own procedures.
static recomp::Entry replaced;
namespace recomp { void AddGuestDirectEntry(addr_t, Entry entry) { replaced = entry; } }
extern "C" Memory *GAME_SUB(825adcf4)(State &, addr_t, Memory *) { fail("the original was called"); }
static unsigned procedures;
extern "C" Memory *__bunker_guest_call(State &s, addr_t procedure, Memory *m, uint64_t, uint64_t, recomp::Entry) noexcept {
    if (procedure != 0x1234) fail("another procedure than the object names");
    // Pushes the object as two ranges: its first words, and those from the word given with it.
    const u64 start = s.gpr.x0.qword, words = s.gpr.x3.qword;
    u64 top = s.gpr.x1.qword;
    at<Entry>(top += 16) = {start, 16};
    at<Entry>(top += 16) = {start + 8 * words, 16};
    if (top >= s.gpr.x2.qword) fail("the procedure's stack is too small");
    s.gpr.x0.qword = top;
    ++procedures;
    return m;
}

static std::mt19937_64 rng(3);
static u64 pick(u64 n) { return rng() % n; }
constexpr u64 Blocks = 6000, Block = 4096;
struct Header { u64 a[2], block; uint8_t b, flags, c[6]; u64 size, descr, map, marks, bits[5]; };
static_assert(offsetof(Header, block) == 0x10 && offsetof(Header, flags) == 0x19 && offsetof(Header, size) == 0x20 &&
              offsetof(Header, descr) == 0x28 && offsetof(Header, map) == 0x30 && offsetof(Header, marks) == 0x38 && offsetof(Header, bits) == 0x40);
struct Index { u64 block[1024], a[2], key, next; };
static_assert(offsetof(Index, key) == 0x2010 && offsetof(Index, next) == 0x2018);
constexpr size_t ListBytes = 0x8000 * 8;

static char *heap;
static std::vector<Header> headers;
static std::vector<Index> indexes;
static uint16_t maps[10][256]; // for objects of 1 << i sixteen bytes, and the last for large ones
static std::vector<u64> lists[4];
static u64 types[3];

static Header *headerAt(u64 block) { return &headers[(block - u64(heap)) / Block]; }

// A plain walk with the collector's rules. Its marks go into tables of its own.
struct Walk {
    std::vector<Header> headers = ::headers;
    std::vector<u64> normal = lists[1], stack = lists[3];
    std::vector<Entry> todo;
    unsigned procedures = 0;
    bool interior = false;

    void falsePointer(u64 p, bool known) {
        const u64 word = p >> 18 & 0x7fff, bit = u64(1) << (p >> 12 & 63);
        if (interior) { if (!known || lists[2][word] & bit) stack[word] |= bit; }
        else if (at<uint8_t>(listedOffsets + (p & 7)) && (!known || lists[0][word] & bit)) normal[word] |= bit;
    }
    void value(u64 p) {
        const u64 start = u64(heap), end = start + Blocks * Block;
        if (p < at<u64>(GAME_PC64(87984ba8)) || p >= at<u64>(GAME_PC64(879a67b8))) return;
        // Plausible is a little more than the heap.
        if (p < start || p >= end || !headers[(p - start) / Block].flags) { falsePointer(p, false); return; }
        u64 first = (p - start) / Block;
        if (headers[first].flags == 255) {
            if (!interior) return;
            while (headers[first].flags == 255) --first;
            const Header &h = headers[first];
            if (h.flags & 1) return;
            if (h.flags & 4 || p - (start + first * Block) >= h.size) { falsePointer(p, true); return; }
        }
        Header &h = headers[first];
        if (h.flags & 4) { falsePointer(p, true); return; }
        u64 object, offset;
        if (h.flags & 0x20) {
            object = start + first * Block;
            offset = p - object;
            // Only an address in the first block is held against the table.
            if (offset < Block && !at<uint8_t>(validOffsets + offset)) { falsePointer(p, true); return; }
        } else {
            offset = p % h.size;
            object = p - offset;
            if (offset && !at<uint8_t>(validOffsets + offset)) { falsePointer(p, true); return; }
        }
        const u64 granule = h.flags & 0x20 ? 0 : (object & 0xfff) >> 4;
        if (h.bits[granule / 64] >> (granule % 64) & 1) return;
        h.bits[granule / 64] |= u64(1) << (granule % 64);
        ++h.marks;
        if (h.descr) todo.push_back({object, h.descr});
    }
    void object(Entry e) {
        u64 d = e.descr;
        while ((d & 3) == 3) {
            const u64 type = at<u64>(e.start);
            if (int64_t(d) < 0 && !type) return;
            d = int64_t(d) < 0 ? at<u64>(type - 13 - d) : at<u64>(e.start + d - 3);
            if (!d) return;
        }
        if ((d & 3) == 0) for (u64 i = 0; i + 8 <= d; i += 8) value(at<u64>(e.start + i));
        else if ((d & 3) == 1) { for (int i = 0; i < 62; ++i) if (d >> (63 - i) & 1) value(at<u64>(e.start + 8 * i)); }
        else {
            ++procedures;
            for (u64 from : {u64(0), d >> 8}) for (u64 i = 0; i < 2; ++i) value(at<u64>(e.start + 8 * (from + i)));
        }
    }
    void run(const std::vector<Entry> &roots) {
        todo = roots;
        while (!todo.empty()) { const Entry e = todo.back(); todo.pop_back(); object(e); }
    }
};

static void fill(int round) {
    headers.assign(Blocks, Header{});
    for (u64 b = 0; b < Blocks;) {
        Header &h = headers[b];
        h.block = u64(heap) + b * Block;
        const u64 kind = pick(20);
        u64 blocks = 1;
        if (kind == 0) { ++b; continue; } // no block at all
        if (kind < 4) {
            blocks = std::min<u64>(1 + pick(12), Blocks - b);
            h.flags = uint8_t(0x20 | (pick(4) ? 0 : 1) | (pick(8) ? 0 : 4));
            h.size = blocks * Block - 16 * pick(100);
            h.map = u64(maps[9]);
        } else {
            const u64 log = pick(8);
            h.flags = uint8_t(0x40 | (pick(12) ? 0 : 4));
            h.size = 16u << log;
            h.map = u64(maps[log]);
        }
        const u64 words = h.size / 8;
        switch (pick(8)) {
            case 0: h.descr = 0; break; // holds no references
            case 1: case 2: h.descr = h.size; break;
            case 3: case 4: h.descr = ((rng() << 2) | 1) & (words < 62 ? ~(~u64(0) >> words) | 1 : ~u64(0)); break;
            case 5: h.descr = words >= 4 ? pick(words - 1) << 8 | 1 << 2 | 2 : h.size; break;
            case 6: h.descr = u64(-(8 + 13)); break;       // the type says it
            default: h.descr = words >= 4 ? 8 + 3 : h.size; // the object's second word says it
        }
        for (u64 i = 1; i < blocks; ++i) headers[b + i].flags = 255;
        b += blocks;
    }
    // Values: mostly references, some into the middle of things, some that only look like one.
    for (u64 b = 0; b < Blocks; ++b) for (u64 w = 0; w < Block / 8; ++w) {
        u64 v = 0;
        if (!pick(3)) {
            const u64 block = u64(heap) + pick(Blocks) * Block;
            const Header &h = *headerAt(block);
            v = block + pick(Block / 16) * 16;
            if (h.flags && h.flags != 255 && pick(8)) v = h.flags & 0x20 ? block : block + pick(Block / h.size) * h.size;
            if (!pick(16)) v += pick(16);
        } else if (!pick(20)) v = u64(heap) - 0x40000 + pick(Blocks * Block + 0x80000);
        else if (!pick(20)) v = rng();
        at<u64>(u64(heap) + b * Block + w * 8) = v;
    }
    for (u64 b = 0; b < Blocks; ++b) {
        const Header &h = headers[b];
        if (!h.flags || h.flags == 255 || (h.descr & 3) != 3) continue;
        for (u64 o = h.block, end = h.flags & 0x20 ? o + 1 : o + Block; o < end; o += h.size) {
            if (int64_t(h.descr) < 0) at<u64>(o) = pick(9) ? types[pick(3)] : 0;
            else at<u64>(o + 8) = pick(5) ? h.size / 2 : 0;
        }
    }
    for (Index &i : indexes) std::memset(i.block, 0, sizeof i.block);
    for (u64 b = 0, first = 0; b < Blocks; ++b) {
        const u64 block = u64(heap) + b * Block;
        u64 entry = 0;
        if (headers[b].flags == 255) entry = 1 + pick(b - first); // any number of blocks back that stays inside
        else if (headers[b].flags) { first = b; entry = u64(&headers[b]); }
        for (Index &i : indexes) if (i.key == block >> 22) i.block[block >> 12 & 0x3ff] = entry;
    }
    for (int i = 0; i < 4; ++i) { lists[i].assign(0x8000, 0); if (!(i & 1)) for (u64 &w : lists[i]) w = rng() & rng(); }
    at<uint32_t>(GAME_PC64(87984b38)) = round & 1;
}

int main() {
    // The tables' places in the game's data.
    const u64 low = GAME_PC64(87984b38) & ~u64(0xffff), high = topIndex + 0x4000;
    if (VirtualAlloc(reinterpret_cast<void *>(low), high - low, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) != reinterpret_cast<void *>(low))
        fail("the game's addresses are taken in this process");
    heap = static_cast<char *>(VirtualAlloc(nullptr, Blocks * Block, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    for (int log = 0; log < 9; ++log) for (int g = 0; g < 256; ++g) maps[log][g] = uint16_t(g % (1 << log));
    for (uint16_t &g : maps[9]) g = 1;
    for (u64 offset : {0, 1, 8, 16, 24}) at<uint8_t>(validOffsets + offset) = 1;
    at<uint8_t>(listedOffsets) = at<uint8_t>(listedOffsets + 1) = 1;
    at<u64>(arrays + 0xb0 + 8) = 0x1234;
    // Types with a descriptor in their second word: two references, a bitmap and none.
    static u64 type[3][3] = {{0, 16, 0}, {0, u64(5) << 61 | 1, 0}, {0, 0, 0}};
    for (int i = 0; i < 3; ++i) types[i] = u64(type[i]);
    // The index of blocks: a table by address, with chains.
    const u64 first = u64(heap) >> 22, last = (u64(heap) + Blocks * Block - 1) >> 22;
    indexes.resize(last - first + 3);
    Index &none = indexes.back();
    for (int i = 0; i < 2048; ++i) at<u64>(topIndex + 8 * i) = u64(&none);
    at<u64>(arrays + 0xa8) = u64(&none);
    none.key = ~u64(0) >> 1;
    for (u64 k = 0; k + 1 < indexes.size(); ++k) {
        Index &i = indexes[k];
        i.key = k + first;
        if (k > last - first) i.key += 2048 * 3 - (last - first + 1); // shares the first one's place in the table
        u64 &slot = at<u64>(topIndex + (i.key & 0x7ff) * 8);
        i.next = slot;
        slot = u64(&i);
    }
    at<u64>(GAME_PC64(87984ba8)) = u64(heap) - 0x40000;
    at<u64>(GAME_PC64(879a67b8)) = u64(heap) + Blocks * Block + 0x40000;

    install();
    if (!replaced) { std::printf("gc mark: this computer has too few processors for it\n"); return 0; }
    u64 marked = 0;
    static State state;
    static Entry collectorStack[4096];
    for (int round = 0; round < 24; ++round) {
        fill(round);
        for (int i = 0; i < 4; ++i) at<u64>(GAME_PC64(879a6260) + 8 * i) = u64(lists[i].data());
        // Few roots, or many: with and without the other threads.
        std::vector<Entry> roots;
        for (u64 i = round % 3 ? 3000 : 3; i--;) roots.push_back({u64(heap) + pick(Blocks * Block / 64) * 64, 64});
        Walk plain;
        plain.interior = round & 1;
        plain.run(roots);
        std::copy(roots.begin(), roots.end(), collectorStack);
        procedures = 0;
        state.gpr.x0.qword = u64(collectorStack + roots.size() - 1);
        state.gpr.x1.qword = u64(collectorStack);
        state.gpr.x30.qword = 0x5678;
        replaced(state, GAME_PC(825adcf4), nullptr);
        if (state.gpr.x0.qword != u64(collectorStack) - 16 || state.gpr.pc.qword != 0x5678) fail("did not return as the collector does");
        if (overflow) fail("a stack was too small");
        if (procedures != plain.procedures) fail("another number of procedure calls");
        for (u64 b = 0; b < Blocks; ++b) {
            if (std::memcmp(headers[b].bits, plain.headers[b].bits, sizeof headers[b].bits)) fail("different marks");
            if (headers[b].marks != plain.headers[b].marks) fail("a different count of marks");
            marked += headers[b].marks;
        }
        if (lists[1] != plain.normal || lists[3] != plain.stack) fail("different false pointers");
    }
    if (marked < 100000) fail("the heap hardly has any references");
    std::printf("gc mark: %llu objects, the same as one after the other, with %d threads\n", static_cast<unsigned long long>(marked), count);
    std::fflush(stdout);
    ExitProcess(0); // its threads wait for the next collection
}

#pragma once
#include "../../game/guest.h"
#include "../../runtime/runtime.h"
#include "../../runtime/bridge.h"
#include <atomic>
#include <cstdint>
#include <emmintrin.h>
#include <windows.h>

// The collector stops the game and then follows every reference from one thread, which mostly waits for memory.
// This does the same work (GC_mark_from) with several threads. Headers, mark bits, counts and the lists of false
// pointers are the collector's own and end up the same; only the order differs. No thread here may allocate or
// print while the game is stopped: a stopped thread can hold the lock for it.
extern "C" Memory *GAME_SUB(825adcf4)(State &, addr_t, Memory *);
namespace gc_mark {
typedef uint64_t u64;
struct Entry { u64 start, descr; };
struct Seen { u64 p, header; };
constexpr u64 arrays = GAME_PC64(87a9f980), topIndex = arrays + 0x20e4e0, validOffsets = arrays + 0x54e0, listedOffsets = arrays + 0x2b0;
constexpr u64 capacity = 8u << 20, step = 1u << 16; // entries a stack can hold, and gets at a time
constexpr int most = 5;                             // threads
template<class T> inline T &at(u64 address) { return *reinterpret_cast<T *>(address); }

// Entries [low, top): the owner works at the top, others are given the oldest ones.
struct Stack {
    Entry *entry = nullptr;
    size_t low = 0, top = 0, ready = 0;
    bool reserve() { return entry || (entry = static_cast<Entry *>(VirtualAlloc(nullptr, capacity * sizeof(Entry), MEM_RESERVE, PAGE_NOACCESS))); }
    bool grow() {
        if (ready >= capacity || !VirtualAlloc(entry + ready, step * sizeof(Entry), MEM_COMMIT, PAGE_READWRITE)) return false;
        ready += step;
        return true;
    }
    bool push(Entry e) {
        if (top == ready && !grow()) [[unlikely]] return false;
        entry[top++] = e;
        return true;
    }
};
struct alignas(128) Worker {
    Stack todo;
    Seen seen[16]{};
    Entry soon[8]{};
    unsigned seenTurn = 0, soonTurn = 0;
    u64 key = ~u64(0), index = 0; // the last piece of the block index used
    u64 objects = 0;              // marked so far
    HANDLE wake = nullptr;
};
inline Worker workers[most];
inline Stack shared, later; // work anyone can take; objects only the game's own procedures understand
inline std::atomic_flag busy = ATOMIC_FLAG_INIT;
inline std::atomic<size_t> waiting{0}; // entries in shared
inline std::atomic<int> idle{0};
inline std::atomic<bool> done{true};
inline std::atomic<int> inside{0};
inline bool overflow = false;
inline Entry *own = nullptr; // a stack for the game's own procedures
constexpr size_t ownBytes = 1u << 20;
inline int count = 1; // threads that take part
// the same for a whole collection
inline u64 least, span, nils, oldNormal, newNormal, oldStack, newStack;
inline bool interior;

struct Hold {
    Hold() { for (unsigned spins = 0; busy.test_and_set(std::memory_order_acquire);) if (++spins < 1000) _mm_pause(); else SwitchToThread(); }
    ~Hold() { busy.clear(std::memory_order_release); }
};
inline void near_(u64 p) { _mm_prefetch(reinterpret_cast<const char *>(p), _MM_HINT_T0); }

// What the index says about the block of p: 0 nothing, up to 0xfff how many blocks back it begins, else its header.
inline u64 look(Worker &w, u64 p) {
    const u64 key = p >> 22;
    if (key != w.key) {
        u64 index = at<u64>(topIndex + (key & 0x7ff) * 8);
        while (at<u64>(index + 0x2010) != key && index != nils) index = at<u64>(index + 0x2018);
        w.key = key;
        w.index = index;
    }
    return at<u64>(w.index + (p >> 12 & 0x3ff) * 8);
}
inline bool listed(u64 table, u64 p) { return at<u64>(table + (p >> 18 & 0x7fff) * 8) >> (p >> 12 & 63) & 1; }
inline void list(u64 table, u64 p) {
    if (!listed(table, p)) __atomic_fetch_or(&at<u64>(table + (p >> 18 & 0x7fff) * 8), u64(1) << (p >> 12 & 63), __ATOMIC_RELAXED);
}
[[gnu::noinline]] inline void notAnObject(Worker &w, u64 p) {
    if (interior) { if (!look(w, p) || listed(oldStack, p)) list(newStack, p); }
    else if (at<uint8_t>(listedOffsets + (p & 7)) && (!look(w, p) || listed(oldNormal, p))) list(newNormal, p);
}
// p is in a block without a header of its own
[[gnu::noinline]] inline u64 begins(Worker &w, u64 p, u64 h) {
    if (!interior) { if (!h) notAnObject(w, p); return 0; }
    if (!h) { notAnObject(w, p); return 0; }
    u64 block = p & ~u64(0xfff);
    do { block -= h << 12; h = look(w, block); } while (h <= 0xfff);
    const uint8_t flags = at<uint8_t>(h + 0x19);
    if (flags & 1) return 0;
    if (flags & 4 || int64_t(p - block) >= int64_t(at<u64>(h + 0x20))) { notAnObject(w, p); return 0; }
    return h;
}
inline void lost() { overflow = true; }
inline void push(Worker &w, Entry e) { if (!w.todo.push(e)) [[unlikely]] lost(); }

inline void mark(Worker &w, u64 p, u64 h) {
    const uint8_t flags = at<uint8_t>(h + 0x19);
    if (flags & 4) [[unlikely]] { notAnObject(w, p); return; }
    u64 granule = p >> 4 & 0xff, base = p;
    const u64 back = at<uint16_t>(at<u64>(h + 0x30) + granule * 2), low = p & 15;
    if (back | low) [[unlikely]] {
        if (flags & 0x20) {
            base = at<u64>(h + 0x10);
            if (p - base == (p & 0xfff) && !at<uint8_t>(validOffsets + (p & 0xfff))) { notAnObject(w, p); return; }
            granule = 0;
        } else {
            const u64 offset = back << 4 | low;
            if (!at<uint8_t>(validOffsets + offset)) { notAnObject(w, p); return; }
            granule -= back;
            base = p - offset;
        }
    }
    u64 *const word = &at<u64>(h + 0x40 + (granule >> 6) * 8);
    const u64 bit = u64(1) << (granule & 63);
    u64 now = __atomic_load_n(word, __ATOMIC_RELAXED);
    do if (now & bit) return; while (!__atomic_compare_exchange_n(word, &now, now | bit, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED));
    __atomic_fetch_add(&at<u64>(h + 0x38), 1, __ATOMIC_RELAXED);
    ++w.objects;
    if (const u64 descr = at<u64>(h + 0x28)) push(w, {base, descr});
}
// A value that may be a reference. Its header is asked for now and used a few values later, when it has arrived.
inline void value(Worker &w, u64 p) {
    if (p - least >= span) return;
    u64 h = look(w, p);
    if (h <= 0xfff) [[unlikely]] if (!(h = begins(w, p, h))) return;
    near_(h + 0x18);
    near_(h + 0x40 + (p >> 10 & 3) * 8);
    Seen &slot = w.seen[w.seenTurn++ % 16];
    const Seen before = slot;
    slot = {p, h};
    if (before.header) mark(w, before.p, before.header);
}
inline void range(Worker &w, u64 start, u64 bytes) {
    constexpr u64 piece = 0x3f8, large = 4 * piece;
    if (bytes & 7) [[unlikely]] {
        for (; bytes > piece + 7; start += piece, bytes -= piece) for (u64 p = start; p < start + piece; p += 8) value(w, at<u64>(p));
        if (bytes < 8) return;
        // the original finds the last reference from the end and then starts at the beginning
        u64 last = start + bytes - 8;
        for (;; last -= 8) {
            if (last < start) return;
            const u64 p = at<u64>(last);
            if (p - least < span) { value(w, p); break; }
        }
        for (u64 p = start; p + 8 <= last; p += 8) value(w, at<u64>(p));
        return;
    }
    if (bytes > large) { push(w, {start + large, bytes - large}); bytes = large; }
    for (const u64 end = start + bytes; start < end; start += 8) value(w, at<u64>(start));
}
inline void scan(Worker &w, Entry e) {
    for (u64 d = e.descr;;) switch (d & 3) {
    case 0: range(w, e.start, d); return;
    case 1: {
        d &= ~u64(3);
        while (d) {
            const int skip = __builtin_clzll(d);
            value(w, at<u64>(e.start + skip * 8));
            d &= ~(u64(1) << 63 >> skip);
        }
        return;
    }
    case 2: { Hold hold; if (!later.push({e.start, d})) lost(); return; }
    default:
        if (int64_t(d) >= 0) d = at<u64>(e.start + d - 3);
        else {
            const u64 type = at<u64>(e.start);
            if (!type) return;
            d = at<u64>(type - 13 - d);
        }
        if (!d) return;
    }
}
// Half of the oldest entries go to the threads that have none.
[[gnu::noinline]] inline void give(Worker &w) {
    Stack &s = w.todo;
    size_t n = (s.top - s.low) / 2;
    if (n > 1024) n = 1024;
    Hold hold;
    for (; n; --n) if (!shared.push(s.entry[s.low++])) { --s.low; break; }
    waiting.store(shared.top, std::memory_order_relaxed);
}
// More work, or false when nobody has any.
[[gnu::noinline]] inline bool take(Worker &w) {
    w.todo.low = w.todo.top = 0;
    bool resting = false;
    for (unsigned spins = 0;; ++spins) {
        if (!resting || done.load(std::memory_order_relaxed) || waiting.load(std::memory_order_relaxed)) {
            Hold hold;
            if (done.load(std::memory_order_relaxed)) return false;
            if (shared.top) {
                if (resting) idle.fetch_sub(1, std::memory_order_relaxed);
                size_t n = shared.top / size_t(inside.load(std::memory_order_relaxed)) + 1;
                if (n > 256) n = 256;
                if (n > shared.top) n = shared.top;
                while (n--) push(w, shared.entry[--shared.top]);
                waiting.store(shared.top, std::memory_order_relaxed);
                return true;
            }
            if (!resting) { resting = true; idle.fetch_add(1, std::memory_order_relaxed); }
            if (idle.load(std::memory_order_relaxed) == inside.load(std::memory_order_relaxed)) { done.store(true, std::memory_order_relaxed); return false; }
        }
        if (spins < 4000) _mm_pause(); else SwitchToThread();
    }
}
// Until its own stack is empty, or for a number of objects.
inline bool work(Worker &w, u64 limit) {
    const u64 until = w.objects + limit;
    for (;;) {
        Stack &s = w.todo;
        if (s.top > s.low) {
            const Entry next = s.entry[--s.top];
            near_(next.start);
            Entry &slot = w.soon[w.soonTurn++ % 8];
            const Entry e = slot;
            slot = next;
            if (e.start) scan(w, e);
            if (idle.load(std::memory_order_relaxed) && s.top - s.low > 16) give(w);
            if (w.objects >= until) return true;
            continue;
        }
        for (int i = 0; i < 16; ++i) { // the oldest first
            Seen &slot = w.seen[w.seenTurn++ % 16];
            const Seen before = slot;
            slot = {};
            if (before.header) mark(w, before.p, before.header);
        }
        if (s.top > s.low) continue;
        bool any = false;
        for (int i = 0; i < 8; ++i) {
            Entry &slot = w.soon[w.soonTurn++ % 8];
            const Entry e = slot;
            slot = {};
            if (e.start) { scan(w, e); any = true; }
        }
        if (!any) return false;
    }
}
inline void help(Worker &w) {
    {
        Hold hold;
        if (done.load(std::memory_order_relaxed)) return; // too late, they have finished
        inside.fetch_add(1, std::memory_order_relaxed);
    }
    w.key = ~u64(0);
    while (take(w)) work(w, ~u64(0) >> 1);
    inside.fetch_sub(1, std::memory_order_release);
}
inline DWORD WINAPI helper(void *me) {
    Worker &w = *static_cast<Worker *>(me);
    for (;;) { WaitForSingleObject(w.wake, INFINITE); help(w); }
}
// Follows everything on the game's own stack [base, top] and leaves it empty.
inline Memory *drain(State &s, Memory *m, u64 base, u64 top) {
    nils = at<u64>(arrays + 0xa8);
    least = at<u64>(GAME_PC64(87984ba8));
    const u64 greatest = at<u64>(GAME_PC64(879a67b8));
    span = greatest > least ? greatest - least : 0;
    interior = at<uint32_t>(GAME_PC64(87984b38));
    oldNormal = at<u64>(GAME_PC64(879a6260)); newNormal = at<u64>(GAME_PC64(879a6268));
    oldStack = at<u64>(GAME_PC64(879a6270)); newStack = at<u64>(GAME_PC64(879a6278));
    Worker &me = workers[0];
    me.key = ~u64(0);
    me.todo.low = me.todo.top = 0;
    overflow = false;
    for (u64 e = base; e <= top; e += 16) push(me, at<Entry>(e));
    for (;;) {
        // few objects are not worth a wake-up
        if (work(me, count > 1 ? 3000 : ~u64(0) >> 1)) {
            { Hold hold; idle.store(0, std::memory_order_relaxed); inside.store(1, std::memory_order_relaxed); done.store(false, std::memory_order_relaxed); }
            for (int i = 1; i < count; ++i) SetEvent(workers[i].wake);
            do work(me, ~u64(0) >> 1); while (take(me));
            while (inside.load(std::memory_order_acquire) != 1) SwitchToThread();
            idle.store(0, std::memory_order_relaxed);
        }
        if (!later.top) break;
        // The game's own procedures write mark bits without care for others: one at a time, when all are idle.
        const State saved = s;
        while (later.top) {
            const Entry e = later.entry[--later.top];
            const u64 procedure = at<u64>(arrays + 0xb0 + (e.descr >> 2 & 0x3f) * 8), first = reinterpret_cast<u64>(own);
            s.gpr.x0.qword = e.start;
            s.gpr.x1.qword = first - 16;
            s.gpr.x2.qword = first + ownBytes;
            s.gpr.x3.qword = e.descr >> 8;
            s.gpr.pc.qword = procedure;
            m = __bunker_guest_call(s, procedure, m, saved.gpr.x30.qword, saved.gpr.sp.qword, nullptr);
            for (u64 at_ = first; at_ <= s.gpr.x0.qword; at_ += 16) push(me, at<Entry>(at_));
        }
        s = saved;
    }
    if (overflow) { // as the original does: the collector goes over the marked objects again
        at<uint32_t>(GAME_PC64(879a68e8)) = 5;
        at<uint32_t>(GAME_PC64(879a6908)) = 1;
    }
    return m;
}
// GC_mark_from(top, base): everything the entries [base, top] of the collector's own stack lead to.
inline Memory *from(State &s, addr_t, Memory *m) {
    const u64 top = s.gpr.x0.qword, base = s.gpr.x1.qword;
    if (int64_t(top - base) < 0) return GAME_SUB(825adcf4)(s, GAME_PC(825adcf4), m);
    at<uint32_t>(GAME_PC64(879a690c)) = 1; // some objects are marked
    m = drain(s, m, base, top);
    s.gpr.x0.qword = base - 16;
    s.gpr.pc.qword = s.gpr.x30.qword;
    return m;
}
// The threads have to exist before the first collection: none can be created while others are stopped.
inline void install() {
    SYSTEM_INFO system;
    GetSystemInfo(&system);
    int wanted = int(system.dwNumberOfProcessors) / 2;
    if (wanted > most) wanted = most; // more would only wait for the same memory
    if (wanted < 2 || !shared.reserve() || !later.reserve()) return;
    if (!(own = static_cast<Entry *>(VirtualAlloc(nullptr, ownBytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)))) return;
    for (int i = 0; i < wanted; ++i) {
        Worker &w = workers[i];
        if (!w.todo.reserve() || !w.todo.grow()) break;
        if (i) {
            w.wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (!w.wake) break;
            const HANDLE thread = CreateThread(nullptr, 1u << 18, helper, &w, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
            if (!thread) break;
            CloseHandle(thread);
        }
        count = i + 1;
    }
    if (workers[0].todo.ready) recomp::AddGuestDirectEntry(GAME_PC(825adcf4), from);
}
}

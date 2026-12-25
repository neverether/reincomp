#pragma once
#include "../../host/held_locks.h"
#include <chrono>

namespace native_gc {
// Only protect the transition into the stopped state. The collector itself
// allocates memory, and other workers still need the heap to reach a poll.
inline const char *suspendExternal(HANDLE thread, CONTEXT &context, bool &suspended) {
    context = {};
    context.ContextFlags = CONTEXT_FULL | CONTEXT_FLOATING_POINT;
    HANDLE heap = GetProcessHeap();
    if (!HeapLock(heap)) return "cannot lock the process heap for suspension";
    suspended = SuspendThread(thread) != DWORD(-1);
    // SuspendThread is asynchronous. Confirm the stop before releasing locks.
    const bool captured = suspended && GetThreadContext(thread, &context);
    if (!HeapUnlock(heap)) return "cannot unlock the process heap after suspension";
    if (!suspended) return "cannot suspend external native thread";
    return captured ? nullptr : "cannot read stopped native thread";
}
// Stops a thread where it holds none of the counted locks: the collector soon needs
// them. locked runs the given stop under the locks that host calls take, and again
// counts the stops that were taken back.
template<class Locked>
const char *suspendOutsideLocks(HANDLE thread, const void *block, CONTEXT &context, bool &suspended, unsigned &again, const Locked &locked) {
    using namespace std::chrono;
    for (const auto begin = steady_clock::now();;) {
        const char *error = nullptr;
        locked([&] { error = suspendExternal(thread, context, suspended); });
        if (error) return error;
        if (held_locks::of(block) <= 0) return nullptr;
        ++again;
        // A lock kept this long belongs to a thread that waits with it. Go on as before.
        const auto now = steady_clock::now();
        if (now - begin > milliseconds(50)) return nullptr;
        if (ResumeThread(thread) == DWORD(-1)) return "cannot resume a thread that holds a lock";
        suspended = false;
        // Let it get out. On a busy computer it first has to wait for its turn.
        if (now - begin > milliseconds(2)) Sleep(1);
        else while (steady_clock::now() - now < microseconds(20)) YieldProcessor();
    }
}
}

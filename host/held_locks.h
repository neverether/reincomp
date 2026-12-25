#pragma once
// How many locks of our own code each thread holds, or is on its way to take.
//
// The collector suspends Unity's threads wherever they are. A thread stopped
// inside one of these locks would keep it until the collection ends, and the
// collector soon needs them itself. The count sits in a slot of the thread
// block, where the collector can read another thread's.
// build/native_player/lock-counting.h counts the C++ library's locks.
#include <windows.h>
#include <cstdint>
#ifndef __arm64ec__
#include <intrin.h>
#endif

namespace held_locks {
inline DWORD index = 0; // one of the 64 slots in the thread block; 0: not counting yet
inline volatile int64_t *slot(const void *thread) {
    return reinterpret_cast<volatile int64_t *>(uintptr_t(thread) + 0x1480) + index;
}
inline void add(int64_t n) {
    if (!index) return;
#ifdef __arm64ec__
    auto *count = slot(NtCurrentTeb()); // no GS there: see runtime/fast_tls.h
    *count = *count + n;
#else
    __writegsqword(0x1480 + index * 8, __readgsqword(0x1480 + index * 8) + uint64_t(n));
#endif
}
inline int64_t of(const void *thread) { return index && thread ? *slot(thread) : 0; }
}

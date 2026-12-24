// The engine's threads (its job workers, the render thread and the main thread) hand work to each other
// through Windows semaphores. Every hand-over is a call into the kernel and usually wakes a sleeping
// thread, several times in a frame that takes two milliseconds. Here those semaphores are counters in
// memory: a release asks Windows for help only when a thread really sleeps, and a wait looks at the
// counter for a moment before its thread goes to sleep.
//
// All of them come from Baselib's SystemSemaphore, the only user of CreateSemaphoreExW in UnityPlayer.dll.
// It never waits for one alertably or together with other handles. Only the engine's import table is
// changed, so everything else in the process keeps the functions of Windows.
#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace unity_semaphores {
struct alignas(128) Semaphore {     // two cache lines, because processors fetch them in pairs
    std::atomic<LONG> count, waiters;
    Semaphore *next;
};
constexpr size_t Most = 1 << 16;    // The game makes about ten thousand. Any more are Windows' own.
constexpr LONGLONG Look = 40;       // microseconds, longer than most waits within a frame

inline decltype(&CreateSemaphoreExW) create;
inline decltype(&ReleaseSemaphore) release;
inline decltype(&WaitForSingleObjectEx) wait;
inline decltype(&WaitForSingleObject) waitPlain;
inline decltype(&CloseHandle) close;
inline Semaphore *all;              // Most of them, never given back: a release may still read a closed one
inline size_t used;
inline Semaphore *closed;
inline SRWLOCK lock = SRWLOCK_INIT; // for the two lines above
inline LONGLONG look;               // in ticks of the performance counter

inline bool ours(HANDLE handle) {
    return reinterpret_cast<uintptr_t>(handle) - reinterpret_cast<uintptr_t>(all) < Most * sizeof(Semaphore);
}
inline bool take(Semaphore &s, LONG &seen) {
    for (seen = s.count.load(); seen > 0;)
        if (s.count.compare_exchange_weak(seen, seen - 1)) return true;
    return false;
}
inline LONGLONG ticks() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

inline HANDLE WINAPI createCounter(LPSECURITY_ATTRIBUTES security, LONG initial, LONG most, LPCWSTR name, DWORD flags, DWORD access) {
    Semaphore *s = nullptr;
    if (!security && !name && !flags && initial >= 0 && most == MAXLONG) {
        AcquireSRWLockExclusive(&lock);
        if ((s = closed)) closed = s->next;
        else if (used < Most) s = all + used++;
        ReleaseSRWLockExclusive(&lock);
    }
    if (!s) return create(security, initial, most, name, flags, access);
    s->count = initial;
    return s;
}
inline BOOL WINAPI releaseCounter(HANDLE handle, LONG n, LPLONG previous) {
    if (!ours(handle)) return release(handle, n, previous);
    auto &s = *static_cast<Semaphore *>(handle);
    const LONG before = s.count.fetch_add(n);
    if (previous) *previous = before;
    // A thread counts itself as a waiter before it looks at the counter for the last time.
    if (s.waiters.load()) n == 1 ? WakeByAddressSingle(&s.count) : WakeByAddressAll(&s.count);
    return TRUE;
}
inline DWORD WINAPI waitCounter(HANDLE handle, DWORD milliseconds, BOOL alertable) {
    if (!ours(handle)) return wait(handle, milliseconds, alertable);
    auto &s = *static_cast<Semaphore *>(handle);
    LONG seen;
    if (take(s, seen)) return WAIT_OBJECT_0;
    if (!milliseconds) return WAIT_TIMEOUT;
    if (look) {
        const LONGLONG end = ticks() + look;
        do {
            for (int i = 0; i < 32; ++i) {
                YieldProcessor();
                if (i % 4 == 3 && s.count.load(std::memory_order_relaxed) > 0 && take(s, seen)) return WAIT_OBJECT_0;
            }
        } while (ticks() < end);
    }
    const ULONGLONG end = GetTickCount64() + milliseconds;
    DWORD result = WAIT_OBJECT_0, left = milliseconds;
    s.waiters.fetch_add(1);
    while (!take(s, seen)) {
        if (milliseconds != INFINITE) {
            const ULONGLONG now = GetTickCount64();
            if (now >= end) {
                result = WAIT_TIMEOUT;
                break;
            }
            left = static_cast<DWORD>(end - now);
        }
        WaitOnAddress(&s.count, &seen, sizeof seen, left);
    }
    s.waiters.fetch_sub(1);
    return result;
}
inline DWORD WINAPI waitCounterPlain(HANDLE handle, DWORD milliseconds) {
    return ours(handle) ? waitCounter(handle, milliseconds, FALSE) : waitPlain(handle, milliseconds);
}
inline BOOL WINAPI closeCounter(HANDLE handle) {
    if (!ours(handle)) return close(handle);
    auto s = static_cast<Semaphore *>(handle);
    AcquireSRWLockExclusive(&lock);
    s->next = closed;
    closed = s;
    ReleaseSRWLockExclusive(&lock);
    return TRUE;
}

// The place in MODULE's import table that holds kernel32's NAME.
inline void **importSlot(HMODULE module, const char *name) {
    auto base = reinterpret_cast<uint8_t *>(module);
    auto headers = reinterpret_cast<IMAGE_NT_HEADERS *>(base + reinterpret_cast<IMAGE_DOS_HEADER *>(base)->e_lfanew);
    auto imports = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    for (auto dll = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + imports); imports && dll->Name; ++dll) {
        if (_stricmp(reinterpret_cast<char *>(base + dll->Name), "kernel32.dll")) continue;
        auto names = reinterpret_cast<IMAGE_THUNK_DATA *>(base + dll->OriginalFirstThunk);
        auto slots = reinterpret_cast<void **>(base + dll->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots)
            if (!IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) &&
                !std::strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME *>(base + names->u1.AddressOfData)->Name, name))
                return slots;
    }
    return nullptr;
}
// Call this before the engine starts its threads. ENGINE keeps Windows' semaphores if it is not as expected.
inline bool install(HMODULE engine) {
    struct {const char *name; void *to; void **from; void **slot;} imports[] = {
        {"CloseHandle", reinterpret_cast<void *>(closeCounter), reinterpret_cast<void **>(&close), nullptr},
        {"WaitForSingleObject", reinterpret_cast<void *>(waitCounterPlain), reinterpret_cast<void **>(&waitPlain), nullptr},
        {"WaitForSingleObjectEx", reinterpret_cast<void *>(waitCounter), reinterpret_cast<void **>(&wait), nullptr},
        {"ReleaseSemaphore", reinterpret_cast<void *>(releaseCounter), reinterpret_cast<void **>(&release), nullptr},
        {"CreateSemaphoreExW", reinterpret_cast<void *>(createCounter), reinterpret_cast<void **>(&create), nullptr},
    };
    for (auto &i : imports)
        if (!(i.slot = importSlot(engine, i.name))) return false;
    // At the top of the address space none of their addresses can be the number of a real handle.
    all = static_cast<Semaphore *>(VirtualAlloc(nullptr, Most * sizeof(Semaphore), MEM_RESERVE | MEM_COMMIT | MEM_TOP_DOWN, PAGE_READWRITE));
    if (!all || reinterpret_cast<uintptr_t>(all) <= MAXDWORD) return false;
    // With one or two processors a thread that looks could keep the one it waits for from running.
    LARGE_INTEGER second;
    QueryPerformanceFrequency(&second);
    look = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS) > 2 ? second.QuadPart * Look / 1000000 : 0;
    for (auto &i : imports) *i.from = *i.slot;
    // The functions that accept the new handles go in before the one that makes them.
    for (auto &i : imports) {
        DWORD protection;
        if (!VirtualProtect(i.slot, sizeof *i.slot, PAGE_READWRITE, &protection)) return false;
        *i.slot = i.to;
        VirtualProtect(i.slot, sizeof *i.slot, protection, &protection);
    }
    return true;
}
}

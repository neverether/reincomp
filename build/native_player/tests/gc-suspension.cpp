// Exercise the native suspension boundary against a real worker and process heap.
#include "../gc-suspension.h"
#include "../../../host/filesystem.h"
#include "../../../runtime/runtime.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>

struct Worker {
    HANDLE inside = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    volatile LONG released = 0;
    std::recursive_mutex *fileTable = nullptr;
};

static DWORD WINAPI allocate(void *data) {
    auto &worker = *static_cast<Worker *>(data);
    HANDLE heap = GetProcessHeap();
    if (worker.fileTable) worker.fileTable->lock();
    else if (!HeapLock(heap)) return 1;
    SetEvent(worker.inside);
    Sleep(40);
    InterlockedExchange(&worker.released, 1);
    if (worker.fileTable) worker.fileTable->unlock();
    else if (!HeapUnlock(heap)) return 2;
    return WaitForSingleObject(worker.done, 5000) == WAIT_OBJECT_0 ? 0 : 3;
}

// The collector can stop a thread that has just given back the memory lock or is about to
// take it. Those that wait for the lock must get it without that thread's help.
static void memoryLock() {
    constexpr int waiting = 6;
    constexpr addr_t entry = 0x1000;
    std::atomic<bool> done{false};
    std::atomic<unsigned> turns[waiting]{};
    alignas(64) static uint64_t word;
    recomp::Runtime runtime;
    runtime.AddImport(entry, [&](State &state) {
        auto &turn = turns[state.gpr.x0.qword];
        while (!done) {
            __remill_aarch64_load_exclusive(state, reinterpret_cast<addr_t>(&word), 8, 0);
            ++turn;
        }
    });
    std::thread workers[waiting];
    for (int i = 0; i < waiting; ++i) workers[i] = std::thread([&, i] {
        State state{};
        state.gpr.x0.qword = i;
        runtime.Run(state, entry, nullptr);
    });
    std::atomic<HANDLE> self{};
    std::atomic<const void *> block{};
    std::thread owner([&] {
        HANDLE own;
        assert(DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &own, 0, FALSE, DUPLICATE_SAME_ACCESS));
        block = NtCurrentTeb();
        self = own;
        while (!done) {
            recomp::WithGuestMemoryRead([] {});
            for (int i = 0; i < 20; ++i) YieldProcessor();
        }
    });
    while (!self.load()) Sleep(1);
    unsigned again = 0;
    int stops = 0;
    LONGLONG longest = 0;
    bool answered = true;
    for (const auto end = GetTickCount64() + 5000; answered && GetTickCount64() < end; ++stops) {
        CONTEXT context{};
        bool paused = false;
        const auto begin = std::chrono::steady_clock::now();
        const char *error = native_gc::suspendOutsideLocks(self.load(), block.load(), context, paused, again,
            [](auto &&suspend) { recomp::WithGuestMemoryRead([&] { suspend(); }); });
        longest = std::max(longest, LONGLONG(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - begin).count()));
        assert(!error && paused);
        unsigned seen[waiting];
        for (int i = 0; i < waiting; ++i) seen[i] = turns[i];
        const auto limit = GetTickCount64() + 10000;
        for (int i = 0; i < waiting; ++i)
            while (turns[i] - seen[i] < 2 && answered) answered = GetTickCount64() < limit;
        assert(ResumeThread(self.load()) == 1);
    }
    done = true;
    for (auto &worker : workers) worker.join();
    owner.join();
    CloseHandle(self.load());
    std::printf("%d stops, %u taken back, longest %.1f ms%s\n", stops, again, longest / 1000., answered ? "" : ": a thread was left asleep");
    std::fflush(stdout);
    assert(answered);
}

int main() {
    memoryLock();
    bunker::windows::FileSystem files;
    auto descriptors = files.DescriptorTable();
    for (int i = 0; i < 40; ++i) {
        Worker worker;
        if (i % 2) worker.fileTable = &descriptors->mutex;
        HANDLE thread = CreateThread(nullptr, 0, allocate, &worker, 0, nullptr);
        assert(thread && WaitForSingleObject(worker.inside, 5000) == WAIT_OBJECT_0);
        CONTEXT context{};
        bool paused = false;
        const char *error;
        {
            auto locks = files.LockForThreadSuspension();
            error = native_gc::suspendExternal(thread, context, paused);
        }
        // Always release the worker before invoking the CRT (even on failure).
        const LONG released = InterlockedCompareExchange(&worker.released, 0, 0);
        const DWORD previous = paused ? ResumeThread(thread) : 0;
        SetEvent(worker.done);
        assert(!error && paused && previous == 1 && context.Rsp && released == 1);
        assert(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
        DWORD code = 1;
        assert(GetExitCodeThread(thread, &code) && !code);
        CloseHandle(thread);
        CloseHandle(worker.inside);
        CloseHandle(worker.done);
    }
    std::puts("40 heap and descriptor contention cycles passed");
}

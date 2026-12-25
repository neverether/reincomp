// The engine's semaphores as counters in memory: this program plays the engine, whose import table they replace.
#include "../unity-semaphores.h"
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

static void check(bool good, const char *what) {
    if (good) return;
    std::fprintf(stderr, "FAIL %s\n", what);
    std::exit(1);
}
// The compiler may read an import once for a whole function, so nothing here is inlined into main.
[[gnu::noinline]] static HANDLE make(LONG initial, LONG most = MAXLONG, LPCWSTR name = nullptr) {
    return CreateSemaphoreExW(nullptr, initial, most, name, 0, SEMAPHORE_ALL_ACCESS);
}
static bool taken(HANDLE s, DWORD ms) {
    const DWORD result = WaitForSingleObjectEx(s, ms, FALSE);
    check(result == WAIT_OBJECT_0 || result == WAIT_TIMEOUT, "a wait ends taken or timed out");
    return result == WAIT_OBJECT_0;
}

[[gnu::noinline]] static void engine(HANDLE early) {
    using unity_semaphores::ours;
    // Whatever is not the engine's own kind of semaphore stays with Windows.
    HANDLE few = make(1, 2), named = make(1, MAXLONG, L"Local\\reincomp-unity-semaphores-test");
    HANDLE event = CreateEventW(nullptr, FALSE, TRUE, nullptr);
    for (HANDLE h : {early, few, named, event}) {
        check(!ours(h), "other handles are Windows' own");
        check(taken(h, 0) && !taken(h, 0), "other handles still work");
    }
    LONG previous = -1;
    check(ReleaseSemaphore(few, 2, &previous) && !previous && !ReleaseSemaphore(few, 1, nullptr), "Windows still counts its own");
    for (HANDLE h : {early, few, named, event}) check(CloseHandle(h), "other handles still close");

    HANDLE s = make(2);
    check(ours(s), "the engine's semaphore is a counter");
    check(taken(s, 0) && WaitForSingleObject(s, INFINITE) == WAIT_OBJECT_0 && !taken(s, 0), "it starts at its first count");
    check(ReleaseSemaphore(s, 3, &previous) && previous == 0 && ReleaseSemaphore(s, 1, &previous) && previous == 3, "a release adds up");
    for (int i = 0; i < 4; ++i) check(taken(s, i), "every release lets one through");
    const ULONGLONG began = GetTickCount64();
    check(!taken(s, 60) && GetTickCount64() - began >= 45, "a wait times out no earlier than asked");
    check(ReleaseSemaphore(s, 5, nullptr) && CloseHandle(s), "a counter closes");
    HANDLE again = make(0);
    check(again == s && !taken(again, 0), "a used counter starts afresh");

    // Two threads hand over to each other, then many share one: nobody may sleep through a release.
    HANDLE ping = make(0), pong = make(0);
    for (LONGLONG look : {unity_semaphores::look, 0LL}) {
        unity_semaphores::look = look;
        std::thread other([&] {
            for (int i = 0; i < 100000; ++i) {
                check(taken(ping, 20000), "the other thread is woken");
                ReleaseSemaphore(pong, 1, nullptr);
            }
        });
        for (int i = 0; i < 100000; ++i) {
            ReleaseSemaphore(ping, 1, nullptr);
            check(taken(pong, 20000), "this thread is woken");
        }
        other.join();
        std::atomic<int> passed{};
        std::vector<std::thread> workers;
        for (int w = 0; w < 8; ++w)
            workers.emplace_back([&] {
                for (int i = 0; i < 20000; ++i) {
                    check(WaitForSingleObjectEx(again, i % 3 ? INFINITE : 20000, FALSE) == WAIT_OBJECT_0, "every worker is woken");
                    ++passed;
                }
            });
        for (int i = 0; i < 160000;) {
            const int n = i % 7 ? 1 : 3;
            ReleaseSemaphore(again, n < 160000 - i ? n : 160000 - i, nullptr);
            i += n;
        }
        for (auto &w : workers) w.join();
        check(passed == 160000 && !taken(again, 0), "every release was used once");
    }

    // More than the counters there are: the rest are Windows' own.
    std::vector<HANDLE> many;
    for (size_t i = 0; i < unity_semaphores::Most + 10; ++i) many.push_back(make(1));
    check(ours(many.front()) && !ours(many.back()) && taken(many.back(), 0), "there are always more semaphores");
    for (HANDLE h : many) check(CloseHandle(h), "all of them close");
}

int main() {
    // A library without these imports is left alone.
    check(!unity_semaphores::install(GetModuleHandleW(L"ntdll.dll")), "an engine without the imports is refused");
    HANDLE early = make(1);
    check(early && unity_semaphores::install(GetModuleHandleW(nullptr)), "the engine's imports are replaced");
    engine(early);
    std::puts("unity-semaphores: ok");
}

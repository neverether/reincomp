// Inline polls, direct guest calls and stores on Linux (poll_instrument
// --inline-poll=state --direct-calls=state --inline-stores, lift_all.py's Linux
// default) against the real runtime, in a library loaded with dlopen as Unity
// loads GameAssembly.so, on the main thread and on a new one: see
// linux-inline-state.sh. Built with -DINLINE_STATE_LIBRARY it is the library
// (with the instrumented linux-inline-state.ll); without it, the program.
#include <cstdio>
#include <cstdint>
#ifdef INLINE_STATE_LIBRARY
#include "cooperative_poll.h"
#include <iterator>

extern "C" {
Memory *sub_1000(State &, addr_t, Memory *);
Memory *sub_2000(State &, addr_t, Memory *);
// Calls that reach the runtime (the wrapped originals) rather than inline code.
thread_local int guest_calls = 0, poll_checks = 0, stores = 0;
Memory *__real___bunker_guest_call(State &, addr_t, Memory *, addr_t, addr_t, recomp::Entry) noexcept;
Memory *__wrap___bunker_guest_call(State &s, addr_t target, Memory *m, addr_t expected, addr_t sp, recomp::Entry entry) noexcept {
    ++guest_calls;
    return __real___bunker_guest_call(s, target, m, expected, sp, entry);
}
uint32_t __real___bunker_guest_poll_requested();
uint32_t __wrap___bunker_guest_poll_requested() { ++poll_checks; return __real___bunker_guest_poll_requested(); }
Memory *__real___remill_write_memory_64(Memory *, addr_t, uint64_t);
Memory *__wrap___remill_write_memory_64(Memory *m, addr_t a, uint64_t v) { ++stores; return __real___remill_write_memory_64(m, a, v); }
// The guest instructions around the stand-in BL and RET.
uint64_t test_before_call(State &s) { s.gpr.x19.qword = s.gpr.x30.qword; s.gpr.x30.qword = 0x1004; return s.gpr.sp.qword; }
void test_after_call(State &s) { s.gpr.x0.qword += 1; s.gpr.pc.qword = s.gpr.x19.qword; }
uint64_t test_store_address(State &s) { return s.gpr.x1.qword; }
uint64_t test_store_value(State &s) { return s.gpr.x0.qword; }
void test_return(State &s) { s.gpr.x0.qword *= 2; s.gpr.pc.qword = s.gpr.x30.qword; }

struct Counts { int guest_calls, poll_checks, stores, polled, result_ok; };
// Runs 0x1000 three times on this thread: no poll binding, a binding with
// nothing pending, and a binding with a request pending.
Counts run_inline_state() {
    static const recomp::Trace traces[] = {{0x1000, sub_1000}, {0x2000, sub_2000}};
    static recomp::Runtime runtime;
    static bool added = false;
    if (!added) { runtime.AddTraces(traces, std::size(traces)); added = true; }
    Counts counts{};
    alignas(16) static thread_local uint8_t stack[4096];
    bool ok = true;
    auto once = [&] {
        uint64_t slot = 0;
        State state{};
        state.gpr.x0.qword = 20;
        state.gpr.x1.qword = uintptr_t(&slot);
        state.gpr.x30.qword = 0x9000;
        state.gpr.sp.qword = uintptr_t(stack + sizeof stack);
        runtime.Run(state, 0x1000);
        ok = ok && state.gpr.x0.qword == 41 && slot == 20 && state.gpr.pc.qword == 0x9000;
    };
    guest_calls = poll_checks = stores = 0;
    once();
    const int unbound_checks = poll_checks;
    recomp::PollRequest request;
    addr_t polled = 0;
    {
        recomp::PollBinding binding(request, [&](State &, recomp::PollSite site, const auto &) { polled = site.trace; });
        once();
        counts.poll_checks = poll_checks - unbound_checks;  // with nothing pending: none
        request.Request();
        once();
    }
    counts.guest_calls = guest_calls; counts.stores = stores;
    counts.polled = polled == 0x1000;
    counts.result_ok = ok && unbound_checks == 0;
    return counts;
}
}
#else
#include <dlfcn.h>
#include <thread>
struct Counts { int guest_calls, poll_checks, stores, polled, result_ok; };
int failures = 0;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); ++failures; } } while (0)

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    void *library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library) { std::fprintf(stderr, "%s\n", dlerror()); return 1; }
    auto run = reinterpret_cast<Counts (*)()>(dlsym(library, "run_inline_state"));
    if (!run) return 1;
    auto check = [&](const Counts &c, const char *where) {
        CHECK(c.result_ok);
        // Every direct call is linked inline: none reaches __bunker_guest_call.
        CHECK(c.guest_calls == 0);
        // Polls ask the runtime only for a pending request; the delivery happens.
        CHECK(c.poll_checks == 0);
        CHECK(c.polled);
        CHECK(c.stores == 0);
        std::printf("%s %s: runtime calls %d, poll checks without a request %d, store calls %d\n",
                    failures ? "FAIL" : "PASS", where, c.guest_calls, c.poll_checks, c.stores);
    };
    check(run(), "main thread");
    Counts other{};
    std::thread([&] { other = run(); }).join();
    check(other, "new thread");
    return failures ? 1 : 0;
}
#endif

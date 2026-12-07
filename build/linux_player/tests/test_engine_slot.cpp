// How the Linux player's game code reaches a Unity internal call
// (engine_slot.h), without the game: the binding published at registration is
// read without a lock, a call already running keeps a valid target when Unity
// registers the call again, and an unregistered call has none.
//   tests/run.sh BUNKER    (Linux)
#include "../engine_slot.h"
#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

namespace {
int failures=0;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); ++failures; } } while (0)
struct Registers { int value=0; };
}

int main() {
    EngineSlot<Registers> slot;
    CHECK(slot.get()==nullptr);   // not registered: the caller reports the call as unimplemented

    slot.publish([](Registers &r){ r.value=1; });
    Registers r;
    (*slot.get())(r);
    CHECK(r.value==1);

    // A binding read before Unity registers the call again stays callable.
    auto *first=slot.get();
    slot.publish([](Registers &r){ r.value=2; });
    (*first)(r);
    CHECK(r.value==1);
    (*slot.get())(r);
    CHECK(r.value==2);

    // Callers on many threads while the binding is published again and again:
    // every call reaches a complete binding.
    std::atomic<bool> stop{false};
    std::atomic<long> calls{0}, bad{0};
    std::vector<std::thread> callers;
    for (int t=0;t<6;++t) callers.emplace_back([&]{
        while (!stop.load()) {
            auto *call=slot.get();
            if (!call) { ++bad; continue; }
            Registers x;
            (*call)(x);
            if (x.value<2 || x.value>1001) ++bad;
            ++calls;
        }
    });
    for (int v=3;v<=1001;++v) {
        slot.publish([v](Registers &r){ r.value=v; });
        const long seen=calls.load();
        while (calls.load()<seen+5) std::this_thread::yield();   // let callers run between publications
    }
    stop=true;
    for (auto &c:callers) c.join();
    CHECK(bad.load()==0 && calls.load()>0);

    // Unity can unregister a call (a null function pointer).
    slot.publish({});
    CHECK(slot.get()==nullptr);

    if (failures) { std::fprintf(stderr,"%d failure(s)\n",failures); return 1; }
    std::puts("PASS engine slots: lock-free calls reach a complete binding while it is published again");
    return 0;
}

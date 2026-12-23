#include "../../native_player/battle-data.h"
#include <cassert>

using namespace battle_data;
static bool ready, pending;
static unsigned fallbacks;
extern "C" uint32_t __bunker_guest_poll_requested() { return pending; }
extern "C" uint8_t __remill_read_memory_8(Memory *, addr_t ptr) {
    assert(ptr == initialized);
    return ready;
}
extern "C" uint32_t __remill_read_memory_32(Memory *, addr_t p) {
    uint32_t v;
    std::memcpy(&v, reinterpret_cast<void *>(p), sizeof(v));
    return v;
}
extern "C" uint64_t __remill_read_memory_64(Memory *, addr_t p) {
    uint64_t v;
    std::memcpy(&v, reinterpret_cast<void *>(p), sizeof(v));
    return v;
}
extern "C" Memory *GAME_SUB(83a0afc4)(State &, addr_t pc, Memory *m) {
    assert(pc == findData);
    ++fallbacks;
    return m;
}

int main() {
    struct String { addr_t header[2]; int32_t len; char16_t chars[3]; };
    String key{{},3,{u'A',0,u'b'}}, copy=key, other{{},3,{u'A',0,u'B'}};
    struct Row { addr_t header[4]; String *name; };
    Row a{{},&other}, b{{},&copy}, c{{},&key};
    struct Array { addr_t header[3], size; Row *items[3]; } array{{},3,{&a,&b,&c}};
    struct List { addr_t header[2]; Array *items; int32_t count; } list{{},&array,3};
    struct Data { addr_t header[3]; List *rows; } data{{},&list};
    auto lookup = [&](Row *expected, bool fallback=false) {
        State s{};
        s.gpr.x0.qword=addr_t(&data);
        s.gpr.x1.qword=addr_t(&key);
        s.gpr.x30.qword=0x1110;
        const auto before=fallbacks;
        find(s,findData,nullptr);
        assert(fallbacks==before+fallback);
        if (!fallback) assert(s.gpr.x0.qword==addr_t(expected) && s.gpr.pc.qword==0x1110);
    };
    lookup(nullptr,true);
    ready=true;
    lookup(&b); // first matching row, even with a later reference match
    copy.len=1;
    lookup(&c);
    list.count=2;
    lookup(nullptr);
    a.name=&key;
    lookup(&a);
    pending=true;
    lookup(nullptr,true);
    pending=false;
    array.items[0]=nullptr;
    lookup(nullptr,true);
    list.count=4;
    lookup(nullptr,true);
}

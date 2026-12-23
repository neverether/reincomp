#include "../../native_player/unity-comparison.h"
#include <cassert>
#include <map>

namespace {
std::map<addr_t, recomp::Entry> entries;
std::map<addr_t, uint64_t> fields;
unsigned calls;
bool pending;
constexpr addr_t eq = GAME_PC(8499d454), ne = GAME_PC(849a038c), truth = GAME_PC(8499f5ac);
constexpr addr_t slot = 0x2000, klass = 0x3000, a = 0x4000, b = 0x5000;
}
void recomp::AddGuestDirectEntry(addr_t address, Entry entry) {
    assert(entries.emplace(address, entry).second);
}
extern "C" uint32_t __bunker_guest_poll_requested() { return pending; }
extern "C" uint64_t __remill_read_memory_64(Memory *, addr_t p) { return fields.at(p); }
extern "C" uint32_t __remill_read_memory_32(Memory *, addr_t p) { return fields.at(p); }
extern "C" uint8_t __remill_read_memory_8(Memory *, addr_t p) { return fields.at(p); }
#define ORIGINAL(key) extern "C" Memory *GAME_SUB(key)(State &, addr_t pc, Memory *m) { \
    assert(pc == GAME_PC(key)); ++calls; return m; }
ORIGINAL(8499d454)
ORIGINAL(849a038c)
ORIGINAL(8499f5ac)
#undef ORIGINAL

int main() {
    using namespace unity_object;
    install();
    auto check = [](addr_t pc, addr_t lhs, addr_t rhs, int expected) {
        State s{};
        s.gpr.x0.qword = lhs;
        s.gpr.x1.qword = rhs;
        s.gpr.x30.qword = 0x6000;
        const auto before = calls;
        entries.at(pc)(s, pc, nullptr);
        assert(calls == before + (expected < 0));
        if (expected >= 0)
            assert(s.gpr.pc.qword == 0x6000 && s.gpr.x0.qword == unsigned(expected));
    };
    fields = {{GAME_PC(8799e50b),1},{GAME_PC(8799e50c),1},{GAME_PC(8799e4ba),1},
              {compareReady,1},{aliveReady,1},{objectType,slot},{slot,klass},
              {klass+0x12f,2},{klass+0xe0,1},{a+0x10,100},{b+0x10,100}};
    for (auto op : {eq, ne}) {
        check(op, 0, 0, op == eq);
        check(op, a, a, op == eq);
        check(op, a, b, op == ne);
        check(op, a, 0, op == ne);
        check(op, 0, b, op == ne);
    }
    check(truth, a, b, 1);
    check(truth, 0, b, 0);
    fields[a+0x10] = fields[b+0x10] = 0;
    check(truth, a, b, 0);
    check(eq, a, 0, 1);
    check(ne, 0, a, 0);
    check(eq, a, b, 0);
    check(eq, a, a, 1);
    fields[a+0x10] = 100; // A new object can occupy a previously seen address.
    check(truth, a, b, 1);
    fields[GAME_PC(8799e50c)] = 0;
    check(ne, a, 0, -1);
    fields[GAME_PC(8799e50c)] = 1;
    fields[GAME_PC(8799e4ba)] = 0;
    check(truth, a, 0, -1);
    fields[GAME_PC(8799e4ba)] = 1;
    pending = true;
    check(ne, a, b, -1);
    pending = false;
    for (auto flag : {addr_t(GAME_PC(8799e50b)), compareReady, aliveReady, klass+0xe0, objectType, slot}) {
        auto saved = fields[flag];
        fields[flag] = 0;
        check(eq, a, 0, -1);
        fields[flag] = saved;
    }
}

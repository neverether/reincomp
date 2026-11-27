// Compile with MinGW g++ -std=c++17 -O2 -DADDRESS_SIZE_BITS=64
// -Ithird_party/remill-include build/native_player/tests/ui-vertex.cpp
#include "remill/Arch/AArch64/Runtime/State.h"
#include <windows.h>
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>

struct Memory {};
static DWORD owner;
static unsigned writes;
namespace recomp {
static void WriteGuestMemory(addr_t address,const void *source,size_t size) {
    ++writes;
    std::memcpy(reinterpret_cast<void *>(address),source,size);
}
}
#include "../ui-vertex.h"
extern "C" Memory *sub_853c7cb8(State &,addr_t,Memory *m) { return m; }

int main() {
    struct Array { addr_t header[3]; uint64_t length; uint32_t data[12]; } arrays[8]{};
    struct List { addr_t header[2]; Array *array; uint32_t size,version; } lists[8]{};
    struct Helper { addr_t header[2]; List *fields[8]; } helper{};
    constexpr unsigned widths[]{3,1,2,2,2,2,3,4};
    for(unsigned i=0;i<8;++i) {
        arrays[i].length=3;
        std::fill_n(arrays[i].data,12,UINT32_MAX);
        lists[i].array=&arrays[i];
        lists[i].size=1;
        lists[i].version=i;
        helper.fields[i]=&lists[i];
    }
    State state{};
    const uint32_t registers[]{1,2,3,5,6,7,8};
    for(unsigned i=0;i<7;++i)std::memcpy(&state.simd.v[i],registers+i,4);
    state.gpr.x1.qword=0xabcdef0000000004ull;
    uint32_t stack[]{9,10,11,12,13,14,15,0xdeadbeef,16,17,18,19};
    state.gpr.sp.qword=reinterpret_cast<addr_t>(stack);
    auto append=[&]{return ui_vertex::appendInitialized(state,reinterpret_cast<addr_t>(&helper));};

    // A failure on the last attribute must leave the preceding lists untouched.
    arrays[7].length=1;
    assert(!append() && writes==0);
    arrays[7].length=3;
    helper.fields[7]=&lists[0];
    assert(!append() && writes==0);
    helper.fields[7]=&lists[7];
    lists[7].size=0;
    assert(!append() && writes==0);
    lists[7].size=1;
    assert(append());
    uint32_t expected=1;
    for(unsigned i=0;i<8;++i) {
        assert(lists[i].size==2 && lists[i].version==i+1);
        const auto width=widths[i];
        for(unsigned word=0;word<12;++word)
            assert(arrays[i].data[word]==(word>=width && word<2*width?expected++:UINT32_MAX));
    }
    assert(expected==20);
}

// The Windows player's VertexHelper.AddVert and Image.AddQuad fast paths
// (native_player/ui-vertex.h) as the Linux player builds them: the Windows
// test's cases, with the main-thread check the Linux player supplies.
//   tests/run.sh BUNKER    (Linux; g++ -DADDRESS_SIZE_BITS=64 -I third_party/remill-include)
#include "remill/Arch/AArch64/Runtime/State.h"
#include <cstdint>
using DWORD = uint64_t;
static DWORD GetCurrentThreadId() { return 1; }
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
#include "../../native_player/ui-vertex.h"
extern "C" Memory *sub_853c7cb8(State &,addr_t,Memory *m) { return m; }
extern "C" Memory *sub_84888d04(State &,addr_t,Memory *m) { return m; }

static void checkQuad() {
    struct Array { addr_t header[3]; uint64_t length; uint32_t data[32]; } arrays[9]{};
    struct List { addr_t header[2]; Array *array; uint32_t size,version; } lists[9]{};
    struct Helper { addr_t header[2]; List *fields[9]; } helper{};
    for(unsigned i=0;i<9;++i){
        arrays[i].length=8;
        std::fill_n(arrays[i].data,32,0xdeadbeef);
        lists[i]={ {}, &arrays[i], i==8?1u:2u, UINT32_MAX };
        helper.fields[i]=&lists[i];
    }
    State state{};
    const uint32_t inputs[]{0x80000000,2,3,4,5,6,7,0x7fc00001};
    for(unsigned i=0;i<8;++i)std::memcpy(&state.simd.v[i],inputs+i,4);
    state.gpr.x1.qword=0xaabbccdd12345678ull;
    const uint32_t zero[]{81,82}, defaults[]{31,32,33,34,21,22,23};
    auto append=[&]{return ui_vertex::appendInitializedQuad(state,reinterpret_cast<addr_t>(&helper),
        reinterpret_cast<addr_t>(zero),reinterpret_cast<addr_t>(defaults));};
    writes=0;
    arrays[8].length=6;
    assert(!append() && !writes);
    arrays[8].length=7;
    lists[5].array=&arrays[3];
    assert(!append() && !writes);
    lists[5].array=&arrays[5];
    lists[7].size=1;
    assert(!append() && !writes);
    lists[7].size=2;
    arrays[0].length=UINT32_MAX;
    lists[0].size=INT32_MAX-2;
    assert(!append() && !writes);
    lists[0].size=2;
    arrays[0].length=6;
    assert(append());
    const uint32_t expected[9][16]{
        {inputs[0],2,0,inputs[0],4,0,3,4,0,3,2,0},
        {0x12345678,0x12345678,0x12345678,0x12345678},
        {5,6,5,inputs[7],7,inputs[7],7,6},
        {81,82,81,82,81,82,81,82},{81,82,81,82,81,82,81,82},{81,82,81,82,81,82,81,82},
        {21,22,23,21,22,23,21,22,23,21,22,23},
        {31,32,33,34,31,32,33,34,31,32,33,34,31,32,33,34},
        {2,3,4,4,5,2}
    };
    const unsigned widths[]{3,1,2,2,2,2,3,4,1};
    for(unsigned i=0;i<9;++i){
        const unsigned count=i==8?6:4, prior=i==8?1:2;
        assert(lists[i].size==prior+count && lists[i].version==count-1);
        for(unsigned word=0;word<32;++word){
            const unsigned start=prior*widths[i], end=(prior+count)*widths[i];
            assert(arrays[i].data[word]==(word>=start && word<end?expected[i][word-start]:0xdeadbeef));
        }
    }
}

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
    checkQuad();
}

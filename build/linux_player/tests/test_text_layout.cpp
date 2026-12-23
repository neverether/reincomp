#include "../../native_player/text-layout.h"
#include <cassert>

using namespace text_layout;
static addr_t slot;
static uint8_t ready;
static bool poll;
static unsigned fallbacks;
extern "C" uint32_t __bunker_guest_poll_requested() { return poll; }
extern "C" uint8_t __remill_read_memory_8(Memory *, addr_t p) {
    return p==initialized ? ready : *reinterpret_cast<uint8_t *>(p);
}
template<class T> static T read(addr_t p) {
    T v;
    std::memcpy(&v,reinterpret_cast<void *>(p),sizeof(v));
    return v;
}
extern "C" uint32_t __remill_read_memory_32(Memory *, addr_t p) { return read<uint32_t>(p); }
extern "C" uint64_t __remill_read_memory_64(Memory *, addr_t p) {
    return p==extentsType ? addr_t(&slot) : read<addr_t>(p);
}
void recomp::WriteGuestMemory(addr_t p,const void *from,size_t size) {
    std::memcpy(reinterpret_cast<void *>(p),from,size);
}
extern "C" Memory *GAME_SUB(831bdc2c)(State &,addr_t pc,Memory *m) {
    assert(pc==saveWrap);
    ++fallbacks;
    return m;
}
int main() {
    uint8_t klass[0x130]{},statics[0x68]{},text[0x694],info[0x58]{};
    uint8_t lines[0x20+2*0x5c]{},dest[0x378];
    auto put=[](uint8_t *p,auto v){std::memcpy(p,&v,sizeof(v));};
    for(size_t i=0;i<sizeof(text);++i)text[i]=uint8_t(i*7);
    slot=addr_t(klass);
    put(klass+0xb8,addr_t(statics));
    put(text+0x350,addr_t(info));
    put(info+0x50,addr_t(lines));
    put(info+0x28,56u);
    put(lines+0x18,addr_t(2));
    put(text+0x490,1u);
    statics[0x10]=42;
    lines[0x20+0x5c]=93;
    auto check=[&](bool fast){
        std::memset(dest,0xcd,sizeof(dest));
        State s{};
        s.gpr.x0.qword=addr_t(text);
        s.gpr.x1.qword=addr_t(dest);
        s.gpr.x2.qword=123;
        s.gpr.x3.qword=456;
        s.gpr.x30.qword=0x1234;
        const auto before=fallbacks;
        save(s,saveWrap,nullptr);
        assert(fallbacks==before+!fast);
        if(!fast){ for(auto v:dest)assert(v==0xcd); return; }
        assert(s.gpr.pc.qword==0x1234);
        assert(read<uint32_t>(addr_t(dest))==123 && read<uint32_t>(addr_t(dest+4))==456);
        assert(dest[0x10]==56 && dest[0x98]==93 && dest[0x2c8]==42);
        assert(!std::memcmp(dest+0x130,text+0x4d8,96));
        assert(!std::memcmp(dest+0x1b0,text+0x538,48));
        assert(dest[0x374]==text[0x418] && dest[0x375]==text[0x2c2]);
        for(auto i:{0xc,0x1f,0x5c,0x7f,0x97,0x100,0x10f,0x190,0x268,0x344,0x376})
            assert(dest[i]==0xcd);
    };
    check(false);
    ready=1;
    check(true);
    poll=true;
    check(false);
    poll=false;
    klass[0x12f]=2;
    check(false);
    klass[0xe0]=1;
    check(true);
    put(text+0x490,2u);
    check(false);
    put(text+0x490,UINT32_MAX);
    check(false);
    put(text+0x490,0u);
    put(info+0x50,addr_t(0));
    check(false);
    put(text+0x350,addr_t(0));
    check(false);
}

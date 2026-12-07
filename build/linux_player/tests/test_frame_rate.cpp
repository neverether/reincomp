// The Linux player's render interval above the game's 30 FPS (frame_rate.h),
// without the game: guest memory is a stand-in holding OnDemandRendering's and
// Config's statics where the game keeps them.
//   tests/run.sh BUNKER    (Linux)
#include "../frame_rate.h"
#include <cstdio>
#include <cstring>
#include <map>

namespace {
int failures=0;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); ++failures; } } while (0)
std::map<addr_t,unsigned char> memory;
template<class T> void put(addr_t at,T value) { for (size_t i=0;i<sizeof(T);++i) memory[at+i]=reinterpret_cast<unsigned char *>(&value)[i]; }
template<class T> T get(addr_t at) { T value{}; for (size_t i=0;i<sizeof(T);++i) reinterpret_cast<unsigned char *>(&value)[i]=memory[at+i]; return value; }
// A class slot -> Il2CppClass* -> klass->static_fields (+0xb8), as Statics() reads them.
void statics(addr_t slot,addr_t indirection,addr_t klass,addr_t fields) {
    put<addr_t>(slot,indirection); put<addr_t>(indirection,klass); put<addr_t>(klass+0xb8,fields);
}
constexpr addr_t onDemand=0x10000, config=0x20000;
void game(int interval,int renderRate) {
    memory.clear();
    namespace rate=bunker::windows::frame_rate;
    statics(rate::kOnDemandClassSlot,0x1000,0x2000,onDemand);
    statics(rate::kConfigClassSlot,0x3000,0x4000,config);
    put<int32_t>(onDemand,interval); put<int32_t>(config+4,renderRate);
}
}

namespace recomp {
void ReadGuestMemory(void *destination,addr_t address,size_t size) { for (size_t i=0;i<size;++i) static_cast<unsigned char *>(destination)[i]=memory[address+i]; }
void WriteGuestMemory(addr_t address,const void *source,size_t size) { for (size_t i=0;i<size;++i) memory[address+i]=static_cast<const unsigned char *>(source)[i]; }
}
extern "C" Memory *sub_82a6527c(State &,addr_t,Memory *memory) { return memory; }

int main() {
    // Display at 60: the preset's interval of 60/30 and the 30 Hz render rate are repaired, so every update is drawn.
    game(2,30); linux_frame_rate::apply(60);
    CHECK(get<int32_t>(onDemand)==1); CHECK(get<int32_t>(config+4)==60);
    // At 144 the preset drew every 4th update.
    game(4,30); linux_frame_rate::apply(144);
    CHECK(get<int32_t>(onDemand)==1); CHECK(get<int32_t>(config+4)==144);
    // An interval the game chose for another reason (not fps/30) stays.
    game(3,30); linux_frame_rate::apply(60);
    CHECK(get<int32_t>(onDemand)==3); CHECK(get<int32_t>(config+4)==60);
    // 30, and the game's own rate (0), are the game's.
    game(2,30); linux_frame_rate::apply(30);
    CHECK(get<int32_t>(onDemand)==2); CHECK(get<int32_t>(config+4)==30);
    game(2,30); linux_frame_rate::apply(0);
    CHECK(get<int32_t>(onDemand)==2); CHECK(get<int32_t>(config+4)==30);
    // Before the game's classes exist nothing is written.
    memory.clear(); linux_frame_rate::apply(60);
    CHECK(get<int32_t>(onDemand)==0);
    if (failures) return 1;
    std::puts("PASS frame rate: above 30 FPS every update is drawn, as on Windows");
}

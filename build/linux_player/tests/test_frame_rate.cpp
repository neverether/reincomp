// The Linux player's render interval above the game's 30 FPS (frame_rate.h),
// without the game: guest memory is a stand-in holding OnDemandRendering's and
// Config's statics where the game keeps them.
//   tests/run.sh BUNKER    (Linux)
#include "../frame_rate.h"
#include "../../../host/desktop_pacing.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

namespace {
int failures=0;
int presetReads=0;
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
void preset(int level) {
    // The player's Config singleton is a separate chain from its statics.
    statics(GAME_PC(873a0db0),0x5000,0x6000,0x7000);
    put<addr_t>(0x7000,0x8000); put<addr_t>(0x8010,0x9000);
    put<addr_t>(0x9010,0xa000); put<int32_t>(0xa018,level);
    put<int32_t>(config,10);
}
}

namespace recomp {
void ReadGuestMemory(void *destination,addr_t address,size_t size) {
    if (address==GAME_PC(873a0db0)) ++presetReads;
    for (size_t i=0;i<size;++i) static_cast<unsigned char *>(destination)[i]=memory[address+i];
}
void WriteGuestMemory(addr_t address,const void *source,size_t size) { for (size_t i=0;i<size;++i) memory[address+i]=static_cast<const unsigned char *>(source)[i]; }
}
extern "C" Memory *GAME_SUB(82a6527c)(State &,addr_t,Memory *memory) { return memory; }

// Stand-ins for the game's story text and follower updates (game_frame_rate.h).
namespace {
float frameTime=0, storyWait=0, moved=0, carrierTime=0;
int carrierEntries=0, notMoving=0;
float argument(State &s) { float value=0; std::memcpy(&value,&s.simd.v[0],sizeof value); return value; }
// A follower's check: not moving when it went less than the class's distance since the last frame. Both are squared.
Memory *check(addr_t limits,addr_t distance,Memory *memory) {
    notMoving+=moved*moved<get<float>(bunker::windows::frame_rate::Statics(limits)+distance);
    return memory;
}
}
extern "C" Memory *GAME_SUB(830f1df4)(State &s,addr_t,Memory *memory) {  // MessageDarkText.Update
    const addr_t text=s.gpr.x0.qword;
    const float clock=get<float>(text+0x2c)+frameTime;
    if (clock+1e-5f<storyWait) { put<float>(text+0x2c,clock); return memory; }
    put<int32_t>(text+0x28,get<int32_t>(text+0x28)+1); put<float>(text+0x2c,0.f);
    return memory;
}
extern "C" Memory *GAME_SUB(84d7ecf4)(State &,addr_t,Memory *memory) { return memory; }
extern "C" Memory *GAME_SUB(84d7ed90)(State &,addr_t,Memory *memory) { return memory; }
extern "C" Memory *GAME_SUB(837fb7c4)(State &,addr_t,Memory *memory) { return check(GAME_PC(8732f2d8),4,memory); }
extern "C" Memory *GAME_SUB(835c1220)(State &,addr_t,Memory *memory) { return check(GAME_PC(87334828),0x18,memory); }
extern "C" Memory *GAME_SUB(837f95f4)(State &s,addr_t,Memory *memory) { ++carrierEntries; carrierTime+=argument(s); return memory; }

namespace {
// Letters a text shows in four seconds, through the hook or as the game alone.
int storyLetters(int display,int fps,float wait,bool hooked=true) {
    namespace rate=bunker::windows::frame_rate;
    static addr_t text=0x100000;
    text+=0x100;  // a text of its own each time
    put<int32_t>(text+0x28,0); put<float>(text+0x2c,0.f); put<uint8_t>(text+0x30,1); put<uint8_t>(text+0x58,0);
    rate::Rate()=display; frameTime=1.f/fps; storyWait=wait;
    for (int frame=0;frame<fps*4;++frame) {
        State s{}; s.gpr.x0.qword=text; s.gpr.x30.qword=0x1234;
        if (hooked) rate::StoryTextUpdate(s,0,nullptr); else GAME_SUB(830f1df4)(s,0,nullptr);
    }
    return get<int32_t>(text+0x28);
}
void paceHooks() {
    namespace rate=bunker::windows::frame_rate;
    rate::FrameTime()=[](bool){ return frameTime; };
    // English: a letter per update, 30 a second at most. At 30 nothing is held.
    for (int fps : {60,90,120,144,240,700,1000}) CHECK(std::abs(storyLetters(fps,fps,0)-120)<=2);
    CHECK(storyLetters(30,30,0)==120);
    CHECK(storyLetters(0,240,0)==960);  // the game's own rate is left to the game
    // Japanese and Korean wait 0.08 s: the same letters on the same frames as the game alone.
    for (int fps : {60,90,144,240,700}) CHECK(storyLetters(fps,fps,.08f)==storyLetters(fps,fps,.08f,false));
    // A paused text, or one with no message, is the game's.
    const addr_t idle=0x200000;
    put<int32_t>(idle+0x28,0); put<uint8_t>(idle+0x30,1); put<uint8_t>(idle+0x58,1);
    rate::Rate()=240; frameTime=1/240.f; storyWait=0;
    for (int frame=0;frame<8;++frame) { State s{}; s.gpr.x0.qword=idle; rate::StoryTextUpdate(s,0,nullptr); }
    CHECK(get<int32_t>(idle+0x28)==8);

    // A follower's distance is a speed: 5 cm a frame at 30 is 1.5 m/s at every rate, on both strategies.
    statics(GAME_PC(8732f2d8),0x500000,0x501000,0x502000); put<float>(0x502004,0.0025f);
    statics(GAME_PC(87334828),0x510000,0x511000,0x512000); put<float>(0x512018,0.0025f);
    for (int fps : {0,30,60,240,700}) for (float speed : {0.f,1.4f,1.6f,6.f}) {
        rate::Rate()=fps; notMoving=0;
        const float elapsed=1.f/(fps?fps:240); moved=speed*elapsed;
        for (bool attached : {false,true}) {
            State s{}; std::memcpy(&s.simd.v[0],&elapsed,sizeof elapsed);
            if (attached) rate::FollowerCheck<GAME_SUB(835c1220),rate::kAttachingLimits,rate::kAttachingDistance>(s,0,nullptr);
            else rate::FollowerCheck<GAME_SUB(837fb7c4),rate::kFollowingLimits,rate::kFollowingDistance>(s,0,nullptr);
        }
        // The game's own rate keeps the game's check: at 240 frames a second everything is under 5 cm.
        CHECK(notMoving==(fps?(speed<1.5f?2:0):2));
        CHECK(get<float>(0x502004)==0.0025f); CHECK(get<float>(0x512018)==0.0025f);  // put back
    }
    // The Carrier's record: an entry per 1/60 s holding all the time that passed.
    for (int fps : {60,240,700}) {
        rate::Rate()=fps; carrierEntries=0; carrierTime=0;
        for (int frame=0;frame<fps;++frame) {
            State s{}; s.gpr.x0.qword=0x400000+fps; s.gpr.x30.qword=0x1234;
            const float elapsed=1.f/fps; std::memcpy(&s.simd.v[0],&elapsed,sizeof elapsed);
            rate::CarrierRemember(s,0,nullptr);
        }
        CHECK(std::abs(carrierEntries-60)<=2); CHECK(std::abs(carrierTime-1)<0.02f);
    }
    rate::Rate()=0;
}
}

int main() {
    // Display at 60: the preset's interval of 60/30 and the 30 Hz render rate are repaired, so every update is drawn.
    game(2,30); linux_frame_rate::apply(60);
    CHECK(get<int32_t>(onDemand)==1); CHECK(get<int32_t>(config+4)==60);
    // Live change from 60 to 120. A preset may already have divided by 60.
    put<int32_t>(onDemand,2); linux_frame_rate::apply(120);
    CHECK(get<int32_t>(onDemand)==1); CHECK(get<int32_t>(config+4)==120);
    linux_frame_rate::apply(90); CHECK(get<int32_t>(config+4)==90);
    // Respect another owner's explicit rate and a different render interval.
    game(2,45); linux_frame_rate::apply(120);
    CHECK(get<int32_t>(onDemand)==2); CHECK(get<int32_t>(config+4)==45);
    game(4,30); linux_frame_rate::apply(120);
    CHECK(get<int32_t>(onDemand)==1); CHECK(get<int32_t>(config+4)==120);
    namespace rate=bunker::windows::frame_rate;
    for (int fps : {40,60,90,120,144,165,240,1000}) {
        // Applying Low from the menu can change the interval without changing
        // the 30 Hz static that the host already replaced. Also cover startup.
        for (int initial : {30,fps}) {
            game(fps/10,initial); preset(4); linux_frame_rate::apply(fps);
            CHECK(get<int32_t>(onDemand)==1); CHECK(get<int32_t>(config+4)==fps);
            CHECK(get<int32_t>(config)==10); CHECK(rate::GraphicsLevel()==4);
        }
        // Power saving asks for the same 10 a second, at any level.
        for (int other : {0,1,2,3,5,6}) {
            game(fps/10,fps); preset(other); linux_frame_rate::apply(fps);
            CHECK(get<int32_t>(onDemand)==1);
            CHECK(rate::ReducedGraphics()==(other==3));
        }
    }
    game(12,45); preset(4); linux_frame_rate::apply(120); CHECK(get<int32_t>(onDemand)==12);
    game(5,120); preset(4); linux_frame_rate::apply(120); CHECK(get<int32_t>(onDemand)==5);
    // The game's own rate is left alone. At 30, Low and power saving draw every update too.
    game(3,30); preset(4); linux_frame_rate::apply(0); CHECK(get<int32_t>(onDemand)==3);
    linux_frame_rate::apply(30); CHECK(get<int32_t>(onDemand)==1); CHECK(get<int32_t>(config+4)==30);
    put<int32_t>(onDemand,3); linux_frame_rate::apply(120,30); CHECK(get<int32_t>(onDemand)==1);
    game(1,30); preset(4); linux_frame_rate::apply(90);
    put<int32_t>(onDemand,9); // Low was applied before a live cap change.
    linux_frame_rate::apply(120,90);
    CHECK(get<int32_t>(onDemand)==1); CHECK(get<int32_t>(config+4)==120);
    // A limit lowered to 30 while playing gives the game's own render rate back,
    // but never a value the game itself chose.
    linux_frame_rate::apply(30,120); CHECK(get<int32_t>(config+4)==30);
    linux_frame_rate::apply(144,30); CHECK(get<int32_t>(config+4)==144);
    put<int32_t>(config+4,60); linux_frame_rate::apply(30,144); CHECK(get<int32_t>(config+4)==60);
    // Best must not pay for following the graphics singleton each frame.
    game(1,240); preset(1); presetReads=0;
    for (int i=0;i<240;++i) {
        linux_frame_rate::apply(240,240);
        rate::ApplyData(240,false);
    }
    CHECK(!presetReads); CHECK(get<int32_t>(onDemand)==1);
    // Windows delegates ordinary intervals to Bunker's idle controller.
    game(12,120); preset(4); rate::ApplyData(120,false); CHECK(get<int32_t>(onDemand)==1);
    game(4,120); preset(4); rate::ApplyData(120,false); CHECK(get<int32_t>(onDemand)==4);
    game(12,120); preset(5); rate::ApplyData(120,false); CHECK(get<int32_t>(onDemand)==1);
    paceHooks();
    using namespace desktop_pacing;
    for(int rate: {60,90,120}) {
        CHECK(syncCount(true,rate,rate)==1);
        CHECK(syncCount(false,rate,rate)==0);
        CHECK(syncCount(true,rate,0)==0);
        Samples stats;
        stats.add(0,0,rate,nullptr);
        for(int i=0;i<599;++i)stats.add(1000./rate,0.1,rate,nullptr);
        CHECK(stats.late==0 && stats.count==599);
        stats.add(2000./rate,1.25,rate,nullptr);
        CHECK(stats.count==0);
        stats.add(2000./rate,1.25,rate,nullptr);
        CHECK(stats.late==1 && stats.peakPad==1.25);
        stats.add(1200,0,rate,nullptr);
        CHECK(!stats.count && !stats.late);
    }
    CHECK(syncCount(true,120,60)==0);
    // Display's V-Sync waits for the screen at every rate, on any computer.
    CHECK(syncCount(false,1000,120,true)==1 && syncCount(true,120,60,true)==1 && syncCount(false,30,0,true)==1);
    CHECK(syncCount(true,60,90)==0);
    CHECK(syncCount(true,30,30)==0);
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

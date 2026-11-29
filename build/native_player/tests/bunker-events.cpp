// Compile with g++ -std=c++17 bunker-events.cpp -o bunker-events.exe
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <map>
#include <string_view>

using addr_t=uintptr_t;
using ULONGLONG=unsigned long long;
struct Register {addr_t qword=0;};
struct State {struct {Register x0,x1,x2,x30,pc;} gpr;};
struct Memory {};
static unsigned owner=1;
static unsigned GetCurrentThreadId(){return owner;}
static ULONGLONG now=20000;
static ULONGLONG GetTickCount64(){return now;}
static void *GetModuleHandleW(const wchar_t *){return nullptr;}
static void *GetProcAddress(void *,const char *){return nullptr;}
namespace field_metadata {
template<class T> T read(addr_t address){T result;std::memcpy(&result,reinterpret_cast<void *>(address),sizeof(T));return result;}
}
namespace recomp {
static void ReadGuestMemory(void *dest,addr_t from,size_t size){std::memcpy(dest,reinterpret_cast<void *>(from),size);}
static void WriteGuestMemory(addr_t to,const void *src,size_t size){std::memcpy(reinterpret_cast<void *>(to),src,size);}
using Entry=Memory *(*)(State &,addr_t,Memory *);
static std::map<addr_t,Entry> directEntries;
static void AddGuestDirectEntry(addr_t pc,Entry handler){directEntries[pc]=handler;}
template<class F> void AddGuestProbe(addr_t,F){}
}
static addr_t handle;
struct Module {
    addr_t Symbol(addr_t,std::string_view name){
        if(name=="il2cpp_gchandle_new_weakref")return 1;
        if(name=="il2cpp_gchandle_free")return 2;
        assert(name=="il2cpp_gchandle_get_target");return 3;
    }
} module,*modules=&module;
struct Runtime {
    std::map<addr_t,addr_t> refs;
    addr_t next=0;
    unsigned triggered=0;
    bool available=false,visible=false;
    addr_t Run(addr_t pc,std::initializer_list<addr_t> args){
        const auto a=args.begin();
        switch(pc){
        case 1: refs[++next]=a[0];return next;
        case 2: refs.erase(a[0]);return 0;
        case 3: return refs.at(a[0]);
        case 0x82984420: ++triggered;*reinterpret_cast<uint8_t *>(a[0]+0x59)=1;return 0;
        case 0x829420e8: return available;
        case 0x84918de8: return a[0];
        case 0x84921f20: visible=a[1];return 0;
        default: assert(false);return 0;
        }
    }
} vm,*threads=&vm;
#include "../bunker-events.h"
static bool resumedForceIdle=false,resumedRandomAnimation=false,completedQueuedTask=false;
static bool resumedTrigger=false;
static bool resumedWaitTap=false;
static bool resumedTabEntry=false;
static bool resumedMapNotification=false;
static unsigned contentSelectCalls=0;
static unsigned hudResumes=0;
static unsigned battleEventResumes=0;
extern "C" Memory *sub_82821fcc(State &,addr_t pc,Memory *m){
    assert(pc==0x82821fcc);
    ++battleEventResumes;
    return m;
}
extern "C" Memory *sub_82788d88(State &,addr_t pc,Memory *m){
    assert(pc==0x82788d88);
    ++hudResumes;
    return m;
}
extern "C" Memory *sub_82b229ec(State &s,addr_t pc,Memory *m){
    assert(pc==0x82b229ec);
    ++contentSelectCalls;
    s.gpr.pc.qword=s.gpr.x30.qword;
    return m;
}
extern "C" Memory *sub_827c5cb8(State &,addr_t pc,Memory *m){
    assert(pc==0x827c5cb8);resumedTabEntry=true;return m;
}
extern "C" Memory *sub_827c5d48(State &,addr_t pc,Memory *m){
    assert(pc==0x827c5d48);resumedMapNotification=true;return m;
}
extern "C" Memory *sub_827c5d6c(State &,addr_t pc,Memory *m){
    assert(pc==0x827c5d6c);resumedMapNotification=true;return m;
}
extern "C" Memory *sub_827c6f24(State &,addr_t pc,Memory *m){
    assert(pc==0x827c6f24);resumedWaitTap=true;return m;
}
static std::function<void()> movementFinished;
extern "C" Memory *sub_835bc388(State &s,addr_t pc,Memory *m){
    assert(pc==0x835bc388);
    movementFinished();
    s.gpr.pc.qword=s.gpr.x30.qword;
    return m;
}
static unsigned animatorBoolWrites=0;
extern "C" Memory *sub_8532e408(State &s,addr_t pc,Memory *m){
    assert(pc==0x8532e408);
    ++animatorBoolWrites;
    s.gpr.pc.qword=s.gpr.x30.qword;
    return m;
}
extern "C" Memory *sub_8281dbe0(State &,addr_t pc,Memory *m){
    assert(pc==0x8281dbe0);resumedForceIdle=true;return m;
}
extern "C" Memory *sub_8281efb4(State &,addr_t pc,Memory *m){
    assert(pc==0x8281efb4);resumedRandomAnimation=true;return m;
}
extern "C" Memory *sub_8281ef90(State &,addr_t pc,Memory *m){
    assert(pc==0x8281ef90);resumedTrigger=true;return m;
}
extern "C" Memory *sub_840fce24(State &s,addr_t pc,Memory *m){
    assert(pc==0x840fce24 && s.gpr.x1.qword==0);
    completedQueuedTask=true;s.gpr.pc.qword=s.gpr.x30.qword;return m;
}
extern "C" Memory *sub_83291fb4(State &s,addr_t,Memory *m){s.gpr.pc.qword=s.gpr.x30.qword;return m;}
extern "C" Memory *sub_82b01eb0(State &s,addr_t,Memory *m){s.gpr.pc.qword=s.gpr.x30.qword;return m;}
static unsigned colliderLookups=0;
extern "C" Memory *sub_830ce360(State &s,addr_t,Memory *m){
    ++colliderLookups;
    s.gpr.x0.qword=42;
    s.gpr.pc.qword=s.gpr.x30.qword;
    return m;
}
struct Object {
    std::array<addr_t,32> words{};
    addr_t address(){return reinterpret_cast<addr_t>(words.data());}
    void put(size_t offset,addr_t value){std::memcpy(reinterpret_cast<void *>(address()+offset),&value,sizeof(value));}
};
static void checkHudAnimation(){
    Object runner,data,player;
    const auto resume=recomp::directEntries.at(0x82788d88);
    Memory memory{};
    for(int32_t phase:{-2,-1,0,1}) for(bool alive:{false,true}) {
        runner.put(0x10,static_cast<uint32_t>(phase));
        runner.put(0x10+0x18,data.address());
        data.put(0x10,player.address());
        player.put(0x10,alive);
        player.put(0x40,0xab01);
        State s{};
        s.gpr.x0.qword=runner.address();
        s.gpr.x1.qword=11;
        s.gpr.x30.qword=42;
        hudResumes=0;
        assert(resume(s,0x82788d88,&memory)==&memory && hudResumes==1);
        assert(field_metadata::read<uint16_t>(player.address()+0x40)==(phase==1 && !alive?0xab00:0xab01));
        assert(field_metadata::read<int32_t>(runner.address()+0x10)==phase);
        assert(s.gpr.x0.qword==runner.address() && s.gpr.x1.qword==11 && s.gpr.x30.qword==42);
    }
    State s{};
    hudResumes=0;
    resume(s,0x82788d88,&memory);
    s.gpr.x0.qword=runner.address();
    runner.put(0x10,1);
    runner.put(0x10+0x18,0);
    resume(s,0x82788d88,&memory);
    runner.put(0x10+0x18,data.address());
    data.put(0x10,0);
    resume(s,0x82788d88,&memory);
    assert(hudResumes==3);
}
static void checkBattleEventSequence(){
    Object runner,controller,machine;
    const auto task=runner.address()+0x10;
    const auto resume=recomp::directEntries.at(0x82821fcc);
    Memory memory{};
    for(int32_t phase:{-2,-1,0,1})for(bool alive:{false,true}){
        machine.put(0x10,alive);
        for(auto owner:{controller.address(),addr_t(0)})for(auto target:{machine.address(),addr_t(0)}){
            runner.put(0x10,static_cast<uint32_t>(phase));
            runner.put(0x10+0x18,owner);
            runner.put(0x10+0x28,3);
            controller.put(0x18,target);
            State s{};
            s.gpr.x0.qword=runner.address();
            s.gpr.x1.qword=17;
            s.gpr.x30.qword=42;
            battleEventResumes=0;
            completedQueuedTask=false;
            assert(resume(s,0x82821fcc,&memory)==&memory);
            const bool retired=phase==0 && owner && target && !alive;
            assert(completedQueuedTask==retired && battleEventResumes==unsigned(!retired));
            assert(field_metadata::read<int32_t>(task)==(retired?-2:phase));
            assert(field_metadata::read<int32_t>(task+0x28)==(retired?0:3));
            if(retired){
                assert(s.gpr.x0.qword==task+8 && s.gpr.pc.qword==42);
                s.gpr.x0.qword=runner.address();
                completedQueuedTask=false;
                resume(s,0x82821fcc,&memory);
                assert(!completedQueuedTask && battleEventResumes==1);
            }else{
                assert(s.gpr.x0.qword==runner.address() && s.gpr.x1.qword==17);
            }
        }
    }
    State empty{};
    battleEventResumes=0;
    completedQueuedTask=false;
    resume(empty,0x82821fcc,&memory);
    assert(!completedQueuedTask && battleEventResumes==1);
}
static void checkPicturebookForceIdle(){
    Object runner,player,timeline,director;
    const auto task=runner.address()+0x10;
    runner.put(0x10+0x20,player.address());
    player.put(0x28,timeline.address());
    timeline.put(0x48,director.address());
    for(int32_t phase:{-1,0,1})for(bool active:{false,true})for(bool alive:{false,true}){
        runner.put(0x10,static_cast<uint32_t>(phase));
        runner.put(0x10+0x38,5);
        timeline.put(0x60,active);
        director.put(0x10,alive);
        State s{};
        s.gpr.x0.qword=runner.address();s.gpr.x1.qword=17;s.gpr.x30.qword=42;
        Memory memory{};
        resumedForceIdle=completedQueuedTask=false;
        assert(recomp::directEntries.at(0x8281dbe0)(s,0x8281dbe0,&memory)==&memory);
        const bool unloaded=phase>=0 && active && !alive;
        assert(completedQueuedTask==unloaded && resumedForceIdle==!unloaded);
        assert(field_metadata::read<int32_t>(task)==(unloaded?-2:phase));
        assert(field_metadata::read<int32_t>(task+0x38)==(unloaded?0:5));
        if(unloaded)assert(s.gpr.x0.qword==task+8 && s.gpr.pc.qword==42);
        else assert(s.gpr.x0.qword==runner.address() && s.gpr.x1.qword==17);
    }
}
static void checkOrganizationListSelection(){
    const auto entry=recomp::directEntries.find(0x82b229ec);
    assert(entry!=recomp::directEntries.end());
    Object selector,live,removed;
    live.put(0x10,1);
    for(auto caller:{0x82ea0660u,0x82ea065cu})for(auto item:{live.address(),removed.address(),addr_t(0)}){
        State s{};
        s.gpr.x0.qword=selector.address();
        s.gpr.x1.qword=item;
        s.gpr.x30.qword=caller;
        Memory memory{};
        contentSelectCalls=0;
        assert(entry->second(s,0x82b229ec,&memory)==&memory);
        const bool obsolete=caller==0x82ea0660u && item==removed.address();
        assert(contentSelectCalls==(obsolete?0u:1u));
        assert(s.gpr.pc.qword==caller && s.gpr.x0.qword==selector.address() && s.gpr.x1.qword==item);
    }
}
static void checkWorldMapNotification(bool showing){
    Object runner,cell,layout,animator;
    const auto task=runner.address()+0x10;
    runner.put(0x10+0x18,cell.address());
    const addr_t pc=showing?0x827c5d6c:0x827c5d48;
    const size_t awaiter=showing?0x28:0x30;
    auto resume=recomp::directEntries.at(pc);
    for(int32_t phase:{-1,0,1,-2})for(bool cellAlive:{false,true})for(bool layoutAlive:{false,true})for(bool animatorAlive:{false,true}){
        runner.put(0x10,static_cast<uint32_t>(phase));
        runner.put(0x10+awaiter,0xfeedface00000007ULL);
        cell.put(0x10,cellAlive);
        cell.put(0x38,layout.address());
        cell.put(0x30,animator.address());
        layout.put(0x10,layoutAlive);
        animator.put(0x10,animatorAlive);
        State s{};
        s.gpr.x0.qword=runner.address();s.gpr.x1.qword=17;s.gpr.x30.qword=42;
        Memory memory{};
        resumedMapNotification=completedQueuedTask=false;
        assert(resume(s,pc,&memory)==&memory);
        const bool expired=(phase==0 || (!showing && phase==1)) && (!cellAlive || !layoutAlive || (showing && !animatorAlive));
        assert(completedQueuedTask==expired && resumedMapNotification==!expired);
        assert(field_metadata::read<int32_t>(task)==(expired?-2:phase));
        assert(field_metadata::read<addr_t>(task+awaiter)==(expired?0xfeedface00000000ULL:0xfeedface00000007ULL));
        if(expired)assert(s.gpr.x0.qword==task+8 && s.gpr.pc.qword==42);
        else assert(s.gpr.x0.qword==runner.address() && s.gpr.x1.qword==17);
    }
}
static void checkVerticalTabEntry(){
    Object runner,tab,content;
    const auto task=runner.address()+0x10;
    runner.put(0x10+0x18,tab.address());
    const auto entry=recomp::directEntries.find(0x827c5cb8);
    assert(entry!=recomp::directEntries.end());
    for(int32_t phase:{-1,0,1,-2})for(bool tabAlive:{false,true})for(bool contentAlive:{false,true}){
        runner.put(0x10,static_cast<uint32_t>(phase));
        runner.put(0x10+0x44,7);
        runner.put(0x10+0x48,content.address());
        tab.put(0x10,tabAlive);
        tab.put(0x40,content.address());
        content.put(0x10,contentAlive);
        State s{};
        s.gpr.x0.qword=runner.address();s.gpr.x1.qword=17;s.gpr.x30.qword=42;
        Memory memory{};
        resumedTabEntry=completedQueuedTask=false;
        assert(entry->second(s,0x827c5cb8,&memory)==&memory);
        const bool expired=phase==0 && (!tabAlive || !contentAlive);
        assert(completedQueuedTask==expired && resumedTabEntry==!expired);
        assert(field_metadata::read<int32_t>(task)==(expired?-2:phase));
        assert(field_metadata::read<int32_t>(task+0x44)==(expired?0:7));
        assert(field_metadata::read<addr_t>(task+0x48)==content.address());
        if(expired)assert(s.gpr.x0.qword==task+8 && s.gpr.pc.qword==42);
        else assert(s.gpr.x0.qword==runner.address() && s.gpr.x1.qword==17);
    }
}
static void checkWaitTap(){
    Object runner,view,animation,canvas;
    const auto task=runner.address()+0x10;
    runner.put(0x10+0x18,view.address());
    view.put(0x20,animation.address());
    auto entry=recomp::directEntries.find(0x827c6f24);
    assert(entry!=recomp::directEntries.end());
    for(int32_t phase:{-1,0,-2})for(auto group:{addr_t(0),canvas.address()})for(bool alive:{false,true}){
        runner.put(0x10,static_cast<uint32_t>(phase));
        runner.put(0x10+0x30,7);
        animation.put(0x18,group);
        canvas.put(0x10,alive);
        State s{};
        s.gpr.x0.qword=runner.address();s.gpr.x1.qword=17;s.gpr.x30.qword=42;
        Memory memory{};
        resumedWaitTap=completedQueuedTask=false;
        assert(entry->second(s,0x827c6f24,&memory)==&memory);
        const bool unloaded=phase==0 && group && !alive;
        assert(completedQueuedTask==unloaded && resumedWaitTap==!unloaded);
        assert(field_metadata::read<int32_t>(task)==(unloaded?-2:phase));
        assert(field_metadata::read<int32_t>(task+0x30)==(unloaded?0:7));
        if(unloaded)assert(s.gpr.x0.qword==task+8 && s.gpr.pc.qword==42);
        else assert(s.gpr.x0.qword==runner.address() && s.gpr.x1.qword==17);
    }
}
static void checkRandomAnimationWait(){
    Object runner,player,animator;
    const auto task=runner.address()+0x10;
    runner.put(0x10+0x18,player.address());
    for(int32_t phase:{-1,0,-2})for(auto target:{addr_t(0),animator.address()})for(bool alive:{false,true}){
        runner.put(0x10,static_cast<uint32_t>(phase));
        runner.put(0x10+0x28,5);
        player.put(0x40,target);
        animator.put(0x10,alive);
        State s{};
        s.gpr.x0.qword=runner.address();s.gpr.x1.qword=17;s.gpr.x30.qword=42;
        Memory memory{};
        resumedRandomAnimation=completedQueuedTask=false;
        assert(recomp::directEntries.at(0x8281efb4)(s,0x8281efb4,&memory)==&memory);
        const bool unloaded=phase==0 && target && !alive;
        assert(completedQueuedTask==unloaded && resumedRandomAnimation==!unloaded);
        assert(field_metadata::read<int32_t>(task)==(unloaded?-2:phase));
        assert(field_metadata::read<int32_t>(task+0x28)==(unloaded?0:5));
        if(unloaded)assert(s.gpr.x0.qword==task+8 && s.gpr.pc.qword==42);
        else assert(s.gpr.x0.qword==runner.address() && s.gpr.x1.qword==17);
    }
}
static void checkRandomAnimationTrigger(){
    Object runner,player,animator;
    const auto task=runner.address()+0x10;
    const auto reference=player.address();
    for(int32_t phase:{-2,-1,0,1})for(auto target:{addr_t(0),animator.address()})for(bool alive:{false,true}){
        runner.put(0x10,static_cast<uint32_t>(phase));
        runner.put(0x10+0x18,player.address());
        runner.put(0x10+0x28,7);
        runner.put(0x10+0x30,reference);
        player.put(0x40,target);
        animator.put(0x10,alive);
        State s{};
        s.gpr.x0.qword=runner.address();s.gpr.x1.qword=17;s.gpr.x30.qword=42;
        Memory memory{};
        resumedTrigger=completedQueuedTask=false;
        assert(recomp::directEntries.at(0x8281ef90)(s,0x8281ef90,&memory)==&memory);
        const bool unloaded=phase==1 && target && !alive;
        assert(completedQueuedTask==unloaded && resumedTrigger==!unloaded);
        assert(field_metadata::read<int32_t>(task)==(unloaded?-2:phase));
        assert(field_metadata::read<addr_t>(task+0x30)==(unloaded?0:reference));
        assert(field_metadata::read<addr_t>(task+0x28)==7);
        if(unloaded)assert(s.gpr.x0.qword==task+8 && s.gpr.pc.qword==42);
        else assert(s.gpr.x0.qword==runner.address() && s.gpr.x1.qword==17);
    }
}
static void checkMarkerAnimatorBool(){
    Object live,unloaded;
    live.put(0x10,1);
    Memory memory{};
    for(auto animator:{addr_t(0),live.address(),unloaded.address()}){
        for(auto caller:{0x835f68d4u,0x1234u}){
            for(auto value:{0u,1u}){
                State s{};
                s.gpr.x0.qword=animator;
                s.gpr.x1.qword=0xb66604ad;
                s.gpr.x2.qword=value;
                s.gpr.x30.qword=caller;
                animatorBoolWrites=0;
                assert(recomp::directEntries.at(0x8532e408)(s,0x8532e408,&memory)==&memory);
                const bool staleMarker=caller==0x835f68d4u && animator==unloaded.address();
                assert(animatorBoolWrites==(staleMarker?0u:1u));
                assert(s.gpr.pc.qword==caller && s.gpr.x0.qword==animator);
                assert(s.gpr.x1.qword==0xb66604ad && s.gpr.x2.qword==value);
            }
        }
    }
}
static void checkWaypointFinalRotation(){
    Object strategy,provider,type,transform;
    provider.put(0,type.address());
    provider.put(0x10,transform.address());
    Memory memory{};
    for(const char *name:{"RotateRotateTargetAfterMovingTransform","RotateRotateTargetAfterMovingActorController"}){
        type.put(0x10,reinterpret_cast<addr_t>(name));
        for(auto target:{addr_t(0),provider.address()})for(bool unload:{false,true}){
            for(auto caller:{0x83800ba0u,0x1234u}){
                State s{};
                s.gpr.x0.qword=strategy.address();
                s.gpr.x30.qword=caller;
                transform.put(0x10,1);
                strategy.put(0x90,0);
                unsigned completions=0;
                movementFinished=[&]{
                    ++completions;
                    strategy.put(0x90,target);
                    if(unload)transform.put(0x10,0);
                };
                assert(recomp::directEntries.at(0x835bc388)(s,0x835bc388,&memory)==&memory);
                const bool skipTurn=caller==0x83800ba0u && unload && std::string_view(name)=="RotateRotateTargetAfterMovingTransform";
                assert(field_metadata::read<addr_t>(strategy.address()+0x90)==(skipTurn?0:target));
                assert(completions==1 && s.gpr.pc.qword==caller);
            }
        }
    }
    movementFinished={};
}
int main(){
    bunker_events::install();
    checkPicturebookForceIdle();
    checkWaitTap();
    checkVerticalTabEntry();
    checkWorldMapNotification(true);
    checkWorldMapNotification(false);
    checkOrganizationListSelection();
    checkRandomAnimationWait();
    checkRandomAnimationTrigger();
    checkHudAnimation();
    checkBattleEventSequence();
    checkMarkerAnimatorBool();
    checkWaypointFinalRotation();
    using namespace bunker_events;
    Object stay,enter,stayType,enterType,state,list,items,zone,collider;
    stayType.put(0x10,reinterpret_cast<addr_t>("EventTriggerOnStayCollision"));
    enterType.put(0x10,reinterpret_cast<addr_t>("EventTriggerOnEnterCollision"));
    stay.put(0,stayType.address());enter.put(0,enterType.address());
    stay.put(0x50,zone.address());enter.put(0x58,zone.address());collider.put(0x10,1);
    state.put(0x48,list.address());list.put(0x10,items.address());list.put(0x18,2);
    items.put(0x20,stay.address());items.put(0x28,enter.address());
    State s{};
    Memory memory{};
    Object liveActor,destroyedActor;
    liveActor.put(0x10,1);
    for(auto actor:{liveActor.address(),destroyedActor.address(),addr_t(0)}){
        for(auto caller:{0x82983a50u,0x8298449cu,0x82983a54u}){
            s.gpr.x0.qword=actor;
            s.gpr.x30.qword=caller;
            s.gpr.pc.qword=0x830ce360;
            colliderLookups=0;
            assert(actorCollider(s,0x830ce360,&memory)==&memory);
            const bool collisionCallback=caller==0x82983a50u || caller==0x8298449cu;
            const bool expired=actor==destroyedActor.address() && collisionCallback;
            assert(colliderLookups==(expired?0u:1u));
            assert(s.gpr.x0.qword==(expired?0u:42u) && s.gpr.pc.qword==caller);
        }
    }
    auto cross=[&]{s.gpr.x0.qword=zone.address();s.gpr.x1.qword=collider.address();entered(s);};
    auto arm=[&]{s.gpr.x1.qword=state.address();changingState(s);};
    auto update=[&]{s.gpr.x0.qword=stay.address();updateStay(s);};
    cross();now+=1500;arm();update();update();
    assert(vm.triggered==1 && activeFallbacks==0);
    stay.put(0x58,0);now+=11000;arm();update();assert(vm.triggered==1);
    cross();collider.put(0x10,0);arm();update();assert(vm.triggered==1);
    collider.put(0x10,1);cross();vm.refs[crossings[nextCrossing-1].collider.id]=0;
    // The older crossing must have the same destroyed-collider outcome.
    vm.refs[crossings[nextCrossing-2].collider.id]=0;
    arm();update();assert(vm.triggered==1);
    enter.put(0x58,0);arm();assert(activeFallbacks==0);
    Object view,button;view.put(0x90,button.address());s.gpr.x0.qword=view.address();
    vm.visible=true;showTimetable(s,0,nullptr);assert(!vm.visible);
    vm.available=true;showTimetable(s,0,nullptr);assert(vm.visible);
    std::puts("Picturebook, tap prompt, vertical tab and animation task completion, battle event sequence and HUD animation lifetime, marker Animator lifetime, waypoint final rotation, story zone re-entry, actor teardown, collider lifetime, and Guerrilla availability passed.");
}

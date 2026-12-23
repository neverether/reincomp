#pragma once
#include "../../game/guest.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
extern "C" uint32_t __bunker_guest_poll_requested();
// Accelerate known table queries and inventory checks in the two 3.7.1 players.
namespace master_table_queries {
extern "C" Memory *GAME_SUB(847c006c)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(827bf094)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(8307e034)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(843d6fa4)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(843d6244)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(827b8fd8)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(827bf650)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(83493014)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(82a6d1dc)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(82945d40)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(829482d4)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(8287f7c8)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(83f3ff48)(State &,addr_t,Memory *);
extern "C" Memory *GAME_SUB(847bf608)(State &,addr_t,Memory *);
constexpr addr_t firstRow=GAME_PC(827bf158),groupRows=GAME_PC(827bf21c);
// CalculatorQuest.IsValidEventQuestTerm filters schedule rows by QuestId,
// then evaluates the date and cron rules for all matching rows.
constexpr addr_t eventQuestSchedule=GAME_PC(8273de30);
// MainStoryHierarchy.GenerateQuestAndSceneTable filters EntityMQuestScene
// by QuestId (row+0x14) for the EntityMQuest captured by its delegate in x22.
constexpr addr_t scenesForQuest=GAME_PC(8307e2a0);
// CalculatorMemoryStatus.CreateSubDataOutgameMemoryStatus captures the
// user ID and memoir UUID in x19. Its Where predicate (0x82a9ba6c) tests
// the 64-bit ID, then String.op_Equality on the UUID.
constexpr addr_t memoirSubstats=GAME_PC(82a9b2c8);
// CalculatorShop.EntityMShopItemContentPossession filters by ShopItemId
// at offset 0x10 on both the captured object and the row.
constexpr addr_t shopContents=GAME_PC(8286a66c);
constexpr addr_t abilityBehaviour=GAME_PC(835dfa18);
constexpr addr_t powerReference=GAME_PC(8357dba4);
constexpr addr_t shopCell=GAME_PC(83758618);
constexpr addr_t shopGroup=GAME_PC(8358820c);
constexpr addr_t abilityLevel=GAME_PC(835e01ec),powerParameter=GAME_PC(83579f58);
constexpr addr_t weaponEvolution=GAME_PC(82da10c8),stainedGlass=GAME_PC(82d9c398);
constexpr addr_t evolutionRows=GAME_PC(827b9350),evolutionCheck=GAME_PC(827b91c8);
constexpr addr_t verifyMemoir=GAME_PC(82a6dedc),memoirReady=GAME_PC(87989a88);
static thread_local bool compareOriginal=false;
using VerifyQuery = void (*)(uint32_t);
static VerifyQuery verifyQuery=nullptr;
static std::thread::id verificationThread;
static thread_local uint64_t originalRows=0,candidateRows=0;
static thread_local bool sweepStarted=false;
static thread_local std::vector<int32_t> verifyIds;
struct Range { addr_t array; int32_t first,last; uint8_t ascending,hasValue; };
template<class T> static T read(addr_t at){T v;std::memcpy(&v,reinterpret_cast<void *>(at),sizeof(v));return v;}

// The shared reference-type RangeView indexer is the inner loop of deck,
// status and shop queries. Keep the game's checks and exceptions on every
// exceptional case, including a class which still needs initialization.
constexpr addr_t indexReady=GAME_PC(8799ca94);
static Memory *rangeItem(State &s,addr_t pc,Memory *memory){
    const auto source=s.gpr.x0.qword,method=s.gpr.x2.qword;
    auto fallback=[&]{return GAME_SUB(847bf608)(s,pc,memory);};
    if(!source || !method || __bunker_guest_poll_requested() ||
       !(__remill_read_memory_8(memory,indexReady)&1))return fallback();
    const auto view=read<Range>(source);
    const auto index=uint32_t(s.gpr.x1.dword);
    if(!view.hasValue || !view.array || view.first<0 || view.last<view.first ||
       index>uint32_t(view.last-view.first) || view.last==INT32_MAX)return fallback();
    const auto klass=read<addr_t>(method+0x18);
    if(!klass || !(read<uint8_t>(klass+0x12e)&1))return fallback();
    const auto pos=view.ascending?view.first+index:view.last-index;
    if(pos>=read<uint32_t>(view.array+0x18))return fallback();
    s.gpr.x0.qword=read<addr_t>(view.array+0x20+sizeof(addr_t)*pos);
    s.gpr.pc.qword=s.gpr.x30.qword;
    return memory;
}

struct Bounds { int32_t first=0,last=-1; };

// The generated indexes below are sorted by one or two signed integers
// at row+0x10. ValueTuple<int,int> is packed low field first on AArch64.
// Read rows from the live index, including duplicates at both endpoints.
struct PairKey {
    int32_t id,step;
    bool operator<(PairKey b) const {
        return id<b.id || (id==b.id && step<b.step);
    }
};
template<class Key>
static bool keyBounds(addr_t array,Key low,Key high,Bounds &result){
    const auto length=read<addr_t>(array+0x18);
    if(!length || length>INT32_MAX || high<low)return false;
    auto rowAt=[array](int32_t i){return read<addr_t>(array+0x20+sizeof(addr_t)*i);};
    int32_t first=0,end=int32_t(length);
    while(first<end){
        const int32_t mid=first+(end-first)/2;
        const auto row=rowAt(mid);
        if(!row)return false;
        if(read<Key>(row+0x10)<low)first=mid+1;
        else end=mid;
    }
    int32_t past=first;
    end=int32_t(length);
    while(past<end){
        const int32_t mid=past+(end-past)/2;
        const auto row=rowAt(mid);
        if(!row)return false;
        if(high<read<Key>(row+0x10))end=mid;
        else past=mid+1;
    }
    if(first==past)return false; // Leave empty-range sentinels to the game.
    result={first,past-1};
    return true;
}

template<class Key,recomp::Entry original>
static Memory *sortedRange(State &s,addr_t pc,Memory *memory){
    const auto caller=s.gpr.x30.qword, array=s.gpr.x0.qword;
    constexpr bool pair=sizeof(Key)==8;
    const bool known=pair
        ? caller==abilityBehaviour || caller==powerReference || caller==shopCell || caller==shopGroup
        : caller==abilityLevel || caller==powerParameter || caller==weaponEvolution || caller==stainedGlass;
    const auto method=pair?s.gpr.x6.qword:s.gpr.x4.qword, destination=s.gpr.x8.qword;
    if(!known || !array || !method || !destination || !s.gpr.x1.qword || !s.gpr.x2.qword ||
       __bunker_guest_poll_requested())return original(s,pc,memory);
    // The original initializes the declaring class before building its view.
    const auto klass=read<addr_t>(method+0x18);
    Key low,high;
    std::memcpy(&low,&s.gpr.x3.qword,sizeof(low));
    if constexpr(pair)std::memcpy(&high,&s.gpr.x4.qword,sizeof(high));
    else high=low;
    Bounds bounds;
    if(!klass || !(read<uint8_t>(klass+0x12e)&1) || !keyBounds(array,low,high,bounds))
        return original(s,pc,memory);
    Range view{};
    view.array=array;
    view.first=bounds.first;
    view.last=bounds.last;
    view.ascending=pair?(s.gpr.x5.qword&1):1;
    view.hasValue=1;
    recomp::WriteGuestMemory(destination,&view,sizeof(view));
    s.gpr.pc.qword=caller;
    return memory;
}

static void setBounds(addr_t destination,Bounds bounds){
    const uint8_t hasValue=bounds.last>=bounds.first;
    std::memcpy(reinterpret_cast<void *>(destination+8),&bounds.first,sizeof(bounds.first));
    std::memcpy(reinterpret_cast<void *>(destination+12),&bounds.last,sizeof(bounds.last));
    std::memcpy(reinterpret_cast<void *>(destination+0x11),&hasValue,1);
}

// CanLimitBreakByWeapon checks many inventory entries against the same
// Select(row => row.WeaponId). Keep only the projected integers for this
// synchronous call. All cost, ownership and UUID tests still run in-game.
struct EvolutionGroup {
    inline static thread_local EvolutionGroup *current=nullptr;
    EvolutionGroup *previous=current;
    std::vector<int32_t> ids;
    EvolutionGroup(){current=this;}
    ~EvolutionGroup(){current=previous;}
    EvolutionGroup(const EvolutionGroup &)=delete;
    EvolutionGroup &operator=(const EvolutionGroup &)=delete;

    void capture(const Range &view){
        ids.clear();
        if(!view.array || !view.hasValue || view.first<0 || view.last<view.first ||
           size_t(view.last)>=read<size_t>(view.array+0x18))return;
        for(size_t i=view.first;i<=size_t(view.last);++i){
            const auto row=read<addr_t>(view.array+0x20+sizeof(addr_t)*i);
            if(!row){ids.clear();return;}
            ids.push_back(read<int32_t>(row+0x18));
        }
    }
};
static Memory *canLimitBreak(State &s,addr_t pc,Memory *memory){
    EvolutionGroup group;
    return GAME_SUB(827b8fd8)(s,pc,memory);
}
static Memory *getEvolutionRows(State &s,addr_t pc,Memory *memory){
    auto *group=EvolutionGroup::current;
    const auto caller=s.gpr.x30.qword,destination=s.gpr.x8.qword;
    auto result=GAME_SUB(827bf650)(s,pc,memory);
    if(group && caller==evolutionRows && destination && s.gpr.pc.qword==caller)
        group->capture(read<Range>(destination));
    return result;
}
static Memory *containsWeapon(State &s,addr_t pc,Memory *memory){
    const auto *group=EvolutionGroup::current;
    if(s.gpr.x30.qword!=evolutionCheck || !group || group->ids.empty() ||
       !s.gpr.x0.qword || __bunker_guest_poll_requested())
        return GAME_SUB(83493014)(s,pc,memory);
    const auto id=int32_t(s.gpr.x1.dword);
    s.gpr.x0.qword=std::find(group->ids.begin(),group->ids.end(),id)!=group->ids.end();
    s.gpr.pc.qword=evolutionCheck;
    return memory;
}

// The scene table is immutable throughout this synchronous hierarchy build.
// Store only positions, and discard them when the original method returns.
struct SceneIndex {
    inline static thread_local SceneIndex *current=nullptr;
    SceneIndex *previous=current;
    addr_t array=0;
    int32_t last=-1;
    bool valid=false;
    std::unordered_map<int32_t,Bounds> byQuest;

    SceneIndex(){current=this;}
    ~SceneIndex(){current=previous;}
    SceneIndex(const SceneIndex &)=delete;
    SceneIndex &operator=(const SceneIndex &)=delete;

    void narrow(addr_t destination,const Range &view,int32_t quest){
        if(view.array!=array || view.last!=last){
            array=view.array;
            last=view.last;
            byQuest.clear();
            valid=true;
            for(size_t i=0;i<=size_t(last);++i){
                const auto row=read<addr_t>(array+0x20+sizeof(addr_t)*i);
                if(!row){valid=false;break;} // Preserve the managed predicate's exception.
                auto &bounds=byQuest[read<int32_t>(row+0x14)];
                if(bounds.last<0)bounds.first=int32_t(i);
                bounds.last=int32_t(i);
            }
        }
        if(valid){
            const auto match=byQuest.find(quest);
            setBounds(destination,match==byQuest.end()?Bounds{}:match->second);
        }
    }
};
static Memory *generateScenes(State &s,addr_t pc,Memory *memory){
    SceneIndex index;
    return GAME_SUB(8307e034)(s,pc,memory);
}

// Best-power calculation sorts overlapping equipment in each saved deck.
// Use the actual culture's answer for repeated pairs of short strings. Keep
// neither the strings nor comparisons beyond this synchronous list build.
struct DeckSort {
    inline static thread_local DeckSort *current=nullptr;
    DeckSort *previous=current;
    addr_t culture=0;
    std::unordered_map<std::u16string,uint64_t> comparisons;
    DeckSort(){current=this;}
    ~DeckSort(){current=previous;}
    DeckSort(const DeckSort &)=delete;
    DeckSort &operator=(const DeckSort &)=delete;
};
static Memory *buildDeckList(State &s,addr_t pc,Memory *memory){
    DeckSort sort;
    return GAME_SUB(8287f7c8)(s,pc,memory);
}
static Memory *compareDeckText(State &s,addr_t pc,Memory *memory){
    auto *sort=DeckSort::current;
    const auto culture=s.gpr.x0.qword,a=s.gpr.x1.qword,b=s.gpr.x2.qword,caller=s.gpr.x30.qword;
    auto fallback=[&]{return GAME_SUB(83f3ff48)(s,pc,memory);};
    if(!sort || !culture || !a || !b || s.gpr.x3.dword || __bunker_guest_poll_requested() ||
       (sort->culture && sort->culture!=culture))return fallback();
    const auto na=read<uint32_t>(a+0x10),nb=read<uint32_t>(b+0x10);
    if(na>64 || nb>64)return fallback();
    sort->culture=culture;
    // Length-prefix the first string so embedded nulls and different splits
    // of the same characters cannot alias. Copy the UTF-16 payloads once.
    std::u16string key(1+na+nb,0);
    key[0]=char16_t(na);
    std::memcpy(key.data()+1,reinterpret_cast<const void *>(a+0x14),na*2);
    std::memcpy(key.data()+1+na,reinterpret_cast<const void *>(b+0x14),nb*2);
    auto it=sort->comparisons.find(key);
    if(it!=sort->comparisons.end()){
        s.gpr.x0.qword=it->second;
        s.gpr.pc.qword=caller;
        return memory;
    }
    auto result=fallback();
    if(s.gpr.pc.qword==caller && sort->comparisons.size()<16384)
        sort->comparisons.emplace(std::move(key),uint64_t(s.gpr.x0.qword));
    return result;
}

// CreateQuestBonusGohobiList repeatedly enumerates the same deferred Where
// inside Any. Predicate b__3 selects a source by kind (+0x1c), then b__9
// or b__10 compares the target ID (+0x20). Ask the game once per pair for
// this quest only. A different closure must never inherit those answers.
struct QuestBonus {
    inline static thread_local QuestBonus *current=nullptr;
    QuestBonus *previous=current;
    addr_t closure=0;
    std::unordered_map<uint64_t,bool> matches;
    QuestBonus(){current=this;}
    ~QuestBonus(){current=previous;}
    QuestBonus(const QuestBonus &)=delete;
    QuestBonus &operator=(const QuestBonus &)=delete;
};
static Memory *questBonuses(State &s,addr_t pc,Memory *memory){
    QuestBonus scope;
    return GAME_SUB(82945d40)(s,pc,memory);
}
static Memory *matchesBonus(State &s,addr_t pc,Memory *memory){
    auto *scope=QuestBonus::current;
    const auto closure=s.gpr.x0.qword,row=s.gpr.x1.qword,caller=s.gpr.x30.qword;
    if(!scope || !closure || !row || __bunker_guest_poll_requested() ||
       (scope->closure && scope->closure!=closure))return GAME_SUB(829482d4)(s,pc,memory);
    scope->closure=closure;
    const auto key=read<uint64_t>(row+0x1c);
    auto match=scope->matches.find(key);
    if(match!=scope->matches.end()){
        s.gpr.x0.qword=match->second;
        s.gpr.pc.qword=caller;
        return memory;
    }
    auto result=GAME_SUB(829482d4)(s,pc,memory);
    if(s.gpr.pc.qword==caller && s.gpr.x0.qword<=1)
        scope->matches.emplace(key,s.gpr.x0.qword!=0);
    return result;
}

static bool sameId(addr_t id,addr_t key,int32_t length){
    return id==key || (id && read<int32_t>(id+0x10)==length &&
        !std::memcmp(reinterpret_cast<const void *>(id+0x14),
                     reinterpret_cast<const void *>(key+0x14),size_t(length)*sizeof(char16_t)));
}

// VerifyOrganizedMemory tests every deck against each inventory entry.
// The two Select/Where chains project non-null actors' memoir lists, then
// non-empty UUIDs. Only traverse arrays and concrete List<T> instances. Other
// IEnumerable implementations can have observable enumeration behaviour.
struct ListView {
    addr_t array;
    int32_t count;
    bool open(addr_t list,const char *arrayName){
        if(!list)return false;
        const auto type=read<addr_t>(list);
        const auto name=type?read<addr_t>(type+0x10):0;
        if(!name)return false;
        if(!std::strcmp(reinterpret_cast<const char *>(name),arrayName)){
            const auto length=read<size_t>(list+0x18);
            if(length>INT32_MAX)return false;
            array=list;
            count=int32_t(length);
            return true;
        }
        if(std::strcmp(reinterpret_cast<const char *>(name),"List`1"))return false;
        array=read<addr_t>(list+0x10);
        count=read<int32_t>(list+0x18);
        return array && count>=0 && size_t(count)<=read<size_t>(array+0x18);
    }
    addr_t at(int32_t i)const{return read<addr_t>(array+0x20+sizeof(addr_t)*i);}
};
static Memory *organizedMemoir(State &s,addr_t pc,Memory *memory){
    const auto deck=s.gpr.x0.qword,key=s.gpr.x1.qword;
    auto fallback=[&]{return GAME_SUB(82a6d1dc)(s,pc,memory);};
    if(s.gpr.x30.qword!=verifyMemoir || !deck || !key || __bunker_guest_poll_requested() ||
       !(__remill_read_memory_8(memory,memoirReady)&1))return fallback();
    const auto length=read<int32_t>(key+0x10);
    ListView actors,memories;
    if(length<=0 || !actors.open(read<addr_t>(deck+0x28),"DataDeckActor[]"))return fallback();
    bool found=false;
    for(int32_t i=0;i<actors.count && !found;++i){
        const auto actor=actors.at(i);
        const auto items=actor?read<addr_t>(actor+0x48):0;
        if(!items)continue;
        if(!memories.open(items,"DataOutgameMemory[]"))return fallback();
        for(int32_t j=0;j<memories.count;++j){
            const auto row=memories.at(j);
            if(row && sameId(read<addr_t>(row+0x60),key,length)){
                found=true;
                break;
            }
        }
    }
    s.gpr.x0.qword=found;
    s.gpr.pc.qword=verifyMemoir;
    return memory;
}

// Restrict the original Where to the span of matching rows. These tables
// can change between calls, so never retain a user's rows or UUIDs.
static void narrowMemoir(addr_t destination,const Range &view,addr_t closure){
    const auto user=read<uint64_t>(closure+0x10);
    const auto key=read<addr_t>(closure+0x18);
    if(!key || size_t(view.last)>=read<size_t>(view.array+0x18))return;
    const auto length=read<int32_t>(key+0x10);
    if(length<=0)return;
    Bounds matches;
    for(size_t i=0;i<=size_t(view.last);++i){
        const auto row=read<addr_t>(view.array+0x20+sizeof(addr_t)*i);
        if(!row)return; // Preserve the predicate's null exception.
        if(read<uint64_t>(row+0x10)!=user)continue;
        const auto id=read<addr_t>(row+0x18);
        if(!sameId(id,key,length))continue;
        if(matches.last<0)matches.first=int32_t(i);
        matches.last=int32_t(i);
    }
    setBounds(destination,matches);
}

static Memory *all(State &s,addr_t pc,Memory *memory){
    const auto caller=s.gpr.x30.qword;
    const bool weaponQuery=caller==firstRow || caller==groupRows;
    const bool story=caller==scenesForQuest;
    if(!story && caller!=memoirSubstats && caller!=eventQuestSchedule && caller!=shopContents &&
       (!weaponQuery || compareOriginal))return GAME_SUB(847c006c)(s,pc,memory);
    const auto destination=s.gpr.x8.qword,closure=story?s.gpr.x22.qword:s.gpr.x19.qword;
    auto result=GAME_SUB(847c006c)(s,pc,memory);
    if(s.gpr.pc.qword!=caller || !destination || !closure)return result;
    auto view=read<Range>(destination);
    if(!view.array || !view.hasValue || !view.ascending || view.first!=0 || view.last<0)return result;
    if(caller==memoirSubstats){
        narrowMemoir(destination,view,closure);
        return result;
    }
    if(story){
        const auto quest=read<addr_t>(closure+0x10);
        if(SceneIndex::current && quest)SceneIndex::current->narrow(destination,view,read<int32_t>(quest+0x10));
        return result;
    }
    const bool first=caller==firstRow;
    const auto keyObject=caller==groupRows?read<addr_t>(closure+0x18):closure;
    if(!keyObject)return result;
    const auto key=read<int32_t>(keyObject+0x10);
    int32_t left=-1,right=-1;
    const size_t count=size_t(view.last)+1;
    if(verifyQuery && first && !sweepStarted && verifyIds.empty() && std::this_thread::get_id()==verificationThread){
        for(size_t i=0;i<count;++i){
            auto row=read<addr_t>(view.array+0x20+sizeof(addr_t)*i);
            if(row)verifyIds.push_back(read<int32_t>(row+0x18));
        }
        verifyIds.push_back(-1);
        std::sort(verifyIds.begin(),verifyIds.end());
        verifyIds.erase(std::unique(verifyIds.begin(),verifyIds.end()),verifyIds.end());
    }
    for(size_t i=0;i<count;++i){
        const auto row=read<addr_t>(view.array+0x20+sizeof(addr_t)*size_t(i));
        if(!row)return result; // Keep the original predicate's null exception.
        if(read<int32_t>(row+(first?0x18:0x10))==key){
            if(left<0)left=int32_t(i);
            right=int32_t(i);
            if(first)break;
        }
    }
    view.hasValue=left>=0;
    if(verifyQuery && weaponQuery){
        originalRows+=uint64_t(view.last)+1;
        if(view.hasValue)candidateRows+=uint64_t(right-left)+1;
    }
    setBounds(destination,{view.hasValue?left:0,right});
    return result;
}

static std::vector<int32_t> values(addr_t list){
    if(!list)return {};
    const auto array=read<addr_t>(list+0x10);
    const auto count=read<int32_t>(list+0x18);
    if(count<0 || !array || size_t(count)>read<size_t>(array+0x18))std::abort();
    auto *begin=reinterpret_cast<const int32_t *>(array+0x20);
    return {begin,begin+count};
}
static Memory *verify(State &s,addr_t pc,Memory *memory){
    State initial=s;
    compareOriginal=true;
    auto result=GAME_SUB(827bf094)(s,pc,memory);
    compareOriginal=false;
    if(s.gpr.pc.qword!=initial.gpr.x30.qword)return result;
    const bool existed=s.gpr.x0.qword!=0;
    const auto expected=values(s.gpr.x0.qword);
    originalRows=candidateRows=0;
    s=initial;
    result=GAME_SUB(827bf094)(s,pc,memory);
    const bool equal=s.gpr.pc.qword==initial.gpr.x30.qword && existed==bool(s.gpr.x0.qword) && expected==values(s.gpr.x0.qword);
    static FILE *log=std::fopen("weapon-query-check.tsv","w");
    if(log){
        std::fprintf(log,"%u\t%d\t%zu\t%d\t%llu\t%llu\n",initial.gpr.x0.dword,existed,expected.size(),equal,
            (unsigned long long)originalRows,(unsigned long long)candidateRows);
        std::fflush(log);
    }
    if(!equal)std::abort();
    if(!sweepStarted && !verifyIds.empty()){
        sweepStarted=true;
        for(auto id:verifyIds)verifyQuery(uint32_t(id));
        verifyIds.clear();
    }
    return result;
}
static void install(VerifyQuery run=nullptr){
    recomp::AddGuestDirectEntry(GAME_PC(8307e034),generateScenes);
    recomp::AddGuestDirectEntry(GAME_PC(8287f7c8),buildDeckList);
    recomp::AddGuestDirectEntry(GAME_PC(83f3ff48),compareDeckText);
    recomp::AddGuestDirectEntry(GAME_PC(847bf608),rangeItem);
    recomp::AddGuestDirectEntry(GAME_PC(847c006c),all);
    recomp::AddGuestDirectEntry(GAME_PC(843d6fa4),sortedRange<PairKey,GAME_SUB(843d6fa4)>);
    recomp::AddGuestDirectEntry(GAME_PC(843d6244),sortedRange<int32_t,GAME_SUB(843d6244)>);
    recomp::AddGuestDirectEntry(GAME_PC(827b8fd8),canLimitBreak);
    recomp::AddGuestDirectEntry(GAME_PC(827bf650),getEvolutionRows);
    recomp::AddGuestDirectEntry(GAME_PC(83493014),containsWeapon);
    recomp::AddGuestDirectEntry(GAME_PC(82a6d1dc),organizedMemoir);
    recomp::AddGuestDirectEntry(GAME_PC(82945d40),questBonuses);
    recomp::AddGuestDirectEntry(GAME_PC(829482d4),matchesBonus);
    if(run && std::getenv("REINCOMP_VERIFY_WEAPON_QUERY")){
        verifyQuery=run;
        verificationThread=std::this_thread::get_id();
        recomp::AddGuestDirectEntry(GAME_PC(827bf094),verify);
    }
}
}

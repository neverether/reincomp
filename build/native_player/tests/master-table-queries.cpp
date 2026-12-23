#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>

using addr_t = uintptr_t;
struct Memory {};
union Register { addr_t qword; int32_t dword; };
struct State { struct { Register x0, x1, x2, x3, x4, x5, x6, x8, x19, x22, x30, pc; } gpr; };
static bool poll;
extern "C" uint32_t __bunker_guest_poll_requested() { return poll; }
static uint8_t __remill_read_memory_8(Memory *, addr_t) { return 1; }
namespace recomp {
using Entry = Memory *(*)(State &, addr_t, Memory *);
static Entry getAll, generate, range, byId;
static void WriteGuestMemory(addr_t dest, const void *source, size_t size) {
    std::memcpy(reinterpret_cast<void *>(dest),source,size);
}
static void AddGuestDirectEntry(addr_t address, Entry entry) {
    if (address == 0x843d6fa4) range = entry;
    if (address == 0x843d6244) byId = entry;
    if (address == 0x847c006c) getAll = entry;
    if (address == 0x8307e034) generate = entry;
}
}
#include "../master-table-queries.h"

using namespace master_table_queries;
static Range original;
extern "C" Memory *sub_847c006c(State &state, addr_t, Memory *memory) {
    std::memcpy(reinterpret_cast<void *>(state.gpr.x8.qword), &original, sizeof(original));
    state.gpr.pc = state.gpr.x30;
    return memory;
}
extern "C" Memory *sub_827bf094(State &, addr_t, Memory *memory) { return memory; }
static std::function<void()> inventory;
extern "C" Memory *sub_827b8fd8(State &, addr_t, Memory *memory) { inventory(); return memory; }
extern "C" Memory *sub_827bf650(State &s, addr_t pc, Memory *memory) {
    return sub_847c006c(s,pc,memory);
}
static unsigned fallbacks;
extern "C" Memory *sub_83493014(State &, addr_t, Memory *memory) { ++fallbacks; return memory; }
extern "C" Memory *sub_843d6fa4(State &, addr_t, Memory *memory) { ++fallbacks; return memory; }
extern "C" Memory *sub_843d6244(State &, addr_t, Memory *memory) { ++fallbacks; return memory; }
extern "C" Memory *sub_82a6d1dc(State &, addr_t, Memory *memory) { ++fallbacks; return memory; }
extern "C" Memory *sub_847bf608(State &, addr_t, Memory *memory) { ++fallbacks; return memory; }
static std::function<void()> decks;
extern "C" Memory *sub_8287f7c8(State &,addr_t,Memory *memory){ decks();return memory; }
static unsigned comparisons;
extern "C" Memory *sub_83f3ff48(State &s,addr_t,Memory *memory){
    ++comparisons;
    s.gpr.x0.qword=UINT32_MAX;
    s.gpr.pc.qword=s.gpr.x30.qword;
    return memory;
}
static std::function<void()> buildBonuses;
extern "C" Memory *sub_82945d40(State &, addr_t, Memory *memory) {
    buildBonuses();
    return memory;
}
static unsigned bonusChecks;
static bool bonusAllowed, bonusException;
extern "C" Memory *sub_829482d4(State &s, addr_t, Memory *memory) {
    ++bonusChecks;
    s.gpr.x0.qword=bonusAllowed;
    s.gpr.pc.qword=bonusException?0:s.gpr.x30.qword;
    return memory;
}
static std::function<void()> buildHierarchy;
extern "C" Memory *sub_8307e034(State &, addr_t, Memory *memory) {
    buildHierarchy();
    return memory;
}

int main() {
    install();
    assert(recomp::getAll);
    struct BonusRow { int32_t pad[7],kind,id; } bonus{{},2,7};
    auto checkBonus=[&](addr_t closure,bool cached,bool expected){
        State s{};
        s.gpr.x0.qword=closure;
        s.gpr.x1.qword=addr_t(&bonus);
        s.gpr.x30.qword=0x7000;
        const auto before=bonusChecks;
        matchesBonus(s,0x829482d4,nullptr);
        assert(bonusChecks==before+!cached && s.gpr.x0.qword==expected);
        assert(s.gpr.pc.qword==(bonusException?0:0x7000));
    };
    buildBonuses=[&]{
        checkBonus(1,false,false);
        bonusAllowed=true;
        checkBonus(1,true,false);
        checkBonus(2,false,true);
        { QuestBonus other; checkBonus(1,false,true); }
        poll=true;
        checkBonus(1,false,true);
        poll=false;
        checkBonus(1,true,false);
        bonus.kind=3;
        checkBonus(1,false,true);
        checkBonus(1,true,true);
        bonus.id=8;
        bonusException=true;
        checkBonus(1,false,true);
        bonusException=false;
        checkBonus(1,false,true);
    };
    State questState{};
    questBonuses(questState,0x82945d40,nullptr);
    assert(!QuestBonus::current);
    checkBonus(1,false,true);
    struct Row { addr_t header[2]; int32_t quest; };
    struct Array { addr_t header[3], length; Row *items[4]; };
    Row a{{}, 7}, b{{}, 9}, c{{}, 7}, d{{}, 11};
    Array table{{}, 4, {&a, &b, &c, &d}};
    original = {reinterpret_cast<addr_t>(&table), 0, 3, 1, 1};
    auto query = [&](int32_t id, addr_t caller = eventQuestSchedule) {
        Row predicate{{}, id};
        Range result{};
        State state{};
        state.gpr.x8.qword = reinterpret_cast<addr_t>(&result);
        state.gpr.x19.qword = reinterpret_cast<addr_t>(&predicate);
        state.gpr.x30.qword = caller;
        recomp::getAll(state, 0x847c006c, nullptr);
        assert(state.gpr.pc.qword == caller && result.array == original.array);
        return result;
    };

    // The original Where retains both schedules even when another ID lies between them.
    auto duplicate = query(7);
    assert(duplicate.hasValue && duplicate.first == 0 && duplicate.last == 2);
    assert(query(7, shopContents).last == 2 && query(9, shopContents).first == 1);
    assert(!query(12, shopContents).hasValue);
    auto last = query(11);
    assert(last.hasValue && last.first == 3 && last.last == 3);
    assert(!query(13).hasValue);
    assert(query(7, 0x1234).last == 3);
    table.items[2] = nullptr;
    assert(query(11).first == 0 && query(11).last == 3);
    assert(query(11, shopContents).first == 0 && query(11, shopContents).last == 3);

    struct PairRow { addr_t header[2]; PairKey key; };
    PairRow rows[] = {{{},{-1,2}}, {{},{1,-1}}, {{},{1,0}}, {{},{1,0}}, {{},{1,3}}, {{},{2,1}}};
    struct PairArray { addr_t header[3], length; PairRow *items[6]; };
    PairArray pairs{{},6,{rows,rows+1,rows+2,rows+3,rows+4,rows+5}};
    uint8_t klass[0x130]{};
    klass[0x12e] = 1;
    addr_t method[4]{0,0,0,addr_t(klass)};
    Range subset{addr_t(&pairs),1,4,1,1};
    auto selectRow=[&](int i, int expected){
        State s{};
        s.gpr.x0.qword=addr_t(&subset);
        s.gpr.x1.dword=i;
        s.gpr.x2.qword=addr_t(method);
        s.gpr.x30.qword=1234;
        const auto before=fallbacks;
        rangeItem(s,0x847bf608,nullptr);
        assert(fallbacks==before+(expected<0));
        if(expected>=0)assert(s.gpr.pc.qword==1234 && s.gpr.x0.qword==addr_t(rows+expected));
    };
    selectRow(0,1);
    selectRow(3,4);
    subset.ascending=0;
    selectRow(0,4);
    selectRow(3,1);
    selectRow(-1,-1);
    selectRow(4,-1);
    subset.last=6;
    selectRow(0,-1);
    subset.last=4;
    klass[0x12e]=0;
    selectRow(0,-1);
    klass[0x12e]=1;
    poll=true;
    selectRow(0,-1);
    poll=false;
    subset.hasValue=0;
    selectRow(0,-1);
    assert(recomp::range);
    auto between = [&](addr_t caller, PairKey low, PairKey high, int first, int last, bool asc=true) {
        Range result{};
        State s{};
        s.gpr.x0.qword = addr_t(&pairs);
        s.gpr.x1.qword = s.gpr.x2.qword = 1;
        std::memcpy(&s.gpr.x3.qword,&low,8);
        std::memcpy(&s.gpr.x4.qword,&high,8);
        s.gpr.x5.qword = asc;
        s.gpr.x6.qword = addr_t(method);
        s.gpr.x8.qword = addr_t(&result);
        s.gpr.x30.qword = caller;
        const auto before = fallbacks;
        recomp::range(s,0x843d6fa4,nullptr);
        assert(fallbacks == before + (first<0));
        if (first<0) return;
        assert(s.gpr.pc.qword==caller && result.array==addr_t(&pairs));
        assert(result.ascending==asc && result.hasValue && result.first==first && result.last==last);
    };
    between(abilityBehaviour,{1,0},{1,0},2,3);
    between(powerReference,{1,-1},{1,2},1,3,false);
    between(shopCell,{-1,2},{2,1},0,5);
    between(shopGroup,{1,-1},{1,3},1,4);
    assert(recomp::byId);
    for (auto caller : {abilityLevel,powerParameter,weaponEvolution,stainedGlass}) {
        Range result{};
        State s{};
        s.gpr.x0.qword=addr_t(&pairs);
        s.gpr.x1.qword=s.gpr.x2.qword=1;
        s.gpr.x3.dword=1;
        s.gpr.x4.qword=addr_t(method);
        s.gpr.x8.qword=addr_t(&result);
        s.gpr.x30.qword=caller;
        recomp::byId(s,0x843d6244,nullptr);
        assert(result.first==1 && result.last==4 && result.ascending && result.hasValue);
        const auto before=fallbacks;
        s.gpr.x3.dword=8;
        recomp::byId(s,0x843d6244,nullptr);
        assert(fallbacks==before+1);
    }
    between(shopCell,{1,2},{1,2},-1,-1);
    between(shopCell,{2,1},{1,0},-1,-1);
    between(0x1234,{1,0},{1,0},-1,-1);
    poll=true;
    between(powerReference,{1,0},{1,0},-1,-1);
    poll=false;
    klass[0x12e]=0;
    between(abilityBehaviour,{1,0},{1,0},-1,-1);
    klass[0x12e]=1;
    pairs.items[3]=nullptr;
    between(abilityBehaviour,{1,0},{1,0},-1,-1);

    struct Weapon { addr_t header[2]; int32_t group, step, id; };
    Weapon w1{{},1,0,7}, w2{{},1,1,9}, w3{{},2,0,11};
    struct Weapons { addr_t header[3], length; Weapon *items[3]; };
    Weapons weapons{{},3,{&w1,&w2,&w3}};
    original={addr_t(&weapons),0,1,1,1};
    auto member = [&](int32_t id, int expected, addr_t caller=evolutionCheck) {
        State s{};
        s.gpr.x0.qword=123;
        s.gpr.x1.dword=id;
        s.gpr.x30.qword=caller;
        const auto before=fallbacks;
        containsWeapon(s,0x83493014,nullptr);
        assert(fallbacks==before+(expected<0));
        if(expected>=0)assert(s.gpr.x0.qword==unsigned(expected) && s.gpr.pc.qword==caller);
    };
    State check{};
    inventory=[&]{
        Range result{};
        check.gpr.x8.qword=addr_t(&result);
        check.gpr.x30.qword=evolutionRows;
        member(7,-1);
        getEvolutionRows(check,0x827bf650,nullptr);
        member(7,1);
        member(9,1);
        member(11,0);
        member(9,-1,0x1000);
        { EvolutionGroup nested; member(7,-1); }
        member(7,1);
        weapons.items[1]=nullptr;
        getEvolutionRows(check,0x827bf650,nullptr);
        member(7,-1);
    };
    canLimitBreak(check,0x827b8fd8,nullptr);
    assert(!EvolutionGroup::current);
    member(7,-1);

    struct String { addr_t header[2]; int32_t length; char16_t chars[3]; };
    String key{{},3,{u'a',0,u'b'}}, same=key, different{{},3,{u'a',0,u'B'}};
    auto compare=[&](String &lhs,String &rhs,bool cached,int culture=1,int flags=0){
        State s{};
        s.gpr.x0.qword=culture;
        s.gpr.x1.qword=addr_t(&lhs);
        s.gpr.x2.qword=addr_t(&rhs);
        s.gpr.x3.dword=flags;
        s.gpr.x30.qword=456;
        const auto before=comparisons;
        compareDeckText(s,0x83f3ff48,nullptr);
        assert(comparisons==before+!cached);
        assert(s.gpr.pc.qword==456 && s.gpr.x0.qword==UINT32_MAX);
    };
    decks=[&]{
        compare(key,different,false);
        compare(same,different,true);
        compare(different,key,false);
        compare(key,different,false,2);
        compare(key,different,false,1,1);
        { DeckSort nested; compare(key,different,false); }
        poll=true;
        compare(key,different,false);
        poll=false;
        compare(key,different,true);
        String a{{},1,{u'a'}},bc{{},2,{u'b',u'c'}},ab{{},2,{u'a',u'b'}},c{{},1,{u'c'}};
        compare(a,bc,false);
        compare(ab,c,false);
    };
    buildDeckList(questState,0x8287f7c8,nullptr);
    compare(key,different,false);
    assert(!DeckSort::current);
    addr_t listClass[]{0,0,addr_t("List`1")};
    struct ObjectArray { addr_t header[3], length, elements[3]; };
    struct ObjectList { addr_t *klass; addr_t sync; ObjectArray *items; int32_t size; };
    struct Item { addr_t pad[12]; String *id; } item{{},&same};
    ObjectArray items{{},3,{0,addr_t(&item),0}};
    ObjectList slots{listClass,0,&items,2};
    struct Actor { addr_t pad[9]; void *slots; } actor{{},&slots};
    ObjectArray actors{{},3,{0,addr_t(&actor),0}};
    ObjectList party{listClass,0,&actors,2};
    struct Deck { addr_t pad[5]; void *party; } deck{{},&party};
    auto inDeck=[&](int expected){
        State s{};
        s.gpr.x0.qword=addr_t(&deck);
        s.gpr.x1.qword=addr_t(&key);
        s.gpr.x30.qword=verifyMemoir;
        const auto before=fallbacks;
        organizedMemoir(s,0x82a6d1dc,nullptr);
        assert(fallbacks==before+(expected<0));
        if(expected>=0)assert(s.gpr.pc.qword==verifyMemoir && s.gpr.x0.qword==unsigned(expected));
    };
    inDeck(1);
    item.id=&different;
    inDeck(0);
    slots.size=4;
    inDeck(-1);
    actor.slots=nullptr;
    inDeck(0);
    listClass[2]=addr_t("Other");
    inDeck(-1);
    addr_t actorArray[]{0,0,addr_t("DataDeckActor[]")};
    addr_t itemArray[]{0,0,addr_t("DataOutgameMemory[]")};
    actors.header[0]=addr_t(actorArray);
    items.header[0]=addr_t(itemArray);
    deck.party=&actors;
    actor.slots=&items;
    inDeck(0);
    item.id=&same;
    inDeck(1);
    items.length=UINT64_MAX;
    inDeck(-1);
    actor.slots=&actors;
    inDeck(-1);
    struct Memoir { addr_t header[2]; uint64_t user; String *uuid; };
    Memoir filter{{},7,&key}, r1{{},(1ull<<32)+7,&key}, r2{{},7,&same},
           r3{{},7,&different}, r4{{},7,&key}, r5{{},7,nullptr};
    struct MemoirArray { addr_t header[3], length; Memoir *items[5]; };
    MemoirArray substats{{},5,{&r1,&r2,&r3,&r4,&r5}};
    original={reinterpret_cast<addr_t>(&substats),0,4,1,1};
    auto memoirRange = [&] {
        Range result{};
        State state{};
        state.gpr.x8.qword = reinterpret_cast<addr_t>(&result);
        state.gpr.x19.qword = reinterpret_cast<addr_t>(&filter);
        state.gpr.x30.qword = memoirSubstats;
        recomp::getAll(state, 0x847c006c, nullptr);
        return result;
    };
    assert(memoirRange().first == 1 && memoirRange().last == 3);
    r4.uuid = &different;
    assert(memoirRange().first == 1 && memoirRange().last == 1);
    same.length = 2;
    assert(!memoirRange().hasValue);
    original.first = 1;
    assert(memoirRange().hasValue && memoirRange().first == 1);
    original.first = 0;
    original.ascending = 0;
    assert(memoirRange().hasValue && !memoirRange().ascending);
    original.ascending = 1;
    filter.uuid = nullptr;
    assert(memoirRange().hasValue && memoirRange().last == 4);
    filter.uuid = &key;
    substats.items[3] = nullptr;
    assert(memoirRange().hasValue && memoirRange().last == 4);

    struct Scene { addr_t header[2]; int32_t sceneId, questId; };
    Scene firstScene{{}, 11, 100}, otherScene{{}, 12, 11}, lastScene{{}, 13, 100};
    struct SceneArray { addr_t header[3], length; Scene *items[3]; };
    SceneArray scenes{{}, 3, {&firstScene, &otherScene, &lastScene}};
    original = {reinterpret_cast<addr_t>(&scenes), 0, 2, 1, 1};
    Row quest{{}, 100};
    struct Closure { addr_t header[2]; Row *quest; } captured{{}, &quest};
    auto storyRange = [&]() {
        Range result{};
        State state{};
        state.gpr.x8.qword = reinterpret_cast<addr_t>(&result);
        state.gpr.x22.qword = reinterpret_cast<addr_t>(&captured);
        state.gpr.x30.qword = scenesForQuest;
        recomp::getAll(state, 0x847c006c, nullptr);
        assert(state.gpr.pc.qword == scenesForQuest && result.array == original.array);
        return result;
    };
    State state{};
    buildHierarchy = [&] {
        assert(storyRange().first == 0 && storyRange().last == 2);
        quest.quest = 11;
        assert(storyRange().first == 1 && storyRange().last == 1);
        quest.quest = 13;
        assert(!storyRange().hasValue);
        captured.quest = nullptr;
        assert(storyRange().hasValue && storyRange().last == 2);
        captured.quest = &quest;
    };
    assert(recomp::generate);
    recomp::generate(state, 0x8307e034, nullptr);
    assert(storyRange().hasValue && storyRange().last == 2); // Outside the build.
    otherScene.questId = 13;
    buildHierarchy = [&] { assert(storyRange().first == 1 && storyRange().last == 1); };
    recomp::generate(state, 0x8307e034, nullptr);
    scenes.items[1] = nullptr;
    buildHierarchy = [&] { assert(storyRange().hasValue && storyRange().last == 2); };
    recomp::generate(state, 0x8307e034, nullptr);
}

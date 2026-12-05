// Component.GetComponents(Type, List<T>) on the Linux player, without the game:
// the rules (component_list.h) against stand-ins for Unity's calls and a pooled
// List<T> whose backing array once held many components.
//   tests/run.sh BUNKER    (Linux)
#include "../component_list.h"
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
using component_list::Array;
using component_list::List;
using component_list::P;
int failures=0;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); ++failures; } } while (0)

// A managed reference array: the IL2CPP header, then its slots.
struct ManagedArray {
    std::vector<P> memory;
    explicit ManagedArray(size_t length) : memory(sizeof(Array)/sizeof(P)+length) {
        header()->length=length;
    }
    Array *header() { return reinterpret_cast<Array *>(memory.data()); }
    P *slots() { return reinterpret_cast<P *>(header()+1); }
};
// A managed UnityEngine.Component: the object header, then its native pointer.
struct ManagedComponent { P klass=nullptr, monitor=nullptr, native=nullptr; };

int stores=0, searches=0, firsts=0;
char gameObject, type, componentA, componentB, nativeComponent;
ManagedArray *found=nullptr;
bool hasFirst=true;
P getGameObject(P) { return &gameObject; }
Array *getComponents(P object, P searched, uint8_t asReturnType, uint8_t recursive, uint8_t inactive, uint8_t reverse, P out) {
    ++searches;
    CHECK(object==&gameObject && searched==&type);
    // The engine's own single-object search, as Component.GetComponents asks for it.
    CHECK(asReturnType && !recursive && inactive && !reverse && !out);
    return found ? found->header() : nullptr;
}
P tryFirst(P, P) { ++firsts; return hasFirst ? &componentA : nullptr; }
void store(Array *, P *slot, P value) { ++stores; *slot=value; }
const component_list::Engine engine{getGameObject,getComponents,tryFirst,store};

struct Pooled {
    ManagedArray items;
    List list{};
    Pooled(size_t capacity, int count) : items(capacity) {
        list.items=items.header();
        list.size=count;
        list.version=7;
        for (int i=0;i<count;++i) items.slots()[i]=&componentB;
    }
};
void reset() { stores=searches=firsts=0; found=nullptr; hasFirst=true; }
}

int main() {
    ManagedComponent owner;
    owner.native=&nativeComponent;

    // A pooled list that once held 4096 components, now with 3 from the last
    // query: two matches are written, one stale slot is cleared, and the other
    // 4093 slots (already empty) are left alone. Unity clears all of them.
    reset();
    {
        Pooled pooled(4096,3);
        ManagedArray result(2);
        result.slots()[0]=&componentA;
        result.slots()[1]=&componentB;
        found=&result;
        CHECK(component_list::fill(engine,&owner,&type,&pooled.list,false));
        CHECK(stores==3);
        CHECK(searches==1 && firsts==0);
        CHECK(pooled.list.size==2 && pooled.list.version==8);
        CHECK(pooled.items.slots()[0]==&componentA && pooled.items.slots()[1]==&componentB);
        CHECK(pooled.items.slots()[2]==nullptr);
        CHECK(pooled.list.items==pooled.items.header()); // the backing array is kept
    }

    // A UI interface query that finds nothing: no array, only the old entries cleared.
    reset();
    {
        Pooled pooled(1024,1);
        hasFirst=false;
        CHECK(component_list::fill(engine,&owner,&type,&pooled.list,true));
        CHECK(firsts==1 && searches==0 && stores==1);
        CHECK(pooled.list.size==0 && pooled.items.slots()[0]==nullptr);
    }
    // ... and one that finds a match uses the full search.
    reset();
    {
        Pooled pooled(1024,0);
        ManagedArray result(1);
        result.slots()[0]=&componentA;
        found=&result;
        CHECK(component_list::fill(engine,&owner,&type,&pooled.list,true));
        CHECK(firsts==1 && searches==1 && stores==1 && pooled.list.size==1);
    }

    // Unity keeps the cases it handles cheaply or that need a larger array.
    reset();
    {
        Pooled small(64,2);
        CHECK(!component_list::fill(engine,&owner,&type,&small.list,false));
        Pooled large(100,2);
        ManagedComponent destroyed;
        CHECK(!component_list::fill(engine,&destroyed,&type,&large.list,false));
        CHECK(!component_list::fill(engine,&owner,nullptr,&large.list,false));
        ManagedArray result(101);
        found=&result;
        CHECK(!component_list::fill(engine,&owner,&type,&large.list,false));
        CHECK(stores==0 && large.list.size==2 && large.list.version==7);
    }

    // Only Unity UI's interface queries take the single-component shortcut.
    CHECK(component_list::interfaceQuery(0x844f4e38) && component_list::interfaceQuery(0x844f5c04));
    CHECK(component_list::interfaceQuery(0x83d33400) && component_list::interfaceQuery(0x83d32670));
    CHECK(!component_list::interfaceQuery(0x83d33bc8)); // any other caller, such as Graphic.Raycast

    if (failures) { std::fprintf(stderr,"%d failure(s)\n",failures); return 1; }
    std::puts("PASS component lists: a pooled List<T> is filled without clearing its unused capacity");
    return 0;
}

// The native controller's game side (pad-native-game.h) on a player whose resolver finds the game's classes
// but has no il2cpp_resolve_icall, as the Linux player's had in 1.3.0 and 1.4.0: with a controller connected
// the focus and the movement then looked their objects up through a null FindObjectsOfType and the player
// died at address 0 on its first frames. Every entry must answer "nothing here" instead.
// g++ -std=c++17 pad-native-icall.cpp && ./a.out   (Linux or another POSIX system)
#include "../pad-native-game.h"
#include <cassert>
#include <cstdio>
#include <cstring>
static int something;
static void *thing=&something;
static uintptr_t one(){ return uintptr_t(thing); }
static uintptr_t assemblies(void *,size_t *count){ *count=1; return uintptr_t(&thing); }
static bool askedForInternalCalls=false;
// Classes, their types and type objects resolve; no method, field or internal call does.
static void *classesOnly(const char *name){
    if(!std::strcmp(name,"il2cpp_resolve_icall")){ askedForInternalCalls=true; return nullptr; }
    if(!std::strcmp(name,"il2cpp_domain_get_assemblies"))return reinterpret_cast<void *>(assemblies);
    for(const char *known:{"il2cpp_domain_get","il2cpp_assembly_get_image","il2cpp_class_from_name",
                           "il2cpp_class_get_type","il2cpp_type_get_object"})
        if(!std::strcmp(name,known))return reinterpret_cast<void *>(one);
    return nullptr;
}
int main(){
    pad_native_game::start(classesOnly);
    const auto &game=pad_native_game::game();
    const float from[2]={.5f,.5f};
    float at[2]{};
    // The field (the title and loading scenes count as it), the menus and a battle, with the D-pad and A.
    for(int field=0;field<3;++field)
        for(int direction=0;direction<=4;++direction)
            for(int confirm=0;confirm<4;++confirm)game.focus(direction,confirm,field,from,at);
    pad_native_game::configure("native_movement=on\n");
    assert(game.moving());
    assert(!game.move(1,0,0));  // the field's movement controller
    assert(!game.move(1,0,2));  // the real-time battle's pan listener
    pad_native_game::runInBackground(true);
    assert(askedForInternalCalls);
    std::puts("Native pad game side passed: classes without internal calls.");
}

// Issue 22: the Linux player sends the game back to its title screen when Pod
// Programs changes something (a new language). title_frame.h with Bunker's own
// title_now.c, against a stand-in IL2CPP API: the file Lunar Tear writes is
// $REINCOMP_PLAYER_DATA/save/title.now; one left from before the game is
// removed, nothing is shown before the sign-in or during a battle, and then
// the game's MoveTitleError handler is called once and the file is gone.
#include "../title_frame.h"
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace {
struct Method { void *pointer; };
// What the stand-in game holds.
void *user=nullptr;                    // DatabaseDefine.User
uint8_t battleGame[8];
struct { uint8_t pad[16]; void *game; } context{};
struct { uint8_t pad[24]; void *context; } counter{};
int handler,invoked;
std::string shown;
Method invoke{};
int fields[3];                         // MoveTitleError, _instance, User
int offsets[2];                        // _battleContext, _game
int classes[5];
int assembly,image,domain;
void *assemblies[]={&assembly};

void *domain_get() { return &domain; }
void **domain_get_assemblies(void *,size_t *count) { *count=1; return assemblies; }
void *assembly_get_image(void *) { return &image; }
void *class_from_name(void *,const char *,const char *name) {
    const char *names[]={"ErrorHandlingInterceptor","TurnbaseFrameCounterController","BattleComponent","BattleContext","DatabaseDefine"};
    for (int i=0;i<5;i++) if (!std::strcmp(name,names[i])) return &classes[i];
    return nullptr;
}
Method *class_get_method_from_name(void *klass,const char *name,int args) {
    return klass==&handler && !std::strcmp(name,"Invoke") && args==5 ? &invoke : nullptr;
}
void *class_get_field_from_name(void *,const char *name) {
    if (!std::strcmp(name,"MoveTitleError")) return &fields[0];
    if (!std::strcmp(name,"_instance")) return &fields[1];
    if (!std::strcmp(name,"<User>k__BackingField")) return &fields[2];
    if (!std::strcmp(name,"_battleContext")) return &offsets[0];
    if (!std::strcmp(name,"_game")) return &offsets[1];
    return nullptr;
}
size_t field_get_offset(void *field) { return field==&offsets[0] ? offsetof(decltype(counter),context) : offsetof(decltype(context),game); }
void field_static_get_value(void *field,void *value) {
    void *v=field==&fields[0] ? static_cast<void *>(&handler) : field==&fields[1] ? static_cast<void *>(&counter) : user;
    std::memcpy(value,&v,sizeof v);
}
void runtime_class_init(void *) {}
void *object_get_class(void *object) { return object; }
void *string_new(const char *text) { return const_cast<char *>(text); }
void *runtime_invoke(Method *,void *object,void **args,void **exception) {
    if (object==&handler) { invoked++; shown=std::string(static_cast<char *>(args[0]))+"/"+static_cast<char *>(args[1]); }
    *exception=nullptr;
    return nullptr;
}
void *resolve(const char *name) {
#define API(n) if (!std::strcmp(name,"il2cpp_" #n)) return reinterpret_cast<void *>(n);
    API(domain_get) API(domain_get_assemblies) API(assembly_get_image) API(class_from_name) API(class_get_method_from_name)
    API(class_get_field_from_name) API(field_get_offset) API(field_static_get_value) API(runtime_class_init)
    API(object_get_class) API(string_new) API(runtime_invoke)
#undef API
    return nullptr;
}
std::string said;
void say(const char *line) { said=line; }
int failures;
void check(bool ok,const char *what) {
    std::printf("%s %s\n",ok ? "PASS" : "FAIL",what);
    failures+=!ok;
}
}

int main() {
    char folder[]="/tmp/title-now-XXXXXX";
    if (!mkdtemp(folder)) return 2;
    const std::string save=std::string(folder)+"/save",marker=save+"/title.now";
    mkdir(save.c_str(),0700);
    setenv("REINCOMP_PLAYER_DATA",folder,1);
    const auto write=[&]{ std::ofstream(marker) << "1"; };
    const auto there=[&]{ return access(marker.c_str(),F_OK)==0; };
    const auto frames=[&]{ for (int i=0;i<12;i++) { linuxTitleFrame(resolve,say); usleep(100000); } };

    write();
    linuxTitleFrame(resolve,say);
    check(!there(),"a title.now from before the game is removed at the first frame");
    write();
    frames();
    check(there() && !invoked,"before the sign-in nothing is shown and the file stays for Lunar Tear");
    user=&user;
    context.game=battleGame; counter.context=&context;
    frames();
    check(there() && !invoked,"during a battle nothing is shown");
    context.game=nullptr;
    frames();
    check(invoked==1 && shown=="900000/104000","the game's MoveTitleError handler shows Returning to title screen once");
    check(!there(),"the file is removed, so Lunar Tear does not fail the next call too");
    check(said=="Title now: back to the title screen","the player's log says so");
    unlink(marker.c_str()); rmdir(save.c_str()); rmdir(folder);
    return failures ? 1 : 0;
}

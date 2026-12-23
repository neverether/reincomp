// Compiles the native controller's game side as the Linux player and the phones do (pad-native-game.h),
// with a resolver that finds no game: every entry must answer "nothing here" without touching memory.
// g++ -std=c++17 pad-native-game.cpp && ./a.out   (Linux or another POSIX system)
#define REINCOMP_PAD_AUTOMATION
#include "../pad-native-game.h"
#include "../../linux_player/automation_pointer.h"
#include <cassert>
#include <cstdio>
#include <cstring>
static int lookups=0;
static void *nothing(const char *){ ++lookups; return nullptr; }
// The automation hook (desktop-automation.h) as the Linux player runs it, with no game: every command
// answers ok or fail without touching memory, the command file is answered beside it, and its touches
// reach the input as one mouse step a frame (automation_pointer.h).
static std::string answerOf(const std::string &out){
    std::string text;
    if(FILE *f=std::fopen(out.c_str(),"rb")){
        char buffer[512];
        for(size_t got;(got=std::fread(buffer,1,sizeof buffer,f))>0;)text.append(buffer,got);
        std::fclose(f);
    }
    return text;
}
static void automation(){
    namespace hook=pad_native_game::desktop_automation;
    for(const char *line:{"list","list words","tap text:OK","tap #3","hold name","scroll name up","back","touch .5 .5",
                          "shot a.png","open Gacha","open Nowhere","state","text","text words","where","where Screen",
                          "inspect at 10 10","inspect name","objects Dark.Foo","get Dark.Foo#0/_a/get_B()/2","get #0",
                          "fields static:Dark.Foo","methods Dark.Foo","call Dark.Foo Method 1 \"two words\"",
                          "set Dark.Foo/_a 1","tapat 10 10","drag 0 0 1 1 100","wheel .5 .5 1","key enter","type #1 hello",
                          "slider name .5","scrollto name top","speed 2","nonsense"}){
        std::istringstream rest(line);
        std::string verb;
        rest>>verb;
        const std::string answer=hook::run(verb,rest);
        if(answer.rfind("ok",0) && answer.rfind("fail",0)){std::printf("%s -> %s\n",line,answer.c_str());assert(false);}
    }
    std::istringstream none;
    assert(hook::run("state",none).rfind("ok screen 0x0",0)==0);

    // The file protocol: a new number runs once and is answered in "<file>.out".
    const std::string file="pad-native-game.automation",out=file+".out";
    setenv("REINCOMP_AUTOMATION",file.c_str(),1);
    auto send=[&](const char *text){ if(FILE *f=std::fopen(file.c_str(),"wb")){std::fputs(text,f);std::fclose(f);} };
    auto frame=[]{ timespec nap{0,60*1000*1000}; nanosleep(&nap,nullptr); hook::tick(); };
    send("7 state\n");
    frame();
    assert(answerOf(out)=="7 ok screen 0x0 dialogs 0 timeScale 1.00\n");
    std::remove(out.c_str());
    frame();
    assert(answerOf(out).empty());       // the same number is not run again
    send("8 touch .25 .75\n");
    frame();
    assert(answerOf(out)=="8 fail this player has no touch entry\n");

    // With the Linux player's mouse steps: a touch is a press on one frame and a release on the next.
    auto &touches=hook::touches();
    touches.edge=automation_pointer::edge; touches.drag=automation_pointer::drag; touches.wheel=automation_pointer::wheel;
    automation_pointer::Pointer mouse;
    assert(!automation_pointer::take(mouse));
    send("9 touch .25 .75\n");
    frame();
    assert(answerOf(out)=="9 ok touched\n");
    assert(automation_pointer::take(mouse) && mouse.down && mouse.held && !mouse.up && mouse.x==.25f && mouse.y==.75f);
    assert(automation_pointer::take(mouse) && !mouse.down && !mouse.held && mouse.up);
    assert(!automation_pointer::take(mouse));
    // A drag holds the mouse until its time is up, then answers.
    send("10 drag 0 0 1 .5 150\n");
    frame();
    assert(answerOf(out)=="9 ok touched\n");
    assert(automation_pointer::take(mouse) && mouse.down && mouse.x==0);
    bool moved=false;
    for(int i=0;i<10 && mouse.held;++i){
        frame();
        if(automation_pointer::take(mouse) && mouse.held)moved|=mouse.x>0 && mouse.x<=1;
    }
    assert(answerOf(out)=="10 ok dragged\n" && moved && !mouse.held && mouse.up && mouse.x==1 && mouse.y==.5f);
    assert(!automation_pointer::take(mouse));
    send("11 wheel .5 .5 -2\n");
    frame();
    assert(automation_pointer::take(mouse) && mouse.wheel==-2 && !mouse.held);
    assert(!automation_pointer::take(mouse));
    // A key is down on one frame, held on the next and up on the third, in Unity's key codes.
    send("12 key enter\n");
    frame();
    assert(answerOf(out)=="12 fail this player has no key entry\n");
    touches.key=automation_pointer::key;
    send("13 key escape\n");
    frame();
    assert(answerOf(out).rfind("13 ok key 27",0)==0);
    namespace mouse_keys=automation_pointer;
    assert(!mouse_keys::keyRead(27,0));
    mouse_keys::keyFrame();
    assert(mouse_keys::keyRead(27,0) && mouse_keys::keyRead(27,1) && !mouse_keys::keyRead(27,2) && !mouse_keys::keyRead(13,0));
    mouse_keys::keyFrame();
    assert(mouse_keys::keyRead(27,0) && !mouse_keys::keyRead(27,1) && !mouse_keys::keyRead(27,2));
    mouse_keys::keyFrame();
    assert(!mouse_keys::keyRead(27,0) && !mouse_keys::keyRead(27,1) && mouse_keys::keyRead(27,2));
    mouse_keys::keyFrame();
    assert(!mouse_keys::keyRead(27,0) && !mouse_keys::keyRead(27,2));
    assert(mouse_keys::unityKey('W')=='w' && mouse_keys::unityKey(38)==273 && mouse_keys::unityKey(112)==282 &&
           mouse_keys::unityKey(200)<0);
    std::remove(file.c_str());
    std::remove(out.c_str());
}
int main(){
    pad_native_game::start(nothing);
    const auto &game=pad_native_game::game();
    float from[2]={.5f,.5f},out[2]{};
    assert(game.focus(2,1,0,from,out)==0 && lookups>0);
    assert(game.moving());
    const int before=lookups;
    assert(!game.move(0,0,0) && !game.move(0,0,2));
    // Simulate the field controller cached by focus. Idle movement must not resolve it.
    pad_native_game::desktop_move::controller.id=1;
    for(int i=0;i<1000;++i){
        assert(game.move(0,0,0));
        assert(!game.move(0,0,2));
    }
    pad_native_game::desktop_move::controller.id=0;
    assert(lookups==before && !pad_native_game::desktop_move::nextFind);
    pad_native_game::configure("native_movement=on\r\n native_movement = off \r\nnative_movement=bad");
    assert(!game.moving() && !game.move(1,0,0) && lookups==before);
    pad_native_game::configure("gamepad=on\n");
    assert(game.moving());
    pad_native_game::configure("gamepad=on\nnative_movement=on\n");
    assert(game.moving());
    assert(game.move(1,0,0)==0);  // no movement controller in a game that is not there
    assert(!game.move(0,0,0));  // touch keeps ownership during the lookup cooldown
    // The whole file is read: the setting after a long pointer line still counts.
    const char *path="pad-native-game.conf";
    if(FILE *f=std::fopen(path,"wb")){
        std::string line(70000,'x');
        std::fprintf(f,"pointer_image=%s\nnative_movement=off\n",line.c_str());
        std::fclose(f);
    }
    pad_native_game::configureFrom(path);
    assert(!game.moving());
    std::remove(path);
    pad_native_game::configureFrom(path);
    assert(game.moving());
    automation();
    std::puts("Native pad game side passed: compiles portably, no game, settings, automation hook.");
}

#pragma once
#include "../native_player/desktop-touch.h"
#include "bunker_view_link.h"
#include "keyboard_touch.h"
#include "runtime.h"
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <linux/joystick.h>
#include <sys/ioctl.h>

// The pad button that opens the Bunker, as Unity numbers it: Xbox View is 6.
// Sony pads report Options as 9, where an Xbox pad has its left stick click,
// so the first joystick's name decides. -1: no pad.
inline int bunkerPadButton() {
    int fd=open("/dev/input/js0",O_RDONLY|O_NONBLOCK|O_CLOEXEC);
    if (fd<0) return -1;
    char name[128]{};
    if (ioctl(fd,JSIOCGNAME(sizeof name-1),name)<0) name[0]=0;
    close(fd);
    std::string_view pad(name);
    for (auto sony:{"Sony","DualSense","DualShock","Wireless Controller"})
        if (pad.find(sony)!=pad.npos) return 9;
    return 6;
}

class LinuxDesktopInput {
    using Contact=bunker::desktop_touch::Contact;
    using Point=bunker::desktop_touch::Point;
    using Touch=bunker::desktop_touch::Touch;
    int (*frame)()=nullptr,(*count)()=nullptr,(*width)()=nullptr,(*height)()=nullptr;
    float (*delta)()=nullptr;
    void (*position)(float *)=nullptr,(*touch)(int,Touch *)=nullptr;
    uint8_t (*held)(int)=nullptr,(*down)(int)=nullptr,(*up)(int)=nullptr,(*key)(int)=nullptr,(*keyDown)(int)=nullptr;
    uint8_t (*focus)()=nullptr;
    int lastFrame=-1,physical=0,previousWidth=0,previousHeight=0;
    bool mirroredMouse=false;
    Contact pointer,movement;
    BunkerViewPort *view=nullptr;
    bool chordHeld=false,covered=false;
    int padButton=-1,padChecked=0,screenSent=0;

    // Ctrl+B, Xbox View and PlayStation Options open the Bunker over the game,
    // as on Windows. The window answers whether it now covers the game.
    void bunker(int w,int h) {
        if (!view) return;
        const bool was=covered;
        covered=view->poll();
        // The press that closed the pane from inside it is still down when the
        // game gets its keys back; it must be released before it counts again.
        if (was && !covered) chordHeld=true;
        if (--padChecked<0) { padChecked=300; padButton=padSource ? padSource() : -1; }
        // A press shorter than a frame never shows as held, so the press itself counts too.
        auto pressed=[this](int code){ return keyDown && keyDown(code); };
        const bool control=key(306) || key(305) || pressed(306) || pressed(305);
        const bool chord=(control && (key('b') || pressed('b'))) ||
                         (padButton>=0 && (key(330+padButton) || pressed(330+padButton)));
        if (chord && !chordHeld) view->send("toggle");
        if (!(was && !covered)) chordHeld=chord;
        // The window places the pane and the game's pages by Unity's size; it
        // may have started after the last change.
        if (--screenSent<0 || w!=previousWidth || h!=previousHeight) {
            screenSent=120;
            view->send("screen "+std::to_string(w)+" "+std::to_string(h));
        }
    }

    void sample() {
        if (!frame || !count || !width || !height || !delta || !position || !held || !down || !up || !key) return;
        int current=frame();
        if (current==lastFrame) return;
        lastFrame=current;
        physical=count();
        const bool pressed=down(0),button=held(0),released=up(0);
        if (physical) mirroredMouse=true;
        else if (!button && !released) mirroredMouse=false;
        float pos[3]{};
        position(pos);
        const Point at{pos[0],pos[1]};
        const float dt=delta();
        int w=width(),h=height();
        bunker(w,h);
        if (onFrame) onFrame();
        // A pane over the game takes the pointer and the keys the game would read.
        bool inactive=(focus && !focus()) || covered;
        const int mouseId=pointer.held ? pointer.touch.id : (movement.held && movement.touch.id==0 ? 1 : 0);
        pointer.sample(mouseId,pressed,button,released,inactive || mirroredMouse,at,at,dt);
        bunker::windows::keyboard_touch::Stick stick;
        stick.Set('W',key('w') || key(273)); stick.Set('S',key('s') || key(274));
        stick.Set('A',key('a') || key(276)); stick.Set('D',key('d') || key(275));
        auto target=stick.Target(w,h);
        Point origin{target.origin_x,h-target.origin_y}, to{target.x,h-target.y};
        if (movement.held && target.active) {
            auto next=bunker::windows::keyboard_touch::Step(movement.touch.position.x,movement.touch.position.y,
                                                          to.x,to.y,h*std::fmin(dt,.05f)*2.4f);
            to={next.first,next.second};
        }
        bool resized=previousWidth!=w || previousHeight!=h;
        previousWidth=w; previousHeight=h;
        const int stickId=movement.held ? movement.touch.id : (pointer.visible && pointer.touch.id==0 ? 1 : 0);
        movement.sample(stickId,false,target.active,false,inactive || physical || resized,origin,to,dt);
    }
    std::function<void(State &)> button(uint8_t (*&read)(int)) {
        return [this,&read](State &s){
            sample();
            s.gpr.x0.qword=covered ? 0 : read(static_cast<int32_t>(s.gpr.x0.dword));
        };
    }
public:
    std::function<int()> padSource=bunkerPadButton;
    std::function<void()> onFrame;  // After the window has been polled, once a frame.
    void attach(BunkerViewPort *port) { view=port; }
    bool bunkerCovers() const { return covered; }
    std::function<void(State &)> bind(std::string_view name,void *fn) {
        if (name=="UnityEngine.Time::get_frameCount") frame=reinterpret_cast<decltype(frame)>(fn);
        else if (name=="UnityEngine.Screen::get_width") width=reinterpret_cast<decltype(width)>(fn);
        else if (name=="UnityEngine.Screen::get_height") height=reinterpret_cast<decltype(height)>(fn);
        else if (name=="UnityEngine.Time::get_unscaledDeltaTime") delta=reinterpret_cast<decltype(delta)>(fn);
        else if (name=="UnityEngine.Input::get_mousePosition_Injected") position=reinterpret_cast<decltype(position)>(fn);
        // Unity's own UI reads the mouse directly; under the pane it must see no button.
        else if (name=="UnityEngine.Input::GetMouseButton") { held=reinterpret_cast<decltype(held)>(fn); return button(held); }
        else if (name=="UnityEngine.Input::GetMouseButtonDown") { down=reinterpret_cast<decltype(down)>(fn); return button(down); }
        else if (name=="UnityEngine.Input::GetMouseButtonUp") { up=reinterpret_cast<decltype(up)>(fn); return button(up); }
        else if (name=="UnityEngine.Input::GetKeyInt") key=reinterpret_cast<decltype(key)>(fn);
        else if (name=="UnityEngine.Input::GetKeyDownInt") keyDown=reinterpret_cast<decltype(keyDown)>(fn);
        else if (name=="UnityEngine.Application::get_isFocused") focus=reinterpret_cast<decltype(focus)>(fn);
        else if (name=="UnityEngine.Input::get_touchSupported") return [](State &s){s.gpr.x0.qword=1;};
        else if (name=="UnityEngine.Input::get_touchCount") {
            count=reinterpret_cast<decltype(count)>(fn);
            return [this](State &s){
                sample();
                // Only the original field gesture collector should see the stick.
                bool field=s.gpr.x30.qword==0x827da4f0;
                s.gpr.x0.qword=physical+(!physical && pointer.visible)+(field && !physical && movement.visible);
            };
        } else if (name=="UnityEngine.Input::GetTouch_Injected") {
            touch=reinterpret_cast<decltype(touch)>(fn);
            return [this](State &s){
                sample();
                int index=static_cast<int32_t>(s.gpr.x0.dword);
                auto out=reinterpret_cast<Touch *>(s.gpr.x1.qword);
                if (!physical && index>=0) {
                    for (const Contact *c:{&pointer,&movement}) {
                        if (c->visible && index--==0) { *out=c->touch; return; }
                    }
                }
                touch(static_cast<int32_t>(s.gpr.x0.dword),out);
            };
        }
        return {};
    }
};

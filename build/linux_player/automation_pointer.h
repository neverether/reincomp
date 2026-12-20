#pragma once
// Test only (REINCOMP_AUTOMATION, ../native_player/desktop-automation.h): the mouse and the keys the
// automation hook's touch, drag, wheel and key commands ask for. The hook queues steps
// (pad_native.cpp) and the input takes one each frame (desktop_input.h), so a press and its release
// in one command are still a press the game sees. Both run on Unity's main thread.
#include <deque>

namespace automation_pointer {
struct Pointer {
    bool active=false;                    // a command holds or has just moved the mouse: x, y count
    bool down=false,held=false,up=false;  // the left button's edges and state this frame
    float x=0,y=0;                        // shares of the screen from the top left
    float wheel=0;                        // notches this frame, up positive
};
struct Step { enum Kind { Down, Move, Up, Wheel } kind; float x,y,wheel; };
inline std::deque<Step> steps;
inline Pointer pointer;

inline void edge(bool down,float x,float y) { steps.push_back({down ? Step::Down : Step::Up,x,y,0}); }
inline void drag(float x,float y) {
    // A move not yet taken is replaced: the mouse goes to where the drag is now.
    if (!steps.empty() && steps.back().kind==Step::Move) steps.back()={Step::Move,x,y,0};
    else steps.push_back({Step::Move,x,y,0});
}
inline void wheel(float x,float y,int delta) { steps.push_back({Step::Wheel,x,y,float(delta)/120}); }
// This frame's mouse; false when no command has touched it.
inline bool take(Pointer &out) {
    pointer.down=pointer.up=false;
    pointer.wheel=0;
    if (!steps.empty()) {
        const Step step=steps.front();
        steps.pop_front();
        pointer.active=true;
        pointer.x=step.x; pointer.y=step.y;
        if (step.kind==Step::Down) pointer.down=pointer.held=true;
        else if (step.kind==Step::Up) { pointer.up=pointer.held; pointer.held=false; }
        else if (step.kind==Step::Wheel) pointer.wheel=step.wheel;
    } else if (!pointer.held) pointer.active=false;
    out=pointer;
    return pointer.active;
}

// A key press: down on one frame, held on the next, up on the third. Codes are Unity's KeyCode.
inline std::deque<int> keys;
inline int keyCode=-1,keyStage=0;
// Unity's KeyCode for the Windows key code the hook's key command names (desktop-automation.h), or -1.
inline int unityKey(unsigned code) {
    if (code>='A' && code<='Z') return int(code)+32;
    if ((code>='0' && code<='9') || code==8 || code==9 || code==13 || code==27 || code==32) return int(code);
    switch (code) {
        case 37: return 276;  // left
        case 38: return 273;  // up
        case 39: return 275;  // right
        case 40: return 274;  // down
    }
    if (code>=112 && code<=123) return int(code)-112+282;  // F1 to F12
    return -1;
}
inline void key(unsigned code) { if (const int unity=unityKey(code); unity>=0) keys.push_back(unity); }
// Once a frame, before the game reads its keys.
inline void keyFrame() {
    if (keyCode>=0 && ++keyStage>3) keyCode=-1;
    if (keyCode<0 && !keys.empty()) { keyCode=keys.front(); keys.pop_front(); keyStage=1; }
}
// What the game is told of a key: edge 0 is held, 1 pressed this frame, 2 let go this frame.
inline bool keyRead(int code,int edge) {
    if (code!=keyCode) return false;
    return edge==0 ? keyStage<3 : edge==1 ? keyStage==1 : keyStage==3;
}
}  // namespace automation_pointer

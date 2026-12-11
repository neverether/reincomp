// The free camera's controls on the desktop players: what the keys, the mouse and the controller ask of
// Bunker's free_cam.c each frame. The Windows player (desktop-input.h) and the Linux player
// (linux_player/desktop_input.h) read their own devices and hand the readings here, so both fly alike.
//
// F6, or both sticks pressed together, switches the camera. While it is on: W A S D move, E or Space rise,
// Q or Ctrl sink, Shift is fast, the mouse looks while its right button is held, the wheel changes the speed
// and Alt with the wheel the field of view. On a controller the left stick moves, the right stick looks, the
// triggers sink and rise and A is fast.
#pragma once
#include <algorithm>

namespace free_cam_controls {
struct Keys {
    bool toggle=false;                                   // F6
    bool left=false,right=false,up=false,down=false,forward=false,back=false;
    bool fast=false;                                     // Shift
    bool zoom=false;                                     // Alt: the wheel changes the field of view
};
// Sticks from -1 to 1 past their dead zone, up and right positive; triggers 0 to 1.
struct Pad {
    bool connected=false;
    bool sticks=false;                                   // both sticks pressed
    bool fast=false;                                     // A
    float lx=0,ly=0,rx=0,ry=0,lt=0,rt=0;
};
// Unity's mouse position (counts upward), its right button and the wheel's steps this frame.
struct Mouse { float x=0,y=0; bool look=false; float wheel=0; };

// free_cam.h's FreeCamInput in order: move x y z, look yaw pitch, speed steps, zoom, fast.
enum { MoveX, MoveY, MoveZ, Yaw, Pitch, Speed, Zoom, Fast, Values };

class Controls {
    bool keyReady=false,padReady=false,looking=false;
    float lastX=0,lastY=0;
public:
    // True on the frame the switch is pressed: each press counts once, and one held while the game gets the
    // keyboard back does not count. `game` is whether the game has the keyboard.
    bool toggled(bool game,const Keys &keys,const Pad &pad) {
        const bool pressed=game && ((keys.toggle && keyReady) || (pad.connected && pad.sticks && padReady));
        keyReady=game && !keys.toggle;
        padReady=game && pad.connected && !pad.sticks;
        return pressed;
    }
    // The camera is not flown: the next look starts from where the mouse is then.
    void rest() { looking=false; }
    // This frame's input for free_cam_input, while the camera is flown.
    void read(bool game,const Keys &keys,const Pad &pad,const Mouse &mouse,float dt,float *out) {
        std::fill(out,out+Values,0.f);
        if (game) {
            out[MoveX]=float(keys.right)-float(keys.left);
            out[MoveY]=float(keys.up)-float(keys.down);
            out[MoveZ]=float(keys.forward)-float(keys.back);
            out[Fast]=keys.fast;
            if (mouse.look && looking) {
                // A tenth of a degree for each pixel.
                out[Yaw]+=(mouse.x-lastX)*.1f;
                out[Pitch]-=(mouse.y-lastY)*.1f;
            }
            looking=mouse.look;
            lastX=mouse.x; lastY=mouse.y;
            if (keys.zoom) out[Zoom]=-mouse.wheel*2.f;
            else out[Speed]=mouse.wheel;
        } else looking=false;
        if (pad.connected) {
            const float seconds=std::clamp(dt,0.f,.05f);
            out[MoveX]+=pad.lx; out[MoveZ]+=pad.ly;
            out[MoveY]+=pad.rt-pad.lt;
            out[Yaw]+=pad.rx*120.f*seconds; out[Pitch]-=pad.ry*90.f*seconds;
            if (pad.fast) out[Fast]=1;
        }
    }
};
}

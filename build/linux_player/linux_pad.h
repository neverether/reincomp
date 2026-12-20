#pragma once
// Linux gameplay and the Bunker pane use the same validated joydev devices.
#include "bunker_window/pad_devices.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

namespace linux_pad {

enum Button { A, B, X, Y, LB, RB, Bunker, Menu, L3, R3, Count };

// Joystick numbers of the buttons, as the kernel gives them (and Unity, which
// reads the same device). Xbox pads (xpad): A 0, B 1, X 2, Y 3, LB 4, RB 5,
// View 6, Menu 7, Guide 8, L3 9, R3 10. PlayStation pads (hid-playstation,
// hid-sony): Cross 0, Circle 1, Triangle 2, Square 3, L1 4, R1 5, L2 6, R2 7,
// Create 8, Options 9, PS 10, L3 11, R3 12. Options opens the Bunker there and
// Create is the menu button, as on Windows.
struct Layout { int number[Count]; bool sony; };
inline Layout layout(const char *name) {
    if (pad_bunker_button(name)==9) return {{0,1,3,2,4,5,9,8,11,12},true};
    return {{0,1,2,3,4,5,6,7,9,10},false};
}

// What the controller holds this frame. Sticks are raw joystick values (down
// and right positive); triggers 0 at rest to 1 pressed.
struct State {
    bool connected=false;
    bool held[Count]{};
    short lx=0,ly=0,rx=0,ry=0;
    float lt=0,rt=0;
    bool up=false,down=false,left=false,right=false;
};

// Test only (REINCOMP_VIRTUAL_PAD=file), as on Windows (desktop-input.h): a controller read from a text
// file holding "lx ly buttons lt rt" (sticks -1..1, up positive; buttons the XInput mask; triggers
// 0..1). No file, or "off", is no controller. build/native_player/automate.py writes it (pad, stick).
inline bool virtualPad(const char *file,State &s) {
    s={};
    FILE *f=std::fopen(file,"r");
    if (!f) return false;
    char line[128]{};
    const bool read=std::fgets(line,sizeof line,f) && std::strncmp(line,"off",3);
    std::fclose(f);
    if (!read) return false;
    float lx=0,ly=0,lt=0,rt=0;
    unsigned buttons=0;
    std::sscanf(line,"%f %f %i %f %f",&lx,&ly,reinterpret_cast<int *>(&buttons),&lt,&rt);
    const auto axis=[](float v){ return short(std::fmax(-32767.f,std::fmin(32767.f,std::round(v*32767.f)))); };
    s.connected=true;
    s.lx=axis(lx); s.ly=axis(-ly);
    s.lt=std::fmin(1.f,std::fmax(0.f,lt)); s.rt=std::fmin(1.f,std::fmax(0.f,rt));
    s.up=buttons&0x0001; s.down=buttons&0x0002; s.left=buttons&0x0004; s.right=buttons&0x0008;
    s.held[Menu]=buttons&0x0010; s.held[Bunker]=buttons&0x0020; s.held[L3]=buttons&0x0040; s.held[R3]=buttons&0x0080;
    s.held[LB]=buttons&0x0100; s.held[RB]=buttons&0x0200;
    s.held[A]=buttons&0x1000; s.held[B]=buttons&0x2000; s.held[X]=buttons&0x4000; s.held[Y]=buttons&0x8000;
    return true;
}

class Joystick {
    PadPool pool{};
    std::string path,forcedName;
    bool playStation=false;
public:
    explicit Joystick(std::string device={},std::string name={}) : path(std::move(device)),forcedName(std::move(name)) {
        if (forcedName.empty()) if (const char *value=std::getenv("REINCOMP_PAD_NAME")) forcedName=value;
    }
    Joystick(const Joystick &)=delete;
    Joystick &operator=(const Joystick &)=delete;
    ~Joystick() { pad_pool_close(&pool); }
    bool sony() const { return playStation; }
    // Only use Unity's first-pad shortcut if the same device passed validation.
    int launcherButton() const {
        if (!pool.started || pool.active!=0) return -1;
        const auto &device=pool.devices[0];
        for (int i=0;i<32;++i) if (device.buttons[i]==6) return i;
        return -1;
    }

    State read(double now,bool enabled=true) {
        State s;
        if (!enabled) { pad_pool_close(&pool); return s; }
        static const char *file=std::getenv("REINCOMP_VIRTUAL_PAD");
        if (file && *file) { virtualPad(file,s); return s; }
        const char *dir=std::getenv("REINCOMP_PAD_DIR");
        const auto *device=pad_pool_read(&pool,now,dir && *dir ? dir : "/dev/input",
            path.empty() ? nullptr : path.c_str(),dir || !path.empty() ? forcedName.c_str() : nullptr);
        if (!device) return s;
        playStation=device->sony;
        const Pad &pad=device->state;
        s.connected=true;
        const auto map=layout("");
        for (int i=0; i<Count; ++i) s.held[i]=pad.held[map.number[i]];
        s.lx=pad.axis[0]; s.ly=pad.axis[1]; s.rx=pad.axis[3]; s.ry=pad.axis[4];
        s.lt=pad.held[8] ? 1.f : float((pad.axis[2]+32767)/65534.0);
        s.rt=pad.held[15] ? 1.f : float((pad.axis[5]+32767)/65534.0);
        s.left=pad.axis[6]<0 || pad.held[11]; s.right=pad.axis[6]>0 || pad.held[12];
        s.up=pad.axis[7]<0 || pad.held[13]; s.down=pad.axis[7]>0 || pad.held[14];
        return s;
    }
};
}

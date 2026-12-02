#pragma once
// The controller during play on Linux: the first joystick device, read
// directly (Unity's own joystick input names no button the game uses).
// The events are parsed as bunker-window parses them for its pane
// (bunker_window/pad.h); this only says which number is which button.
//
// REINCOMP_PAD_DIR names another folder holding js0, for the tests: a pipe
// fed js_event records stands in for the device. REINCOMP_PAD_NAME gives the
// name a device would report (a pipe reports none), to choose the layout.
#include "bunker_window/pad.h"
#include <cerrno>
#include <cstdlib>
#include <string>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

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

inline std::string devicePath() {
    const char *folder=std::getenv("REINCOMP_PAD_DIR");
    return std::string(folder && *folder ? folder : "/dev/input")+"/js0";
}

class Joystick {
    std::string path,forcedName;
    int fd=-1,axes=0,buttons=0;
    Pad pad{};
    Layout map{};
    double nextLook=0;

    void open(double now) {
        if (now<nextLook) return;
        nextLook=now+1;  // A controller plugged in later is found within a second.
        fd=::open(path.c_str(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
        if (fd<0) return;
        char name[128]{};
        if (ioctl(fd,JSIOCGNAME(sizeof name-1),name)<0) name[0]=0;
        unsigned char count=0;
        axes=ioctl(fd,JSIOCGAXES,&count)<0 ? 8 : count;
        count=0;
        buttons=ioctl(fd,JSIOCGBUTTONS,&count)<0 ? 16 : count;
        const char *chosen=!forcedName.empty() ? forcedName.c_str() : name;
        pad_open(&pad,chosen);
        map=layout(chosen);
        // Until a trigger reports, it is at rest (a joystick axis rests at -32767).
        pad.axis[2]=pad.axis[5]=-32767;
    }
public:
    explicit Joystick(std::string device=devicePath(),std::string name={}) : path(std::move(device)),forcedName(std::move(name)) {
        if (forcedName.empty()) if (const char *value=std::getenv("REINCOMP_PAD_NAME")) forcedName=value;
    }
    Joystick(const Joystick &)=delete;
    Joystick &operator=(const Joystick &)=delete;
    ~Joystick() { if (fd>=0) ::close(fd); }
    bool sony() const { return map.sony; }

    // NOW is seconds on any steady clock.
    State read(double now) {
        State s;
        if (fd<0) open(now);
        if (fd<0) return s;
        js_event event;
        ssize_t count;
        while ((count=::read(fd,&event,sizeof event))==sizeof event) pad_event(&pad,&event);
        if (count<0 && errno!=EAGAIN && errno!=EINTR) {
            // Unplugged: what it held is let go.
            ::close(fd);
            fd=-1;
            nextLook=now+1;
            return s;
        }
        s.connected=true;
        for (int i=0; i<Count; ++i) s.held[i]=map.number[i]<16 && pad.held[map.number[i]];
        s.lx=pad.axis[0]; s.ly=pad.axis[1]; s.rx=pad.axis[3]; s.ry=pad.axis[4];
        if (axes>=6) {
            s.lt=float((pad.axis[2]+32767)/65534.0);
            s.rt=float((pad.axis[5]+32767)/65534.0);
        }
        if (axes>=8) {
            s.left=pad.axis[6]<0; s.right=pad.axis[6]>0;
            s.up=pad.axis[7]<0; s.down=pad.axis[7]>0;
        } else if (!map.sony && buttons>=15) {
            // xpad's dpad_to_buttons: left, right, up, down after the eleven buttons.
            s.left=pad.held[11]; s.right=pad.held[12]; s.up=pad.held[13]; s.down=pad.held[14];
        }
        return s;
    }
};
}

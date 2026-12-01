// Bunker's Display settings on Linux.
//
// The launcher writes them to the file named by REINCOMP_DISPLAY_FILE before
// the game starts and again on every save of the Display page (by rename), as
// key=value lines: width, height, mode (windowed, borderless, exclusive), fps
// (a number or "game"), texture_skip, effects_off, idle. The window's first
// size comes from Unity's own arguments; this applies the rest and any change
// while the game runs. Effects and idle pacing are not applied here: on
// Windows they come from Bunker's native modules, which this player lacks.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <sys/stat.h>

namespace {
using P = void *;
extern "C" P il2cpp_resolve_icall(const char *);
template<class F> F engine(const char *name) { return reinterpret_cast<F>(il2cpp_resolve_icall(name)); }

struct Settings {
    int width=0,height=0,mode=3,fps=0,textureSkip=0;
    bool valid=false;
};
Settings read(const char *path) {
    std::ifstream file(path);
    std::map<std::string,std::string> values;
    for (std::string line; std::getline(file,line);) {
        auto split=line.find('=');
        if (split!=line.npos) values[line.substr(0,split)]=line.substr(split+1);
    }
    Settings s;
    auto number=[&](const char *key,int low,int high){
        auto it=values.find(key);
        return it==values.end() ? low : std::clamp(std::atoi(it->second.c_str()),low,high);
    };
    if (!values.count("mode") || !values.count("fps")) return s;
    s.width=number("width",0,16384); s.height=number("height",0,16384);
    // UnityEngine.FullScreenMode: exclusive 0, borderless window 1, windowed 3.
    s.mode=values["mode"]=="exclusive" ? 0 : values["mode"]=="borderless" ? 1 : 3;
    s.fps=values["fps"]=="game" ? 0 : number("fps",1,1000);
    s.textureSkip=number("texture_skip",0,2);
    s.valid=true;
    return s;
}

// Field actors advance by one physics step per frame. Above the game's
// 30 FPS cap, use the actual frame duration, as in Bunker's mobile players.
void applyFieldStep(int fps) {
    static float original=0;
    if (fps<=30 && original==0) return;
    static const auto delta=engine<float(*)()>("UnityEngine.Time::get_unscaledDeltaTime");
    static const auto fixed=engine<float(*)()>("UnityEngine.Time::get_fixedDeltaTime");
    static const auto setFixed=engine<void(*)(float)>("UnityEngine.Time::set_fixedDeltaTime");
    if (!delta || !fixed || !setFixed) return;
    if (fps<=30) {
        setFixed(original);
        original=0;
        return;
    }
    const float elapsed=delta();
    if (!std::isfinite(elapsed) || elapsed<=0) return;
    const float previous=fixed();
    if (!original) original=previous;
    const float step=std::clamp(elapsed,1.f/240,1.f/30);
    if (previous!=step) setFixed(step);
}
}

// Unity's main thread, once a frame.
void applyLinuxDisplay() {
    static const char *path=std::getenv("REINCOMP_DISPLAY_FILE");
    if (!path || !*path) return;
    using Clock=std::chrono::steady_clock;
    static Settings current;
    static Clock::time_point checked{};
    static timespec modified{};
    static bool first=true;
    static const auto target=engine<int(*)()>("UnityEngine.Application::get_targetFrameRate");
    static const auto setTarget=engine<void(*)(int)>("UnityEngine.Application::set_targetFrameRate");
    static const auto vsync=engine<int(*)()>("UnityEngine.QualitySettings::get_vSyncCount");
    static const auto setVsync=engine<void(*)(int)>("UnityEngine.QualitySettings::set_vSyncCount");
    const auto now=Clock::now();
    if (now-checked>=std::chrono::milliseconds(500)) {
        checked=now;
        struct stat info{};
        if (!stat(path,&info) && (first || info.st_mtim.tv_sec!=modified.tv_sec || info.st_mtim.tv_nsec!=modified.tv_nsec || !current.valid)) {
            modified=info.st_mtim;
            const auto next=read(path);
            if (next.valid) {
                static const auto setLimit=engine<void(*)(int)>("UnityEngine.QualitySettings::set_masterTextureLimit");
                if (setLimit && (first || next.textureSkip!=current.textureSkip)) setLimit(next.textureSkip);
                // The launcher's arguments sized the first window; only a change is applied here.
                if (!first && current.valid && (next.width!=current.width || next.height!=current.height || next.mode!=current.mode)) {
                    static const auto setSize=engine<void(*)(int,int,int,int)>("UnityEngine.Screen::SetResolution");
                    static const auto desktop=engine<void(*)(int *)>("UnityEngine.Screen::get_currentResolution_Injected");
                    int width=next.width,height=next.height;
                    if ((!width || !height) && desktop) { int size[3]{}; desktop(size); width=size[0]; height=size[1]; }
                    if (setSize && width>0 && height>0) setSize(width,height,next.mode,0);
                }
                current=next; first=false;
            }
        }
    }
    // The game sets its own rate as scenes change, so the chosen one is kept each frame.
    if (current.valid && current.fps && target && setTarget) {
        if (vsync && setVsync && vsync()) setVsync(0);
        if (target()!=current.fps) setTarget(current.fps);
    }
    if (current.valid) applyFieldStep(current.fps);
}

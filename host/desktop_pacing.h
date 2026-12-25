#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace desktop_pacing {
inline bool deck() {
    static const bool enabled=[] {
        const char *v=std::getenv("REINCOMP_DECK");
        if(!v || !*v)v=std::getenv("SteamDeck");
        return v && !std::strcmp(v,"1");
    }();
    return enabled;
}

// Let the display clock pace a matching target. Leave the engine's software
// cap in charge for unmatched rates, missing mode information and idle play.
// With Display's V-Sync on, every frame waits for the screen.
inline int syncCount(bool onDeck,int fps,int hz,bool vsync=false) {
    return vsync || (onDeck && fps>30 && fps<=120 && fps==hz) ? 1 : 0;
}
using Resolution=void(*)(int *);
// The screen's refresh rate, a whole number: 59 for 59.94 Hz. 0 when it is unknown.
inline int refreshRate(Resolution current) {
    // Unity 2019.4 Resolution contains width, height and integer refreshRate.
    int mode[3]{};
    if(current)current(mode);
    return mode[2];
}
// vsync is Display's V-Sync as it is now: both players apply a save while the game runs.
inline int sync(int fps, Resolution current, bool vsync=false) {
    if(vsync)return 1;
    if(!deck() || !current || fps<=30 || fps>120)return 0;
    return syncCount(true,fps,refreshRate(current));
}

using Clock=std::chrono::steady_clock;
// Unity leaves out its own frame limit while frames wait for the screen, so
// with V-Sync on the players keep the limit themselves. The game's pace needs
// it too: at 30 FPS its characters move by a thirtieth of a second with every
// frame. From the refresh rate up, the screen sets the pace, and a slightly
// higher limit only catches a minimized window, which waits for no screen.
inline double ownLimit(int fps,int hz,bool vsync) {
    if(!vsync || fps<=0)return 0;
    return hz>0 && fps+1>=hz ? fps*1.05 : fps;
}
struct Limit {
    double due=0;  // when the next frame may start, in milliseconds
    // How long the frame that begins at now has to wait. fps 0 is no limit.
    double wait(double now,double fps) {
        if(fps<=0){due=0;return 0;}
        const double period=1000./fps;
        // Count anew from the first frame, a late one and a changed limit.
        if(due<=0 || now>due+period || due>now+period)due=now;
        const double left=due>now?due-now:0;
        due+=period;
        return left;
    }
};
// Holds the frame until then. sleep(ms) need not be exact, so it ends a little early.
template<class Sleep> inline void hold(Limit &limit,double fps,Sleep sleep) {
    const auto now=[]{return std::chrono::duration<double,std::milli>(Clock::now().time_since_epoch()).count();};
    const double begin=now(),left=limit.wait(begin,fps);
    if(left>.2)sleep(left-.15);
    while(now()<begin+left)__builtin_ia32_pause();
}

// Main-thread time between actual updates, including time spent waiting on
// the renderer. These are not GPU presentation timestamps.
struct Samples {
    std::array<double,600> ms{};
    unsigned count=0;
    double sum=0, peakPad=0;
    int target=0;
    unsigned late=0;
    void add(double elapsed,double pad,int fps,FILE *out) {
        if(target!=fps || elapsed>1000 || elapsed<=0) {
            target=fps;count=late=0;sum=peakPad=0;
            return;
        }
        ms[count++]=elapsed;
        sum+=elapsed;
        if(pad>peakPad)peakPad=pad;
        if(target>0 && elapsed*target>1500)++late;
        if(count!=ms.size())return;
        std::sort(ms.begin(),ms.end());
        if(out) {
            std::fprintf(out,"Frame stats: target=%d updates=%u fps=%.2f p50=%.2f p95=%.2f p99=%.2f worst=%.2f over1.5x=%u padMax=%.2f ms\n",
                         target,count,1000.*count/sum,ms[count/2-1],ms[count*95/100-1],
                         ms[count*99/100-1],ms.back(),late,peakPad);
            std::fflush(out);
        }
        count=late=0;sum=peakPad=0;
    }
};
inline int rate=0;
template<class Work> inline void controller(Work work,FILE *log) {
    static const bool enabled=[]{
        auto v=std::getenv("REINCOMP_FRAME_STATS");
        return v && !std::strcmp(v,"1");
    }();
    if(!enabled){work();return;}
    static Samples stats;
    static auto previous=Clock::now();
    auto start=Clock::now();
    work();
    auto end=Clock::now();
    using Ms=std::chrono::duration<double,std::milli>;
    stats.add(Ms(start-previous).count(),Ms(end-start).count(),rate,log);
    previous=start;
}
} // namespace desktop_pacing

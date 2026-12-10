// A change in Pod Programs while the game runs (a new language, a save edit)
// sends the game back to its title screen. Lunar Tear writes save/title.now
// beside the saves, and Bunker's title_now.c shows the game's own "Returning
// to title screen" when it finds the file, as the Windows player does
// (native-frame-log.h pollBunkerTitle). Without it the Linux game went back
// only at its next call to the server, so a new language seemed to do nothing
// (issue 22). Call once a frame on Unity's main thread; title_now.c looks at
// the file once a second, never during a battle or before the sign-in.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>
extern "C" {
#include "title_now.h"
}

inline void linuxTitleFrame(void *(*resolve)(const char *),void (*say)(const char *)) {
    static const bool ready=[&] {
        // The launcher's layout: the server's data is $REINCOMP_PLAYER_DATA/save (launcher/layout.go).
        const char *data=std::getenv("REINCOMP_PLAYER_DATA");
        if (!data || !*data) return false;
        const std::string marker=std::string(data)+"/save/title.now";
        const bool ok=title_now_init(resolve,say,marker.c_str())==0;
        std::fprintf(stderr,"Title now: %s\n",ok ? "watching for a change in Pod Programs" : "not available");
        return ok;
    }();
    if (ready) title_now_tick();
}

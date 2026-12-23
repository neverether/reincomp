#pragma once
// What Bunker's frame rate overlay (frame_stats.h) says about the picture on the desktop players.
#include <cstdio>
#include <string>

namespace frame_picture {
// "AMD FSR 3.1.4" and "NVIDIA DLSS 310.9.16, preset K" as the overlay's line has room for them.
inline std::string shortName(std::string name) {
    for (const char *maker : {"AMD ","NVIDIA "})
        if (name.rfind(maker,0)==0) name.erase(0,std::char_traits<char>::length(maker));
    if (name.rfind("DLSS",0)==0) return "DLSS";
    return name.substr(0,name.find(','));
}

// Picture is FrameStatsPicture: its width and height come in as the window's. stats is the upscaler plugin's
// FsrStats, or null without it.
using Stats=int(*)(int *size,char *name,int length);
template<class Picture> void fill(Picture &picture,Stats stats) {
    picture.screen_width=picture.width;
    picture.screen_height=picture.height;
    int size[2]{};
    char name[64]{};
    if (!stats || !stats(size,name,sizeof name) || size[0]<=0 || size[1]<=0) return;
    picture.width=size[0];
    picture.height=size[1];
    std::snprintf(picture.scaler,sizeof picture.scaler,"%s",shortName(name).c_str());
}
}

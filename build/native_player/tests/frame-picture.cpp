// What Bunker's frame rate overlay is told about the picture (frame-picture.h).
#include "../frame-picture.h"
#include <cstdio>
#include <cstring>

struct Picture { int width,height,screen_width,screen_height; char scaler[24]; };
static int failed;
static void check(const char *what,bool ok) { if (!ok) { std::printf("FAIL %s\n",what); failed=1; } }

int main() {
    using frame_picture::shortName;
    check("FSR",shortName("AMD FSR 3.1.4")=="FSR 3.1.4");
    check("DLSS",shortName("NVIDIA DLSS 310.9.16, preset K")=="DLSS");
    check("none",shortName("").empty());

    Picture p{1920,1080,3840,2160,""};  // the desktop's own size comes in: the window is what counts
    frame_picture::fill(p,nullptr);
    check("no plugin",p.width==1920 && p.height==1080 && p.screen_width==1920 && p.screen_height==1080 && !*p.scaler);
    p={1920,1080,0,0,""};
    frame_picture::fill(p,[](int *size,char *name,int length){ size[0]=1280;size[1]=720;std::snprintf(name,length,"NVIDIA DLSS 310.9.16, preset K");return 1; });
    check("DLSS running",p.width==1280 && p.height==720 && p.screen_width==1920 && !std::strcmp(p.scaler,"DLSS"));
    p={1920,1080,0,0,""};
    frame_picture::fill(p,[](int *,char *,int){ return 0; });
    check("plugin gave up",p.width==1920 && p.screen_width==1920 && !*p.scaler);
    p={1920,1080,0,0,""};
    frame_picture::fill(p,[](int *size,char *name,int){ size[0]=3840;size[1]=2160;*name=0;return 1; });
    check("supersampling",p.width==3840 && p.screen_width==1920 && !*p.scaler);
    frame_picture::markHdr(p);
    check("supersampling in HDR",!std::strcmp(p.scaler,"Supersampled HDR"));
    p={1920,1080,1920,1080,""};
    frame_picture::markHdr(p);
    check("native in HDR",!std::strcmp(p.scaler,"Native HDR"));
    p={1280,720,1920,1080,"DLSS"};
    frame_picture::markHdr(p);
    check("an upscaler in HDR",!std::strcmp(p.scaler,"DLSS HDR"));
    p={1280,720,1920,1080,""};
    frame_picture::markHdr(p);
    check("stretched in HDR",!std::strcmp(p.scaler,"Stretched HDR"));
    if (!failed) std::puts("PASS frame picture");
    return failed;
}

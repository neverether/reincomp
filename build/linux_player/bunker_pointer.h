#pragma once
#include <dlfcn.h>

// SDL can keep an implicit X11 pointer grab in fullscreen even when its
// window grab flag is clear. The pane belongs to a different X client, so
// release the grab on Unity's own connection when the pane becomes visible.
// Use only the libraries already loaded by the player.
inline void releaseBunkerPointer() {
    auto unity=dlopen("UnityPlayer.so",RTLD_NOW|RTLD_NOLOAD);
    if (!unity) return;
    auto x11=dlopen("libX11.so.6",RTLD_NOW|RTLD_NOLOAD);
    if (x11) {
        // SDL2 SDL_SysWMinfo, with just the X11 member of its 64-byte union.
        struct WindowInfo {
            unsigned char version[3];
            int subsystem;
            union {
                struct { void *display; unsigned long window; } x11;
                unsigned char padding[64];
            } info;
        } wm{{2,0,0},0,{}};
        constexpr int SDL_SYSWM_X11=2;
        using Focus=void *(*)();
        auto mouse=reinterpret_cast<Focus>(dlsym(unity,"SDL_GetMouseFocus"));
        auto keyboard=reinterpret_cast<Focus>(dlsym(unity,"SDL_GetKeyboardFocus"));
        auto query=reinterpret_cast<int(*)(void *,WindowInfo *)>(dlsym(unity,"SDL_GetWindowWMInfo"));
        auto ungrab=reinterpret_cast<int(*)(void *,unsigned long)>(dlsym(x11,"XUngrabPointer"));
        auto flush=reinterpret_cast<int(*)(void *)>(dlsym(x11,"XFlush"));
        auto window=mouse ? mouse() : nullptr;
        if (!window && keyboard) window=keyboard();
        if (window && query && ungrab && flush && query(window,&wm) &&
            wm.subsystem==SDL_SYSWM_X11 && wm.info.x11.display) {
            ungrab(wm.info.x11.display,0);
            flush(wm.info.x11.display);
        }
        dlclose(x11);
    }
    dlclose(unity);
}

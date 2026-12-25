// The launcher's window opens small in a new installation; its first game gets the chosen resolution.
// Compile with MinGW: g++ -std=c++17 -static first-game-window.cpp -o first-game-window.exe
#include "../window-size.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>

namespace {
constexpr DWORD style=WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN;
RECT work{};

HWND open(int width, int height) {
    RECT r{0,0,width,height};
    assert(window_size::adjust(r,style,0,window_size::dpi(GetDesktopWindow())));
    HWND window=CreateWindowExW(0,L"STATIC",L"First game window test",style|WS_VISIBLE,work.left+60,work.top+40,
        r.right-r.left,r.bottom-r.top,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(window);
    return window;
}

RECT place(HWND window) {
    RECT r{};
    assert(GetWindowRect(window,&r));
    return r;
}

bool onScreen(HWND window) {
    const RECT r=place(window);
    return r.left>=work.left && r.top>=work.top && r.right<=work.right && r.bottom<=work.bottom;
}
}

int main() {
    using window_size::FirstGame;
    using window_size::Mode;
    // As the launcher's window: physical pixels at any scale.
    if (auto aware=reinterpret_cast<BOOL(WINAPI *)(HANDLE)>(GetProcAddress(GetModuleHandleW(L"user32"),"SetProcessDpiAwarenessContext")))
        aware(reinterpret_cast<HANDLE>(-4));
    const auto originalDesktop=GetThreadDesktop(GetCurrentThreadId());
    const auto name=L"ReincompFirstGameTest"+std::to_wstring(GetCurrentProcessId());
    HDESK desktop=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
    assert(desktop && SetThreadDesktop(desktop));
    MONITORINFO monitor{sizeof(monitor)};
    assert(GetMonitorInfoW(MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),&monitor));
    work=monitor.rcWork;
    const int roomX=work.right-work.left,roomY=work.bottom-work.top;
    const int small[2]{roomX/3,roomY/3},game[2]{roomX/2,roomY/2};
    const auto data=std::filesystem::temp_directory_path()/name;
    assert(std::filesystem::create_directories(data));

    // The window grows around its middle to the game's size, and that size is saved from then on.
    HWND window=open(small[0],small[1]);
    const auto opened=window_size::current(window);
    FirstGame first;
    first.open(window);
    SetWindowPos(window,nullptr,work.left+roomX/3,work.top+roomY/3,0,0,SWP_NOSIZE|SWP_NOZORDER);
    const RECT before=place(window);
    first.save(window,data);
    assert(!window_size::read(data).width);  // moved, but still the size it opened with
    first.use(window);
    assert(window_size::current(window).width==opened.width);  // the launcher has not named the game's size yet
    first.game={game[0],game[1]};
    first.use(window);
    auto now=window_size::current(window);
    assert(now.width==game[0] && now.height==game[1] && !now.maximized && onScreen(window));
    const RECT after=place(window);
    assert(std::abs(before.left+before.right-after.left-after.right)<=2 && std::abs(before.top+before.bottom-after.top-after.bottom)<=2);
    first.save(window,data);
    assert(window_size::read(data).width==game[0] && window_size::read(data).height==game[1]);
    // Only the first game does this: the player can make the window small again.
    window_size::resizeClient(window,small[0],small[1]);
    first.use(window);
    assert(window_size::current(window).width==opened.width);
    first.save(window,data);
    assert(window_size::read(data).width==opened.width);
    DestroyWindow(window);

    // A resolution without room on the screen keeps its shape, at the screen's edge too.
    window=open(small[0],small[1]);
    first={};
    first.open(window);
    SetWindowPos(window,nullptr,work.right-60,work.bottom-60,0,0,SWP_NOSIZE|SWP_NOZORDER);
    first.game={roomX*2,roomX*2*9/16};
    first.use(window);
    now=window_size::current(window);
    assert(onScreen(window) && std::abs(now.width*9-now.height*16)<=16);
    assert(roomX-now.width<64 || roomY-now.height<128);  // as large as there is room for
    DestroyWindow(window);

    // A size that the player gave the window stays, and so does a maximized window.
    window=open(small[0],small[1]);
    first={};
    first.open(window);
    first.game={game[0],game[1]};
    window_size::resizeClient(window,small[0]+90,small[1]+50);
    first.use(window);
    assert(window_size::current(window).width==small[0]+90);
    window_size::resizeClient(window,small[0],small[1]);
    ShowWindow(window,SW_MAXIMIZE);
    first.use(window);
    assert(IsZoomed(window));
    std::filesystem::remove(data/"window-size");
    first.save(window,data);
    assert(window_size::read(data).maximized==1);
    DestroyWindow(window);

    // Borderless first: the size is there once the player goes back to a window.
    window=open(small[0],small[1]);
    first={};
    first.open(window);
    first.game={game[0],game[1]};
    window_size::Fullscreen fullscreen;
    assert(fullscreen.set(window,Mode::Borderless));
    first.use(window);
    const RECT whole=place(window);
    assert(EqualRect(&whole,&monitor.rcMonitor));
    assert(fullscreen.set(window,Mode::Windowed));
    first.use(window);
    assert(window_size::current(window).width==game[0] && window_size::current(window).height==game[1]);
    DestroyWindow(window);

    std::filesystem::remove_all(data);
    assert(SetThreadDesktop(originalDesktop));
    CloseDesktop(desktop);
    std::puts("first game window: ok");
}

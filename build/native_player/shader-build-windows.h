#pragma once
// An OpenGL context like the game's for shader-build.h, on a window that is
// never shown. The player's entry program must not import these DLLs: they
// would load at every start of the game, before GuestRuntime.dll has reserved
// its addresses.
#include <windows.h>
#include "shader-build.h"

namespace shader_build {
inline int runOnWindows(const wchar_t *library) {
    const auto load = [](const wchar_t *name) { return LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); };
    const HMODULE user = load(L"user32.dll"), gdi = load(L"gdi32.dll"), gl = load(L"opengl32.dll");
#define FROM(dll, name) const auto name = reinterpret_cast<decltype(&::name)>(reinterpret_cast<void *>(GetProcAddress(dll, #name)))
    FROM(user, CreateWindowExW); FROM(user, GetDC); FROM(gdi, ChoosePixelFormat); FROM(gdi, SetPixelFormat);
    FROM(gl, wglCreateContext); FROM(gl, wglMakeCurrent); FROM(gl, wglDeleteContext); FROM(gl, wglGetProcAddress);
#undef FROM
    const HDC dc = GetDC(CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, nullptr, nullptr));
    PIXELFORMATDESCRIPTOR format{};
    format.nSize = sizeof format;
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.cColorBits = 32;
    format.cDepthBits = 24;
    format.cStencilBits = 8;
    HGLRC context = SetPixelFormat(dc, ChoosePixelFormat(dc, &format), &format) ? wglCreateContext(dc) : nullptr;
    if (context && wglMakeCurrent(dc, context)) {
        // Unity's kind of context. A driver may offer it only from within another.
        const auto create = reinterpret_cast<HGLRC (WINAPI *)(HDC, HGLRC, const int *)>(
            reinterpret_cast<void *>(wglGetProcAddress("wglCreateContextAttribsARB")));
        const int core[] = {0x2091, 4, 0x2092, 5, 0x9126, 1, 0};  // WGL_CONTEXT_ MAJOR_VERSION, MINOR_VERSION, PROFILE_MASK
        const HGLRC first = context;
        context = create ? create(dc, nullptr, core) : nullptr;
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(first);
    }
    if (!context || !wglMakeCurrent(dc, context)) {
        std::fprintf(stderr, "Shaders: no OpenGL 4.5 (Windows error %lu)\n", GetLastError());
        return 1;
    }
    const int result = run(_wfopen(library, L"rb"), [&](const char *name) {
        const auto function = reinterpret_cast<void *>(wglGetProcAddress(name));
        return function ? function : reinterpret_cast<void *>(GetProcAddress(gl, name));  // OpenGL 1.1's own
    });
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(context);
    return result;
}
}  // namespace shader_build

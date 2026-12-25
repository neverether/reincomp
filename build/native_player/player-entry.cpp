#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include "gpu-choice.h"
#include "registry-file.h"
#include "shader-build-windows.h"
#include "unity-semaphores.h"

// Match the GPU selection exports of Unity's Windows standalone entry point.
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR commandLine, int show) {
    if (const wchar_t *library = _wgetenv(L"REINCOMP_BUILD_SHADERS")) {
        gpu_choice::install(std::getenv("REINCOMP_GPU"), NvOptimusEnablement, AmdPowerXpressRequestHighPerformance);
        return shader_build::runOnWindows(library);
    }
    constexpr DWORD search = LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32;
    // Unity startup can occupy the translated IL2CPP image's range, on Proton
    // and on Windows (the game then stops with exit status 130). Load the guest
    // runtime first so it can reserve both fixed-address images.
    if (!LoadLibraryExW(L"GuestRuntime.dll", nullptr, search)) {
        std::fprintf(stderr, "Could not load GuestRuntime.dll (Windows error %lu)\n", GetLastError());
        return 1;
    }
    gpu_choice::install(std::getenv("REINCOMP_GPU"), NvOptimusEnablement, AmdPowerXpressRequestHighPerformance);
    auto unity = LoadLibraryExW(L"UnityPlayer.dll", nullptr, search);
    using UnityMain = int (WINAPI *)(HINSTANCE, HINSTANCE, PWSTR, int);
    auto start = unity ? reinterpret_cast<UnityMain>(GetProcAddress(unity, "UnityMain")) : nullptr;
    if (!start) {
        std::fprintf(stderr, "Could not load UnityMain from UnityPlayer.dll (Windows error %lu)\n", GetLastError());
        return 1;
    }
    // Unity's settings go to a file of this installation, not to the registry all of them share.
    registry_file::install(unity);
    if (!unity_semaphores::install(unity))
        std::fprintf(stderr, "Unity keeps the semaphores of Windows\n");
    return start(instance, previous, commandLine, show);
}

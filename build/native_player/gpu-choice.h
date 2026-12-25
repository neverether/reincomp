#pragma once
// Pod Programs > Display > Graphics card, for a PC with more than one.
//
// Windows gives an OpenGL program the card its monitor is plugged into. The
// per-app choice in Windows' own settings only moves a program from built-in
// graphics to the faster card, never the other way. opengl32.dll asks Windows
// which card it is on before it loads that card's driver, so the player
// answers with the chosen card, inside its own process only.
//
// Without that card, or on a Windows that asks in another way, the game runs
// on Windows' choice. The Display page names the card of the latest start.
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <vector>

namespace gpu_choice {
// The parts of the driver kit's d3dkmthk.h used here.
struct FromWindow { HDC dc; UINT adapter; LUID luid; UINT source; };
struct FromLuid { LUID luid; UINT adapter; };
struct Adapter { UINT adapter; LUID luid; ULONG sources; BOOL regions; };
struct Adapters { ULONG count; Adapter *list; };
struct Question { UINT adapter; int type; void *answer; UINT size; };
struct Handle { UINT adapter; };
struct DeviceIds { UINT index, vendor, device, subVendor, subsystem, revision, bus; };
constexpr int hybridCaps = 22, deviceIds = 31;  // KMTQAITYPE_WDDM_1_3_CAPS, _PHYSICALADAPTERDEVICEIDS
constexpr UINT hybridDiscrete = 4;

inline LONG (WINAPI *openFromWindow)(FromWindow *);
inline LONG (WINAPI *openFromLuid)(FromLuid *);
inline LONG (WINAPI *enumerate)(Adapters *);
inline LONG (WINAPI *ask)(Question *);
inline LONG (WINAPI *close)(Handle *);
inline LUID chosen{};

inline LONG WINAPI luidAnswer(FromLuid *request) {
    request->luid = chosen;
    return openFromLuid(request);
}

inline LONG WINAPI windowAnswer(FromWindow *request) {
    const LONG status = openFromWindow(request);
    FromLuid card{chosen, 0};
    if (status < 0 || openFromLuid(&card) < 0) return status;
    Handle windows{request->adapter};
    close(&windows);
    request->adapter = card.adapter;
    request->luid = chosen;
    return status;
}

// Finds the card with these PCI IDs and says whether it is the faster of a
// laptop's two.
inline bool find(UINT vendor, UINT device, bool &fast) {
    std::vector<Adapter> cards(64);
    Adapters all{ULONG(cards.size()), cards.data()};
    if (enumerate(&all) < 0) return false;
    bool found = false;
    for (ULONG i = 0; i < all.count; ++i) {
        DeviceIds ids{};
        UINT caps = 0;
        Question which{cards[i].adapter, deviceIds, &ids, sizeof ids}, kind{cards[i].adapter, hybridCaps, &caps, sizeof caps};
        if (!found && ask(&which) >= 0 && ids.vendor == vendor && ids.device == device) {
            chosen = cards[i].luid;
            fast = ask(&kind) >= 0 && caps & hybridDiscrete;
            found = true;
        }
        Handle done{cards[i].adapter};
        close(&done);
    }
    return found;
}

// Replaces both questions in opengl32.dll's import table.
inline bool answerFor(HMODULE module) {
    const auto base = reinterpret_cast<BYTE *>(module);
    const auto headers = reinterpret_cast<IMAGE_NT_HEADERS *>(base + reinterpret_cast<IMAGE_DOS_HEADER *>(base)->e_lfanew);
    const auto &imports = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!imports.VirtualAddress) return false;
    bool window = false;
    for (auto dll = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + imports.VirtualAddress); dll->Name; ++dll) {
        if (!dll->OriginalFirstThunk) continue;
        auto name = reinterpret_cast<IMAGE_THUNK_DATA *>(base + dll->OriginalFirstThunk);
        auto slot = reinterpret_cast<IMAGE_THUNK_DATA *>(base + dll->FirstThunk);
        for (; name->u1.AddressOfData; ++name, ++slot) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal)) continue;
            const auto import = reinterpret_cast<IMAGE_IMPORT_BY_NAME *>(base + name->u1.AddressOfData)->Name;
            const bool isWindow = !std::strcmp(reinterpret_cast<const char *>(import), "D3DKMTOpenAdapterFromHdc");
            if (!isWindow && std::strcmp(reinterpret_cast<const char *>(import), "D3DKMTOpenAdapterFromLuid")) continue;
            DWORD protection;
            if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &protection)) return false;
            slot->u1.Function = isWindow ? reinterpret_cast<ULONG_PTR>(windowAnswer) : reinterpret_cast<ULONG_PTR>(luidAnswer);
            VirtualProtect(slot, sizeof *slot, protection, &protection);
            window |= isWindow;
        }
    }
    return window;
}

// WANTED is "vendor:device" in PCI's hexadecimal IDs, such as 10de:2684, or
// null for Windows' choice. NVIDIA and AMD are the exports that ask a laptop's
// driver for its faster card: they stay on only for that card. Call it before
// anything loads opengl32.dll.
inline bool install(const char *wanted, DWORD &nvidia, DWORD &amd) {
    UINT vendor = 0, device = 0;
    if (!wanted || std::sscanf(wanted, "%x:%x", &vendor, &device) != 2) return false;
    const auto gdi = LoadLibraryExW(L"gdi32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto get = [gdi](auto &function, const char *name) {
        function = reinterpret_cast<std::decay_t<decltype(function)>>(reinterpret_cast<void *>(gdi ? GetProcAddress(gdi, name) : nullptr));
        return function != nullptr;
    };
    bool fast = false;
    if (!get(openFromWindow, "D3DKMTOpenAdapterFromHdc") || !get(openFromLuid, "D3DKMTOpenAdapterFromLuid") ||
        !get(enumerate, "D3DKMTEnumAdapters2") || !get(ask, "D3DKMTQueryAdapterInfo") || !get(close, "D3DKMTCloseAdapter") ||
        !find(vendor, device, fast)) {
        std::fprintf(stderr, "reincomp: graphics card %04x:%04x, chosen in Display, was not found; Windows chooses\n", vendor, device);
        return false;
    }
    if (!fast) nvidia = amd = 0;
    const auto gl = LoadLibraryExW(L"opengl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!gl || !answerFor(gl)) {
        std::fprintf(stderr, "reincomp: this Windows gives no way to choose the graphics card; Windows chooses\n");
        return false;
    }
    std::fprintf(stderr, "reincomp: graphics card %04x:%04x, chosen in Display\n", vendor, device);
    return true;
}
}  // namespace gpu_choice

#pragma once
// Unity's own settings in a file of this installation.
//
// Unity keeps PlayerPrefs (the game's language, sound and login settings) and
// its window settings under HKEY_CURRENT_USER\Software\<company>\<product>.
// Every installation on the computer shares that key, so one changed
// another's settings. The key is opened in a registry file of the
// installation instead (prefs\unity-settings.hive in its data folder): the
// engine's three calls that open a key are pointed here, and those for its
// own key get the file's copy. Reading and writing values then go to the
// file with no further change.
//
// An installation played before this takes the registry's values over once
// (REINCOMP_PREFS_IMPORT, from the launcher). Where Windows cannot load such
// a file (some Wine versions), or the player was started without the
// launcher, the engine keeps to the registry.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <vector>

namespace registry_file {
inline HKEY hive = nullptr;
inline bool imports = false;
inline LSTATUS (WINAPI *openEx)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY) = RegOpenKeyExW;
inline LSTATUS (WINAPI *createEx)(HKEY, LPCWSTR, DWORD, LPWSTR, DWORD, REGSAM, const LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD) = RegCreateKeyExW;
inline LSTATUS (WINAPI *create)(HKEY, LPCWSTR, PHKEY) = RegCreateKeyW;

// The game's publisher, in both editions' company names ("SQUARE ENIX Co.,Ltd." and the Japanese "... (JP)").
inline bool ours(HKEY root, const wchar_t *key) {
    constexpr wchar_t prefix[] = L"Software\\SQUARE ENIX";
    return hive && root == HKEY_CURRENT_USER && key && !_wcsnicmp(key, prefix, std::size(prefix) - 1);
}

// Every value and key under FROM, into TO. Unity's values are a few kilobytes at most.
inline void copy(HKEY from, HKEY to, int depth = 0) {
    std::vector<wchar_t> name(16384);
    std::vector<BYTE> data(65536);
    for (DWORD index = 0;; ++index) {
        DWORD length = DWORD(name.size()), size = DWORD(data.size()), type = 0;
        LSTATUS status = RegEnumValueW(from, index, name.data(), &length, nullptr, &type, data.data(), &size);
        if (status == ERROR_MORE_DATA && size > data.size()) {
            data.resize(size);
            length = DWORD(name.size());
            status = RegEnumValueW(from, index, name.data(), &length, nullptr, &type, data.data(), &size);
        }
        if (status != ERROR_SUCCESS) break;
        RegSetValueExW(to, name.data(), 0, type, data.data(), size);
    }
    for (DWORD index = 0; depth < 8; ++index) {
        DWORD length = DWORD(name.size());
        if (RegEnumKeyExW(from, index, name.data(), &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        HKEY inner = nullptr, made = nullptr;
        if (openEx(from, name.data(), 0, KEY_READ, &inner) != ERROR_SUCCESS) continue;
        if (createEx(to, name.data(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &made, nullptr) == ERROR_SUCCESS) {
            copy(inner, made, depth + 1);
            RegCloseKey(made);
        }
        RegCloseKey(inner);
    }
}

// The registry's values for KEY, once, for an installation that had them there.
inline void bring(const wchar_t *key) {
    if (!imports) return;
    HKEY there = nullptr, here = nullptr;
    if (openEx(hive, key, 0, KEY_READ, &here) == ERROR_SUCCESS) { RegCloseKey(here); return; }
    if (openEx(HKEY_CURRENT_USER, key, 0, KEY_READ, &there) != ERROR_SUCCESS) return;
    if (createEx(hive, key, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &here, nullptr) == ERROR_SUCCESS) {
        copy(there, here);
        RegCloseKey(here);
    }
    RegCloseKey(there);
}

inline LSTATUS WINAPI openOurs(HKEY root, LPCWSTR key, DWORD options, REGSAM access, PHKEY result) {
    if (!ours(root, key)) return openEx(root, key, options, access, result);
    bring(key);
    return openEx(hive, key, options, access, result);
}
inline LSTATUS WINAPI createOursEx(HKEY root, LPCWSTR key, DWORD reserved, LPWSTR type, DWORD options, REGSAM access,
                                   const LPSECURITY_ATTRIBUTES security, PHKEY result, LPDWORD disposition) {
    if (!ours(root, key)) return createEx(root, key, reserved, type, options, access, security, result, disposition);
    bring(key);
    return createEx(hive, key, reserved, type, options, access, security, result, disposition);
}
inline LSTATUS WINAPI createOurs(HKEY root, LPCWSTR key, PHKEY result) {
    if (!ours(root, key)) return create(root, key, result);
    bring(key);
    return create(hive, key, result);
}

// The place in MODULE's import table that holds advapi32's NAME.
inline void **importSlot(HMODULE module, const char *name) {
    auto base = reinterpret_cast<uint8_t *>(module);
    auto headers = reinterpret_cast<IMAGE_NT_HEADERS *>(base + reinterpret_cast<IMAGE_DOS_HEADER *>(base)->e_lfanew);
    auto imports = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    for (auto dll = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + imports); imports && dll->Name; ++dll) {
        if (_stricmp(reinterpret_cast<char *>(base + dll->Name), "advapi32.dll")) continue;
        auto names = reinterpret_cast<IMAGE_THUNK_DATA *>(base + dll->OriginalFirstThunk);
        auto slots = reinterpret_cast<void **>(base + dll->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots)
            if (!IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) &&
                !std::strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME *>(base + names->u1.AddressOfData)->Name, name))
                return slots;
    }
    return nullptr;
}

// Loads the installation's registry file. False when the registry is kept.
inline bool load(const std::filesystem::path &file) {
    using Load = LONG (WINAPI *)(LPCWSTR, PHKEY, REGSAM, DWORD, DWORD);
    const auto loadKey = reinterpret_cast<Load>(GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "RegLoadAppKeyW"));
    std::error_code failed;
    std::filesystem::create_directories(file.parent_path(), failed);
    const LONG status = loadKey && !failed ? loadKey(file.c_str(), &hive, KEY_ALL_ACCESS, 0, 0) : ERROR_CALL_NOT_IMPLEMENTED;
    if (status != ERROR_SUCCESS) {
        hive = nullptr;
        std::fprintf(stderr, "Unity keeps its settings in the registry (Windows error %ld)\n", status);
    }
    return hive != nullptr;
}

// Call this before the engine starts. ENGINE keeps the registry if it is not as expected.
inline bool install(HMODULE engine) {
    const wchar_t *data = _wgetenv(L"REINCOMP_PLAYER_DATA"), *profile = _wgetenv(L"REINCOMP_BENCH_PROFILE");
    if (!data || !*data || (profile && *profile)) return false;
    struct {const char *name; void *to; void **slot;} calls[] = {
        {"RegOpenKeyExW", reinterpret_cast<void *>(openOurs), nullptr},
        {"RegCreateKeyExW", reinterpret_cast<void *>(createOursEx), nullptr},
        {"RegCreateKeyW", reinterpret_cast<void *>(createOurs), nullptr},
    };
    for (auto &call : calls)
        if (!(call.slot = importSlot(engine, call.name))) return false;
    const wchar_t *import = _wgetenv(L"REINCOMP_PREFS_IMPORT");
    imports = import && *import;
    if (!load(std::filesystem::path(data) / L"prefs" / L"unity-settings.hive")) return false;
    DWORD old = 0;
    for (auto &call : calls) {
        if (!VirtualProtect(call.slot, sizeof(void *), PAGE_READWRITE, &old)) return false;
        *call.slot = call.to;
        VirtualProtect(call.slot, sizeof(void *), old, &old);
    }
    return true;
}
}

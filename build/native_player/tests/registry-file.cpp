// An installation's settings are in its own files, not in the registry every
// installation shares: Unity's key, the saved preferences and the device ID.
// The registry keys used here are made for this run alone and removed again.
#include "../registry-file.h"
#include "../../../host/windows_android_id.h"
#include "../../../host/windows_app_store.h"
#include "../../../host/windows_shared_preferences.h"
#include <cassert>
#include <string>

using namespace bunker::windows;
namespace fs = std::filesystem;

static void environment(const wchar_t *name, const std::wstring &value) { _wputenv_s(name, value.c_str()); }

static std::wstring text(HKEY key, const wchar_t *name) {
    wchar_t data[64]{};
    DWORD size = sizeof data - sizeof(wchar_t), type = 0;
    return RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE *>(data), &size) == ERROR_SUCCESS && type == REG_SZ ? data : L"";
}
static void set(HKEY key, const wchar_t *name, const std::wstring &value) {
    assert(RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()), DWORD((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
}

// What the engine does with its key, through the calls the player points here.
static std::wstring engineReads(const std::wstring &key, const wchar_t *name) {
    HKEY opened = nullptr;
    if (registry_file::openOurs(HKEY_CURRENT_USER, key.c_str(), 0, KEY_READ, &opened) != ERROR_SUCCESS) return L"";
    auto value = text(opened, name);
    RegCloseKey(opened);
    return value;
}
static void engineWrites(const std::wstring &key, const wchar_t *name, const std::wstring &value, bool extended) {
    HKEY opened = nullptr;
    assert((extended ? registry_file::createOursEx(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &opened, nullptr)
                     : registry_file::createOurs(HKEY_CURRENT_USER, key.c_str(), &opened)) == ERROR_SUCCESS);
    set(opened, name, value);
    RegCloseKey(opened);
}

static void unity(const fs::path &root, const std::wstring &company) {
    const auto key = company + L"\\Nier Reincarnation";
    HKEY shared = nullptr;
    assert(RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &shared, nullptr) == ERROR_SUCCESS);
    set(shared, L"language", L"shared");
    HKEY inner = nullptr;
    assert(RegCreateKeyExW(shared, L"Window", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &inner, nullptr) == ERROR_SUCCESS);
    set(inner, L"size", L"1920");
    RegCloseKey(inner);

    // A new installation: nothing of the registry's, and nothing of its own reaches the registry.
    assert(registry_file::load(root / L"new" / L"prefs" / L"unity-settings.hive"));
    registry_file::imports = false;
    assert(engineReads(key, L"language").empty());
    engineWrites(key, L"language", L"mine", true);
    engineWrites(key, L"volume", L"3", false);
    assert(engineReads(key, L"language") == L"mine" && engineReads(key, L"volume") == L"3");
    assert(text(shared, L"language") == L"shared" && text(shared, L"volume").empty());
    // Keys of other programs are the registry's as before.
    HKEY other = nullptr;
    assert(registry_file::openOurs(HKEY_CURRENT_USER, L"Software\\Microsoft", 0, KEY_READ, &other) == ERROR_SUCCESS);
    RegCloseKey(other);
    assert(!registry_file::ours(HKEY_LOCAL_MACHINE, key.c_str()) && !registry_file::ours(HKEY_CURRENT_USER, L"Software\\Bunker"));
    RegCloseKey(registry_file::hive);

    // It is still there at the next start.
    assert(registry_file::load(root / L"new" / L"prefs" / L"unity-settings.hive"));
    assert(engineReads(key, L"language") == L"mine");
    RegCloseKey(registry_file::hive);

    // One played before takes the registry's values once, and keeps its own after.
    assert(registry_file::load(root / L"played" / L"prefs" / L"unity-settings.hive"));
    registry_file::imports = true;
    assert(engineReads(key, L"language") == L"shared");
    assert(engineReads(key + L"\\Window", L"size") == L"1920");
    engineWrites(key, L"language", L"changed", true);
    set(shared, L"language", L"another installation");
    assert(engineReads(key, L"language") == L"changed");
    RegCloseKey(registry_file::hive);
    registry_file::hive = nullptr;
    // With no file, the registry.
    assert(engineReads(key, L"language") == L"another installation");

    RegCloseKey(shared);
    assert(RegDeleteTreeW(HKEY_CURRENT_USER, company.c_str()) == ERROR_SUCCESS);
}

static void android(const fs::path &root, const std::u16string &package) {
    const std::wstring wide(package.begin(), package.end()), key = L"Software\\Bunker\\Apps\\" + wide;
    SharedPreferencesSnapshot shared, mine;
    shared[u"token"].text = u"shared";
    mine[u"token"].text = u"mine";
    environment(L"REINCOMP_PLAYER_DATA", L"");
    environment(L"REINCOMP_PREFS_IMPORT", L"");
    assert(MakeWindowsSharedPreferencesBackend(package).write(package, shared) == 0);
    HKEY secure = nullptr;
    assert(RegCreateKeyExW(HKEY_CURRENT_USER, (key + L"\\SecureSettings").c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &secure, nullptr) == ERROR_SUCCESS);
    set(secure, L"android_id", L"0123456789abcdef");
    assert(MakeWindowsAndroidIdReader(package)() == u"0123456789abcdef");

    // A new installation.
    environment(L"REINCOMP_PLAYER_DATA", (root / L"new").wstring());
    auto store = MakeWindowsSharedPreferencesBackend(package);
    assert(!store.read(package) && !MakeWindowsAndroidIdReader(package)());
    assert(store.write(package, mine) == 0);
    assert(store.read(package)->at(u"token").text == u"mine" && !store.read(package + u".v2.playerprefs"));
    assert(fs::exists(root / L"new" / L"prefs" / (wide + L".prefs")) && !fs::exists(root / L"new" / L"prefs" / (wide + L".prefs.part")));
    assert(MakeWindowsSharedPreferencesBackend(package).read(package)->at(u"token").text == u"mine");

    // One played before.
    environment(L"REINCOMP_PLAYER_DATA", (root / L"played").wstring());
    environment(L"REINCOMP_PREFS_IMPORT", L"1");
    store = MakeWindowsSharedPreferencesBackend(package);
    assert(store.read(package)->at(u"token").text == u"shared" && MakeWindowsAndroidIdReader(package)() == u"0123456789abcdef");
    assert(fs::exists(root / L"played" / L"prefs" / L"android_id"));
    assert(store.write(package, mine) == 0);
    set(secure, L"android_id", L"fedcba9876543210");
    assert(store.read(package)->at(u"token").text == u"mine" && MakeWindowsAndroidIdReader(package)() == u"0123456789abcdef");

    // The registry was only read: it holds what it held, for the installations still using it.
    environment(L"REINCOMP_PLAYER_DATA", L"");
    assert(MakeWindowsSharedPreferencesBackend(package).read(package)->at(u"token").text == u"shared");
    // A benchmark profile keeps its own copy in the registry.
    environment(L"REINCOMP_PLAYER_DATA", (root / L"new").wstring());
    environment(L"REINCOMP_BENCH_PROFILE", L"test");
    assert(WindowsAppStoreDir().empty() && !MakeWindowsSharedPreferencesBackend(package).read(package));
    environment(L"REINCOMP_BENCH_PROFILE", L"");

    RegCloseKey(secure);
    assert(RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str()) == ERROR_SUCCESS);
}

int main() {
    const auto run = std::to_wstring(GetCurrentProcessId());
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    const auto root = fs::path(temp) / (L"reincomp-registry-file-" + run);
    fs::remove_all(root);
    unity(root, L"Software\\SQUARE ENIX reincomp test " + run);
    const auto name = L"reincomp.test.p" + run;
    android(root, std::u16string(name.begin(), name.end()));
    // The engine's import of a key-opening call is found; one it does not import is not.
    assert(registry_file::importSlot(GetModuleHandleW(nullptr), "RegOpenKeyExW"));
    assert(!registry_file::importSlot(GetModuleHandleW(nullptr), "RegNoSuchCall"));
    fs::remove_all(root);
    std::puts("registry-file: ok");
}

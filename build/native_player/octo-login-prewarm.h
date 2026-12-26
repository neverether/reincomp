#pragma once
#include <windows.h>
#include <winioctl.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <filesystem>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>
#include "texture-cache.h"

namespace octo_login_prewarm {
namespace fs = std::filesystem;
// A populated English login used about 2,500 bundles. Bound both the learned
// working set and each read; Unity may need only the header of a large file.
constexpr size_t maxEntries = 4096;
constexpr size_t readBytes = 16 * 1024;
constexpr int readers = 6;
constexpr wchar_t hintFile[] = L"octo-login-reads-v1.tsv";

struct Handle {
    HANDLE value;
    explicit Handle(HANDLE handle) : value(handle) {}
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

inline bool rotational(const fs::path &data) {
    wchar_t mount[MAX_PATH]{}, volume[MAX_PATH]{};
    if (!GetVolumePathNameW(data.c_str(), mount, MAX_PATH) ||
        !GetVolumeNameForVolumeMountPointW(mount, volume, MAX_PATH)) return false;
    volume[wcslen(volume)-1] = 0;
    Handle device{CreateFileW(volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, 0, nullptr)};
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageDeviceSeekPenaltyProperty;
    query.QueryType = PropertyStandardQuery;
    DEVICE_SEEK_PENALTY_DESCRIPTOR result{};
    DWORD bytes = 0;
    return device.value != INVALID_HANDLE_VALUE &&
           DeviceIoControl(device.value, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query),
                           &result, sizeof(result), &bytes, nullptr) &&
           bytes >= sizeof(result) && result.IncursSeekPenalty;
}

// Hints contain only Octo directory names, payload digests and converter keys.
// They are used for advisory reads. Octo still opens and verifies the live files.
struct Entry {
    std::string directory, digest, bundle;
    bool valid() const {
        constexpr char hex[] = "0123456789abcdef";
        constexpr char suffix[] = "-00000000.winbundle";
        return directory.size() >= 4 && directory.size() <= 194 && directory.size()%2 == 0 &&
               directory.find_first_not_of("0123456789ABCDEF") == directory.npos &&
               digest.size() == 32 && digest.find_first_not_of(hex) == digest.npos &&
               bundle.size() == 64 + sizeof(suffix)-1 && bundle.compare(64, bundle.npos, suffix) == 0 &&
               bundle.find_first_not_of(hex) == 64;
    }
    std::string line() const { return directory + '\t' + digest + '\t' + bundle; }
};

struct Session {
    explicit Session(fs::path root) : data(std::move(root)), generation(++nextGeneration) {}
    inline static std::atomic<uint64_t> nextGeneration{};
    fs::path data;
    uint64_t generation;
    std::atomic<bool> stop{};
    bool enabled = false, titleTapped = false; // guarded by sessionMutex
    std::atomic<size_t> next{};
    std::vector<fs::path> files;
    ULONGLONG deadline = GetTickCount64() + 120000;
    std::vector<std::string> observed;
    std::unordered_set<std::string> seen;
};
inline std::mutex sessionMutex;
inline std::shared_ptr<Session> current;
inline std::atomic<bool> capturing{};

inline bool plainFile(HANDLE file,const fs::path &path) {
    if (file == INVALID_HANDLE_VALUE) return false;
    // The expected path is rooted at the resolved data directory. A parent
    // junction or replaced leaf must not turn a disk hint into an outside read.
    wchar_t actual[1024];
    auto n = GetFinalPathNameByHandleW(file, actual, 1024, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!n || n >= 1024 || _wcsicmp(actual, path.c_str())) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    return GetFileInformationByHandle(file, &info) &&
           !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
}
inline DWORD readPrefix(const fs::path &path, std::array<char,readBytes> &buffer) {
    Handle file{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    DWORD got = 0;
    if (plainFile(file.value,path))
        ReadFile(file.value,buffer.data(),static_cast<DWORD>(buffer.size()),&got,nullptr);
    return got;
}

using Job = void (*)(Session &);
struct Task { std::shared_ptr<Session> session; Job run; HMODULE module; };
inline void CALLBACK callback(PTP_CALLBACK_INSTANCE instance, void *context) {
    std::unique_ptr<Task> task(static_cast<Task *>(context));
    FreeLibraryWhenCallbackReturns(instance, task->module);
    try { task->run(*task->session); } catch (const std::exception &) { /* optional cache hint */ }
}
inline bool submit(const std::shared_ptr<Session> &session, Job run) {
    auto task = std::make_unique<Task>(Task{session,run,nullptr});
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(&callback), &task->module)) return false;
    auto raw = task.release();
    if (TrySubmitThreadpoolCallback(callback, raw, nullptr)) return true;
    FreeLibrary(raw->module);
    delete raw;
    return false;
}
inline void consume(Session &session) {
    std::array<char,readBytes> buffer;
    while (!session.stop.load(std::memory_order_relaxed) && GetTickCount64() < session.deadline) {
        auto row = session.next.fetch_add(1, std::memory_order_relaxed);
        if (row >= session.files.size()) break;
        readPrefix(session.files[row],buffer);
    }
}
inline void prepare(Session &session) {
    if (!rotational(session.data)) return;
    {
        std::lock_guard lock(sessionMutex);
        if (current.get() != &session) return;
        session.enabled = true;
        capturing.store(session.titleTapped);
    }
    Handle root{CreateFileW(session.data.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr)};
    wchar_t real[1024];
    if (root.value == INVALID_HANDLE_VALUE) return;
    auto n = GetFinalPathNameByHandleW(root.value,real,1024,FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!n || n >= 1024) return;
    fs::path data(real);
    auto hint = data / hintFile;
    Handle input{CreateFileW(hint.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    LARGE_INTEGER size;
    if (!plainFile(input.value,hint) || !GetFileSizeEx(input.value,&size) ||
        size.QuadPart <= 0 || size.QuadPart > 2*1024*1024) return;
    std::string contents(static_cast<size_t>(size.QuadPart), '\0');
    DWORD got = 0;
    if (!ReadFile(input.value,contents.data(),static_cast<DWORD>(contents.size()),&got,nullptr) || got != contents.size()) return;
    std::istringstream rows(contents);
    auto octo = data / L"storage/files/octo/v1/301";
    auto desktop = data / texture_cache::windowsDirectory();
    std::string line;
    while (session.files.size() < maxEntries*3 && std::getline(rows,line)) {
        auto a = line.find('\t'), b = a == line.npos ? a : line.find('\t',a+1);
        if (b == line.npos) continue;
        Entry e{line.substr(0,a),line.substr(a+1,b-a-1),line.substr(b+1)};
        if (!e.valid()) continue;
        auto dir = octo / e.directory.substr(e.directory.size()-1) / e.directory;
        session.files.push_back((dir / L".meta").make_preferred());
        session.files.push_back((dir / e.digest).make_preferred());
        session.files.push_back((desktop / e.bundle).make_preferred());
    }
    if (session.files.empty()) return;
    {
        std::lock_guard lock(sessionMutex);
        if (current.get() != &session || session.stop.load()) return;
        for (int i=1;i<readers;++i) if (!submit(current,consume)) break;
    }
    consume(session);
}
inline void save(Session &session) {
    if (session.observed.empty()) return;
    auto destination = session.data / hintFile;
    auto temporary = destination;
    temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(session.generation) + L".tmp";
    std::string contents;
    for (const auto &line : session.observed) { contents += line; contents += '\n'; }
    bool written;
    {
        Handle output{CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr)};
        if (output.value==INVALID_HANDLE_VALUE) return;
        DWORD count = 0;
        written = WriteFile(output.value,contents.data(),static_cast<DWORD>(contents.size()),&count,nullptr) && count==contents.size();
    }
    if (written) {
        static std::mutex publishMutex;
        static uint64_t latest = 0;
        std::lock_guard lock(publishMutex);
        if (session.generation >= latest && MoveFileExW(temporary.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING)) {
            latest = session.generation;
            return;
        }
    }
    DeleteFileW(temporary.c_str());
}
inline void begin(const fs::path &data, bool titleTapped) {
    std::lock_guard lock(sessionMutex);
    if (!current) {
        current = std::make_shared<Session>(data);
        submit(current,prepare);
    }
    if (titleTapped) {
        current->titleTapped = true;
        capturing.store(current->enabled);
    }
}
inline void finish() {
    std::lock_guard lock(sessionMutex);
    capturing.store(false);
    if (!current) return;
    auto completed = std::move(current);
    completed->stop.store(true);
    if (!completed->observed.empty()) submit(completed,save);
}
inline void observe(const fs::path &source,const fs::path &converted) noexcept {
    if (!capturing.load(std::memory_order_relaxed) || source.empty() || converted.empty()) return;
    try {
        std::lock_guard lock(sessionMutex);
        if (!current || !current->titleTapped || !current->enabled || current->observed.size() >= maxEntries) return;
        auto dir = source.parent_path();
        Entry entry{dir.filename().u8string(),source.filename().u8string(),converted.filename().u8string()};
        if (!entry.valid() || dir.parent_path().filename() != entry.directory.substr(entry.directory.size()-1) ||
            dir.parent_path().parent_path().filename() != L"301") return;
        auto line = entry.line();
        if (current->seen.insert(line).second) current->observed.push_back(std::move(line));
    } catch (const std::exception &) { /* A hint cannot fail the bundle request. */ }
}
}

#pragma once
// Where one installation keeps what Android would keep for the app: its saved
// preferences and its device ID. They used to be in the registry, which every
// installation on the computer shares, so one changed another's settings.
// The launcher names the installation's data folder; a player started without
// it, and a benchmark profile, keep to the registry as before.
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace bunker::windows {
#ifdef _WIN32
// Empty when the registry is to be used.
inline std::filesystem::path WindowsAppStoreDir() {
  const wchar_t *data = _wgetenv(L"REINCOMP_PLAYER_DATA"), *profile = _wgetenv(L"REINCOMP_BENCH_PROFILE");
  if (!data || !*data || (profile && *profile)) return {};
  return std::filesystem::path(data) / L"prefs";
}
// An installation played before these files existed takes its registry values
// over once, at the first start that has none of them (the launcher says so).
inline bool WindowsAppStoreImports() {
  const wchar_t *import = _wgetenv(L"REINCOMP_PREFS_IMPORT");
  return import && *import;
}
// The file's bytes; nothing when there is no such file. limit is the most it may hold.
inline std::optional<std::vector<uint8_t>> ReadAppStoreFile(const std::filesystem::path &path, size_t limit, DWORD &status) {
  status = ERROR_SUCCESS;
  HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    const DWORD error = GetLastError();
    if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) status = error;
    return {};
  }
  LARGE_INTEGER size{};
  std::vector<uint8_t> data;
  if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || uint64_t(size.QuadPart) > limit) status = ERROR_FILE_TOO_LARGE;
  else {
    data.resize(size_t(size.QuadPart));
    DWORD read = 0;
    if (!data.empty() && (!ReadFile(file, data.data(), DWORD(data.size()), &read, nullptr) || read != data.size()))
      status = GetLastError() ? GetLastError() : ERROR_READ_FAULT;
  }
  CloseHandle(file);
  if (status) return {};
  return data;
}
// The whole file or the one before: written beside it, flushed, then put in its place.
inline DWORD WriteAppStoreFile(const std::filesystem::path &path, const std::vector<uint8_t> &data) {
  std::error_code failed;
  std::filesystem::create_directories(path.parent_path(), failed);
  if (failed) return ERROR_PATH_NOT_FOUND;
  auto part = path;
  part += L".part";
  HANDLE file = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return GetLastError();
  DWORD written = 0, status = ERROR_SUCCESS;
  if ((!data.empty() && (!WriteFile(file, data.data(), DWORD(data.size()), &written, nullptr) || written != data.size())) ||
      !FlushFileBuffers(file))
    status = GetLastError() ? GetLastError() : ERROR_WRITE_FAULT;
  CloseHandle(file);
  if (!status && !MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) status = GetLastError();
  if (status) DeleteFileW(part.c_str());
  return status;
}
#endif
}  // namespace bunker::windows

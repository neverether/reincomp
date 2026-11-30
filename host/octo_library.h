#pragma once

#include <array>
#include <windows.h>
#include <bcrypt.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>

namespace bunker::windows {

// Octo obtains requested files through the local asset server.
// Only its completed downloads are candidates for sharing with the imported library.
class OctoLibrary {
  struct Record { std::string name, relative; bool android; };
  std::filesystem::path data_, library_, app_, base_, android_;
  std::unordered_multimap<std::string, Record> records_;
  bool loaded_ = false;
  ULONGLONG retryIndexAt_ = 0;

  static bool hexadecimal(const std::string &s, const char *digits) {
    return !s.empty() && s.find_first_not_of(digits) == s.npos;
  }
  static bool payloadName(const std::string &s) {
    return (s.size() == 32 || (s.size() == 36 && s.compare(32, 4, ".mp4") == 0)) &&
           hexadecimal(s.substr(0, 32), "0123456789abcdef");
  }
  void load() {
    if (std::filesystem::exists(data_ / "octo-library-v1.tsv.checking")) return;
    // The launcher holds the per-install cache lock throughout play. Recover
    // the single staging link if the previous player exited mid-publication.
    DeleteFileW((data_ / "octo-library-link.tmp").c_str());
    auto revision = library_ / "assets/revisions/0";
    base_ = std::filesystem::weakly_canonical(revision);
    android_ = std::filesystem::weakly_canonical(revision / "android");
    std::ifstream input(data_ / "octo-library-v1.tsv", std::ios::binary);
    std::string row;
    if (!std::getline(input, row) || row.size() != 64 || !hexadecimal(row, "0123456789abcdef")) return;
    loaded_ = true;
    while (std::getline(input, row)) {
      auto a = row.find('\t'), b = row.find('\t', a + 1), c = row.find('\t', b + 1);
      if (a == row.npos || b == row.npos || c == row.npos) continue;
      auto id = row.substr(0, a), name = row.substr(a + 1, b - a - 1);
      auto label = row.substr(b + 1, c - b - 1), path = row.substr(c + 1);
      if (id.size() < 4 || id.size() > 194 || id.size() % 2 || !hexadecimal(id, "0123456789ABCDEF") ||
          !payloadName(name) || (label != "base" && label != "android") ||
          (path.rfind("assetbundle/", 0) && path.rfind("resources/", 0)) ||
          path.find_first_of("\\:\t\r") != path.npos || path.find('\0') != path.npos ||
          path.find("/../") != path.npos) continue;
      records_.emplace(std::move(id), Record{std::move(name), std::move(path), label == "android"});
    }
  }
  static bool matches(const std::filesystem::path &file, const std::string &name) {
    struct Hash {
      BCRYPT_ALG_HANDLE algorithm = nullptr;
      BCRYPT_HASH_HANDLE hash = nullptr;
      ~Hash() {
        if (hash) BCryptDestroyHash(hash);
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
      }
    } state;
    if (BCryptOpenAlgorithmProvider(&state.algorithm, BCRYPT_MD5_ALGORITHM, nullptr, 0) < 0 ||
        BCryptCreateHash(state.algorithm, &state.hash, nullptr, 0, nullptr, 0, 0) < 0) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::array<unsigned char, 64 * 1024> buffer;
    do {
      in.read(reinterpret_cast<char *>(buffer.data()), buffer.size());
      if (BCryptHashData(state.hash, buffer.data(), static_cast<ULONG>(in.gcount()), 0) < 0) return false;
    } while (in);
    std::array<unsigned char, 16> hash;
    if (!in.eof() || in.bad() || BCryptFinishHash(state.hash, hash.data(), hash.size(), 0) < 0) return false;
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < hash.size(); ++i)
      if (name[2*i] != digits[hash[i] >> 4] || name[2*i + 1] != digits[hash[i] & 15]) return false;
    return true;
  }
public:
  OctoLibrary() {
    const auto data = _wgetenv(L"REINCOMP_PLAYER_DATA"), library = _wgetenv(L"REINCOMP_OCTO_LIBRARY");
    if (library && *library && data && *data) {
      std::error_code error;
      data_ = std::filesystem::canonical(data, error);
      if (error) return;
      library_ = library;
      app_ = data_ / "storage/files/octo/v1/301";
    }
  }
  // Called following a successful rename, under the guest namespace's exclusive lock.
  void shareDownload(const std::filesystem::path &source, const std::filesystem::path &dest) noexcept {
    namespace fs = std::filesystem;
    if (app_.empty()) return;
    try {
      auto object = dest.parent_path(), shard = object.parent_path();
      if (shard.parent_path() != app_) return;
      auto octo = app_.parent_path().parent_path();
      if (source.parent_path() != octo / "d" && source.parent_path() != octo / "t") return;
      auto id = object.filename().u8string(), name = dest.filename().u8string();
      if (id.empty() || shard.filename() != id.substr(id.size()-1) || !payloadName(name)) return;
      if (!loaded_) {
        auto now = GetTickCount64();
        if (now < retryIndexAt_) return;
        retryIndexAt_ = now + 1000;
        load();
      }
      auto range = records_.equal_range(id);
      for (auto it = range.first; it != range.second; ++it) {
        const auto &entry = it->second;
        if (entry.name != name) continue;
        const auto &root = entry.android ? android_ : base_;
        std::error_code error;
        auto original = fs::canonical(root / fs::u8path(entry.relative), error);
        if (error) continue;
        auto relative = original.lexically_relative(root);
        if (relative.empty() || *relative.begin() == L".." || !fs::is_regular_file(original, error)) continue;
        if (GetFileAttributesW(original.c_str()) & FILE_ATTRIBUTE_READONLY) continue;
        auto stage = data_ / "octo-library-link.tmp";
        if (!CreateHardLinkW(stage.c_str(), original.c_str(), nullptr)) continue;
        struct Cleanup { const fs::path &path; ~Cleanup() { DeleteFileW(path.c_str()); } } cleanup{stage};
        if (matches(stage, name) && matches(dest, name) &&
            MoveFileExW(stage.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING)) return;
      }
    } catch (const std::exception &) { /* Keep the original completed download. */ }
  }
};
}

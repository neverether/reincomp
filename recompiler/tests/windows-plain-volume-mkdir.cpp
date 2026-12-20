// Guest mkdir inside a writable mount. Pass a folder on the volume to test:
// NTFS gets the owner-only DACL, exFAT and FAT32 get an ordinary folder.
#include "../../host/filesystem.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <windows.h>

int main(int argc, char **argv) {
  assert(argc == 2);
  namespace fs = std::filesystem;
  const fs::path root = fs::u8path(argv[1]) / "plain-volume-mkdir";
  fs::remove_all(root);
  fs::create_directories(root);
  wchar_t volume[MAX_PATH];
  DWORD flags = 0;
  assert(GetVolumePathNameW(root.c_str(), volume, MAX_PATH));
  assert(GetVolumeInformationW(volume, nullptr, 0, nullptr, nullptr, &flags, nullptr, 0));
  bunker::windows::FileSystem files;
  files.MountDirectory("/data/user/0/bunker", root, true);
  // The game's first folders: Octo's cache, then one below it.
  assert(files.Mkdir("/data/user/0/bunker/files", 0700) == 0);
  assert(files.Mkdir("/data/user/0/bunker/files/octo", 0777) == 0);
  assert(fs::is_directory(root / "files/octo"));
  assert(files.Mkdir("/data/user/0/bunker/files/octo", 0777) == -1 && files.Error() == 17);
  assert(files.Mkdir("/data/user/0/bunker/absent/child", 0700) == -1 && files.Error() == 2);
  const int fd = files.Open("/data/user/0/bunker/files/octo/probe", 0101 /* O_WRONLY|O_CREAT */, 0600);
  assert(fd >= 0 && files.Write(fd, "ok", 2) == 2 && files.Close(fd) == 0);
  assert(fs::file_size(root / "files/octo/probe") == 2);
  // What Octo does with a download: stat it, move it into place, list the folder.
  bunker::windows::AndroidStat first{}, moved{};
  assert(files.Stat("/data/user/0/bunker/files/octo/probe", &first) == 0 && first.size == 2);
  assert(files.Rename("/data/user/0/bunker/files/octo/probe", "/data/user/0/bunker/files/octo/payload") == 0);
  assert(files.Stat("/data/user/0/bunker/files/octo/payload", &moved) == 0 && moved.size == 2);
  assert(files.Stat("/data/user/0/bunker/files/octo/probe", &first) == -1 && files.Error() == 2);
  const auto listing = files.OpenDir("/data/user/0/bunker/files/octo");
  assert(listing);
  int entries = 0;
  while (files.ReadDir(listing)) ++entries;
  assert(entries == 3);  // ".", ".." and the payload
  assert(files.CloseDir(listing) == 0);
  assert(files.Unlink("/data/user/0/bunker/files/octo/payload") == 0);
  assert(files.Rmdir("/data/user/0/bunker/files/octo") == 0);
  fs::remove_all(root);
  std::printf("mkdir on a volume %s ACLs: ok\n", flags & FILE_PERSISTENT_ACLS ? "with" : "without");
}

#include "../../host/octo_cache_file.h"
#include "../../host/octo_library.h"
#include <cassert>
#include <fstream>

int main(int argc, char **argv) {
  assert(argc == 2);
  namespace fs = std::filesystem;
  fs::create_directories(fs::u8path(argv[1]));
  const auto data = fs::canonical(fs::u8path(argv[1]));
  const auto assets = data / "library", revision = assets / "assets/revisions/0";
  const auto octo = data / "storage/files/octo";
  const auto original = revision / "resources/media.bin";
  const std::string id = "523031", digest = "5d41402abc4b2a76b9719d911017c592"; // hello
  const auto dest = octo / "v1/301/1" / id / digest, scratch = octo / "d" / id;
  fs::create_directories(original.parent_path());
  fs::create_directories(dest.parent_path());
  std::ofstream(data / "octo-library-v1.tsv", std::ios::binary)
      << std::string(64, 'a') << '\n' << id << '\t' << digest << "\tbase\tresources/media.bin\n";
  assert(_wputenv_s(L"REINCOMP_PLAYER_DATA", data.c_str()) == 0);
  assert(_wputenv_s(L"REINCOMP_OCTO_LIBRARY", assets.c_str()) == 0);
  bunker::windows::OctoLibrary library;

  std::ofstream(data / "octo-library-link.tmp") << "interrupted";
  std::ofstream(original) << "wrong";
  std::ofstream(dest) << "hello";
  library.shareDownload(scratch, dest);
  assert(!fs::equivalent(original, dest));
  assert(!fs::exists(data / "octo-library-link.tmp"));
  std::ofstream(original) << "hello";
  std::ofstream(dest) << "local";
  library.shareDownload(scratch, dest);
  assert(!fs::equivalent(original, dest));
  std::ofstream(dest) << "hello";
  auto attributes = GetFileAttributesW(original.c_str());
  assert(SetFileAttributesW(original.c_str(), attributes | FILE_ATTRIBUTE_READONLY));
  library.shareDownload(scratch, dest);
  assert(!fs::equivalent(original, dest));
  assert(SetFileAttributesW(original.c_str(), attributes));
  library.shareDownload(data / "unrelated", dest);
  assert(!fs::equivalent(original, dest));
  library.shareDownload(scratch, dest);
  assert(fs::equivalent(original, dest));
  int fd = bunker::windows::OpenGuestFile(dest, _O_WRONLY | _O_TRUNC, _S_IREAD | _S_IWRITE);
  assert(fd >= 0 && _write(fd, "guest", 5) == 5 && _close(fd) == 0);
  assert(!fs::equivalent(original, dest));
  std::string bytes;
  std::ifstream(original) >> bytes;
  assert(bytes == "hello");

  // A previous import's index stays private to the helper until revalidated.
  bunker::windows::OctoLibrary starting;
  std::ofstream(dest) << "hello";
  auto checking = data / "octo-library-v1.tsv.checking";
  std::ofstream(checking) << "";
  starting.shareDownload(scratch, dest);
  assert(!fs::equivalent(original, dest));
  fs::remove(checking);
  Sleep(1050);
  starting.shareDownload(scratch, dest);
  assert(fs::equivalent(original, dest));
}

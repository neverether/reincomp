#include "../octo-login-prewarm.h"
#include <cassert>
#include <fstream>
#include <iterator>

int main() {
    namespace warm = octo_login_prewarm;
    namespace fs = std::filesystem;
    const std::string id(32,'a'), bundle = std::string(64,'b') + "-00000000.winbundle";
    warm::Entry entry{"41303031387430",id,bundle};
    assert(entry.valid());
    for (auto bad : {"..","413/30","41g0","ABC","41:0"}) {
        auto copy = entry; copy.directory = bad; assert(!copy.valid());
    }
    auto copy = entry;
    copy.digest.back() = '/'; assert(!copy.valid());
    copy = entry; copy.bundle.back() = '\\'; assert(!copy.valid());

    auto dir = fs::current_path() / (L"octo-login-test-" + std::to_wstring(GetCurrentProcessId()) +
                                     L"-" + std::to_wstring(GetTickCount64()));
    assert(fs::create_directory(dir));
    auto session = std::make_shared<warm::Session>(dir);
    auto raw = dir / "storage/files/octo/v1/301/0" / entry.directory / id;
    auto converted = dir / texture_cache::windowsDirectory() / bundle;
    warm::current = session;
    session->enabled = session->titleTapped = true;
    warm::capturing = true;
    warm::observe(raw,converted);
    warm::observe(raw,converted);
    warm::observe(raw,dir/"unrelated");
    assert(session->observed == std::vector<std::string>{entry.line()});
    warm::capturing = false;
    warm::current.reset();
    warm::save(*session);
    {
        std::ifstream hints(dir/warm::hintFile,std::ios::binary);
        std::string contents((std::istreambuf_iterator<char>(hints)),{});
        assert(contents == entry.line() + "\n");
    }
    warm::Session newer(dir);
    entry.digest = std::string(32,'c');
    newer.observed.push_back(entry.line());
    warm::save(newer);
    warm::save(*session);
    {
        std::ifstream hints(dir/warm::hintFile,std::ios::binary);
        std::string contents((std::istreambuf_iterator<char>(hints)),{});
        assert(contents == entry.line() + "\n");
    }

    warm::Handle root{CreateFileW(dir.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                                  nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr)};
    wchar_t resolved[1024];
    auto n=GetFinalPathNameByHandleW(root.value,resolved,1024,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    assert(n && n<1024);
    auto file=fs::path(resolved)/L"payload";
    std::array<char,warm::readBytes> bytes{};
    assert(warm::readPrefix(file,bytes)==0);
    { std::ofstream out(file,std::ios::binary); out << std::string(warm::readBytes+256,'x'); }
    assert(warm::readPrefix(file,bytes)==warm::readBytes && bytes.back()=='x');
    {
        warm::Handle locked{CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr)};
        assert(locked.value!=INVALID_HANDLE_VALUE && warm::readPrefix(file,bytes)==0);
    }
    { std::ofstream out(file,std::ios::binary); out << 'y'; }
    assert(warm::readPrefix(file,bytes)==1 && bytes.front()=='y');
    auto linked=fs::path(resolved)/L"linked-payload";
    fs::create_hard_link(file,linked);
    assert(warm::readPrefix(linked,bytes)==1 && bytes.front()=='y');
    auto symlink=fs::path(resolved)/L"redirected-payload";
    if (CreateSymbolicLinkW(symlink.c_str(),file.c_str(),SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)) {
        assert(warm::readPrefix(symlink,bytes)==0);
        assert(fs::remove(symlink));
    }
    assert(fs::remove(linked));
    assert(fs::remove(file));
    assert(fs::remove(dir/warm::hintFile));
    assert(fs::remove(dir));
}

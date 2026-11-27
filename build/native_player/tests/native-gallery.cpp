// MinGW g++ -std=c++17 -O2 -static -DADDRESS_SIZE_BITS=64 -Ithird_party/remill-include
// Run the executable with a fresh temporary directory as its sole argument.
#include "../../../host/jni_host.h"
#include <windows.h>
#include <atomic>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <future>
#include "../native-gallery.h"

static unsigned mobileRequests;
extern "C" Memory *sub_853e2f88(State &,addr_t,Memory *memory) {
    ++mobileRequests;
    return memory;
}

int main(int argc,char **argv) {
    namespace fs=std::filesystem;
    assert(argc==2);
    const auto root=fs::absolute(argv[1]);
    assert(fs::create_directory(root));
    const auto staged=root/"files"/"NGallery";
    fs::create_directories(staged);
    const auto pictures=root/"Pictures";
    const auto guest=L"/data/user/0/bunker/files/NGallery/Take1.png";
    const auto source=staged/"Take1.png";
    const std::string bytes("test\0photo",10);
    std::ofstream(source,std::ios::binary).write(bytes.data(),bytes.size());

    auto save=[&]{return native_gallery::saveImage(root,pictures,guest,L"Viewer");};
    auto first=std::async(std::launch::async,save);
    auto second=save();
    auto other=first.get();
    assert(!second.empty() && !other.empty() && second!=other);
    for(const auto &path:{second,other,source}){
        std::ifstream in(path,std::ios::binary);
        assert(std::string(std::istreambuf_iterator<char>(in),{})==bytes);
    }
    assert(native_gallery::saveImage(root,pictures,guest,L"..").empty());
    for(auto name:{L"../../Take1.png",L"CON.png",L"missing.png",L"Take1.exe"}){
        auto path=std::wstring(L"/data/user/0/bunker/files/NGallery/")+name;
        assert(native_gallery::saveImage(root,pictures,path,L"Viewer").empty());
    }
    assert(std::distance(fs::directory_iterator(pictures/"Viewer"),fs::directory_iterator{})==2);
    State state{};
    state.gpr.x30.qword=0x853e3650;
    state.gpr.x0.qword=1;
    native_gallery::requestPermission(state,0x853e2f88,nullptr);
    assert(!mobileRequests && state.gpr.x0.qword==1 && state.gpr.pc.qword==state.gpr.x30.qword);
    state.gpr.x0.qword=0;
    native_gallery::requestPermission(state,0x853e2f88,nullptr);
    assert(mobileRequests==1);
}

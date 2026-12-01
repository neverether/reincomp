#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string_view>
#include <thread>
#include <unistd.h>

void applyLinuxDisplay();

namespace {
float elapsed=1.f/30, physics=1.f/30;
int target=30;
}

extern "C" void *il2cpp_resolve_icall(const char *name) {
    const std::string_view key=name;
    if (key=="UnityEngine.Application::get_targetFrameRate") return reinterpret_cast<void *>(+[]{return target;});
    if (key=="UnityEngine.Application::set_targetFrameRate") return reinterpret_cast<void *>(+[](int hz){target=hz;});
    if (key=="UnityEngine.Time::get_unscaledDeltaTime") return reinterpret_cast<void *>(+[]{return elapsed;});
    if (key=="UnityEngine.Time::get_fixedDeltaTime") return reinterpret_cast<void *>(+[]{return physics;});
    if (key=="UnityEngine.Time::set_fixedDeltaTime") return reinterpret_cast<void *>(+[](float step){physics=step;});
    return nullptr;
}

int main() {
    char path[]="/tmp/reincomp-field-timing-XXXXXX";
    int fd=mkstemp(path);
    assert(fd>=0);
    close(fd);
    setenv("REINCOMP_DISPLAY_FILE",path,1);
    std::ofstream(path) << "mode=windowed\nfps=120\n";

    auto walk=[](int frames,int fps) {
        elapsed=1.f/fps;
        float distance=0;
        for (int frame=0;frame<frames;++frame) {
            applyLinuxDisplay();
            distance+=physics;
        }
        return distance;
    };
    // A one-second walk at a steady 120 FPS and another with missed frames.
    assert(std::abs(walk(120,120)-1.f)<0.00001f && target==120);
    float distance=walk(60,120);
    distance+=walk(30,60);
    assert(std::abs(distance-1.f)<0.00001f);

    std::this_thread::sleep_for(std::chrono::milliseconds(510));
    std::ofstream(path) << "mode=windowed\nfps=30\n";
    assert(std::abs(walk(30,30)-1.f)<0.00001f && target==30 && physics==1.f/30);
    std::remove(path);
}

// Issue 23: the return to the title. Restarter's direct jump to AdjustUtility.Initialize
// is answered as the absent SDK (it returns to the coroutine, which then unloads the
// transition scene); every other reference runs the original.
//   tests/run.sh BUNKER    (Linux; links ../restart_scene.cpp against this stand-in)
#include <cfenv>
#include "runtime.h"
#include <cstdio>
#include <cstdlib>

static int originals;
extern "C" Memory *__real_sub_836175ec(State &s,addr_t,Memory *memory) {
    ++originals;
    s.gpr.pc.qword=0x1111;
    return memory;
}
extern "C" Memory *__wrap_sub_836175ec(State &,addr_t,Memory *);

static void check(bool ok,const char *what) {
    if (!ok) { std::printf("FAIL %s\n",what); std::exit(1); }
    std::printf("PASS %s\n",what);
}

int main() {
    static State s{};
    Memory *token=reinterpret_cast<Memory *>(0x1234);
    s.gpr.x30.qword=0x8279ac04;
    s.gpr.pc.qword=0x836175ec;
    check(__wrap_sub_836175ec(s,0x836175ec,token)==token && originals==0 && s.gpr.pc.qword==0x8279ac04,
          "restart: the jump from Restarter returns to the coroutine without running the Android SDK code");
    s.gpr.x30.qword=0x82e5bd00;
    check(__wrap_sub_836175ec(s,0x836175ec,token)==token && originals==1 && s.gpr.pc.qword==0x1111,
          "restart: any other reference runs the original entry");
}

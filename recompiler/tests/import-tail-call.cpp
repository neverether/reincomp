// Link with runtime/runtime.cpp. A native Unity binding raises while a guest
// caller is live, including when the binding belongs to a nested Runtime::Run.
#include "../../runtime/runtime.h"
#include <cassert>

int main() {
    recomp::Runtime runtime;
    constexpr addr_t nativeBinding = 0x1000, guestRaise = 0x2000, outerBinding = 0x3000;
    constexpr addr_t exception = 0x4560;
    bool unwound = false;
    runtime.AddImport(nativeBinding, [&](State &) {
        struct Scope {
            bool &unwound;
            ~Scope() { unwound = true; }
        } scope{unwound};
        recomp::TailCallFromHostImport(guestRaise, exception);
    });
    runtime.AddImport(guestRaise, [&](State &state) {
        assert(unwound);
        assert(state.gpr.x0.qword == exception);
        assert(state.gpr.x30.qword == 0x4010 && state.gpr.sp.qword == 0x7000);
        assert(state.gpr.x19.qword == 37);
        state.gpr.x0.qword = 42;
    });
    runtime.AddImport(outerBinding, [&](State &) {
        State inner{};
        inner.gpr.x30.qword = 0x4010;
        inner.gpr.sp.qword = 0x7000;
        inner.gpr.x19.qword = 37;
        runtime.Run(inner, nativeBinding);
        assert(inner.gpr.pc.qword == 0x4010 && inner.gpr.x0.qword == 42);
    });
    State outer{};
    outer.gpr.x0.qword = 7;
    outer.gpr.x30.qword = 0x5010;
    outer.gpr.sp.qword = 0x8000;
    runtime.Run(outer, outerBinding);
    assert(unwound && outer.gpr.pc.qword == 0x5010);
    assert(outer.gpr.sp.qword == 0x8000 && outer.gpr.x0.qword == 7);
}

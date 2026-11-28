// Build with MinGW and the same State headers as EngineCalls.dll. Run with
// the paths to UnityPlayer.dll and EngineCalls.dll, respectively.
#include "remill/Arch/AArch64/Runtime/State.h"
#include <windows.h>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>

using Call = void (*)(State &, void *);
using Bind = Call (*)(const char *, void *);

static void mousePosition(float *out) {
    out[0] = 900.f;
    out[1] = 100.f;
    out[2] = 1.f;
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    auto player = LoadLibraryExA(argv[1], nullptr, DONT_RESOLVE_DLL_REFERENCES);
    auto engine = LoadLibraryA(argv[2]);
    assert(player && engine);
    SetEnvironmentVariableW(L"REINCOMP_NATIVE_CHECKPOINT", L"1");
    auto bind = reinterpret_cast<Bind>(GetProcAddress(engine, "BindEngineCall"));
    assert(bind);
    auto method = bind("UnityEngine.Input::get_mousePosition_Injected",
        reinterpret_cast<void *>(reinterpret_cast<uintptr_t>(player) + 0x36c220));
    assert(method);

    alignas(16) std::array<uint8_t, 0x70> stack{};
    alignas(8) std::array<uint8_t, 0xf0> event{};
    State state{};
    state.gpr.sp.qword = reinterpret_cast<uintptr_t>(stack.data());
    state.gpr.x0.qword = state.gpr.sp.qword;
    auto check = [&](uintptr_t getter, uintptr_t caller, uintptr_t handler,
                     uintptr_t eventAddress, float x, float y, float z) {
        state.gpr.x30.qword = getter;
        std::memcpy(stack.data()+0x28, &caller, sizeof(caller));
        std::memcpy(stack.data()+0x50, &eventAddress, sizeof(eventAddress));
        std::memcpy(stack.data()+0x68, &handler, sizeof(handler));
        method(state, reinterpret_cast<void *>(mousePosition));
        float actual[3];
        std::memcpy(actual, stack.data(), sizeof(actual));
        assert(actual[0]==x && actual[1]==y && actual[2]==z);
    };
    const uintptr_t pointer = reinterpret_cast<uintptr_t>(event.data());
    constexpr uintptr_t getter=0x853f652c, homing=0x82d758d8;
    constexpr uintptr_t down=0x82d75fdc, drag=0x82d75de0;
    for (auto handler : {down, drag}) {
        float position[2] = {handler==down ? 498.f : 605.f, 493.f};
        std::memcpy(event.data()+0xe8, position, sizeof(position));
        check(getter, homing, handler, pointer, position[0], position[1], 0.f);
    }
    check(getter, homing, down, 0, 900.f, 100.f, 1.f);
    check(getter, homing, 0, 1, 900.f, 100.f, 1.f);
    check(getter, 0, drag, 1, 900.f, 100.f, 1.f);
    check(0, homing, drag, 1, 900.f, 100.f, 1.f);
    float separate[3]{};
    state.gpr.x30.qword = getter;
    state.gpr.x0.qword = reinterpret_cast<uintptr_t>(separate);
    method(state, reinterpret_cast<void *>(mousePosition));
    assert(separate[0]==900.f && separate[1]==100.f && separate[2]==1.f);
}

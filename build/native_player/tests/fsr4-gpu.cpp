// FSR 4 is offered only on the GPUs AMD names for it (fsr31-gpu.h).
#include "../fsr31-gpu.h"

#include <cstdio>

int main() {
    struct Case { unsigned vendor; const char *name; bool fsr4; } cases[] = {
        {0x1002, "AMD Radeon RX 9070 XT", true},
        {0x1002, "AMD Radeon RX 7600", true},
        {0x1002, "AMD Radeon RX 7900 XTX", true},
        {0x1002, "AMD Radeon RX 7600S", true},
        {0x1002, "AMD Radeon PRO W7900", true},
        {0x1002, "AMD Radeon AI PRO R9700", true},
        {0x1002, "AMD Radeon RX 6600", false},
        {0x1002, "AMD Radeon RX 6900 XT", false},
        {0x1002, "AMD Radeon RX 580 Series", false},
        {0x1002, "AMD Radeon 780M Graphics", false},
        {0x1002, "AMD Radeon(TM) Graphics", false},
        {0x10de, "NVIDIA GeForce RTX 4090", false},
        {0x8086, "Intel(R) Arc(TM) A770 Graphics", false},
    };
    int failed = 0;
    for (const auto& c : cases)
        if (fsr31::fsr4Hardware(c.vendor, c.name) != c.fsr4) {
            std::printf("FAIL %s: expected %s\n", c.name, c.fsr4 ? "FSR 4" : "FSR 3");
            ++failed;
        }
    if (!failed) std::printf("fsr4-gpu: %zu cases pass\n", sizeof(cases) / sizeof(cases[0]));
    return failed != 0;
}

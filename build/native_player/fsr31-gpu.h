#pragma once
// Which GPUs may run AMD FSR 4. AMD's FidelityFX Vulkan loader lists 4.x on
// GPUs that cannot run it (an RX 6600 offered 4.1.2, and creating it crashed
// the game), so the choice is checked against AMD's stated requirement: an
// AMD 7000 series discrete GPU or a 9000 series GPU or later.
#include <cstdint>
#include <regex>
#include <string>

namespace fsr31 {
inline bool fsr4Hardware(uint32_t vendor, const std::string& name) {
    if (vendor != 0x1002) return false;  // AMD
    static const std::regex series(R"((?:\bRX|\bPRO W|\bAI PRO R)\s*(?:7|9)\d{3})", std::regex::icase);
    return std::regex_search(name, series);
}
}

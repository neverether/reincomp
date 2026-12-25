#pragma once
// Display's upscaling settings as they are now.
//
// They start as the launcher's environment gives them and change when the
// Display page is saved while the game runs (FsrConfigure, sent by the Windows
// player; fsr31-camera.cpp takes them between two cameras). Portable and free
// of engine calls, for its test (tests/fsr31-live.cpp).
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace fsr31::live {
enum Mode { None, Fsr3, Fsr4, Dlss };

struct Config {
    int mode = Fsr3;
    unsigned quality = 1;    // 0 Native AA to 4 Ultra Performance
    unsigned sharpness = 20; // percent
    int supersample = 0;     // 150 or 200 percent of the window, without an upscaler; 0 for off

    bool valid() const {
        return mode >= None && mode <= Dlss && quality <= 4 && sharpness <= 100 &&
               (supersample == 0 || supersample == 150 || supersample == 200);
    }
    // Bits 0-1 mode, 2-4 quality, 5-11 sharpness, 12-13 supersampling (0, 150, 200).
    uint32_t pack() const {
        return uint32_t(mode) | quality << 2 | sharpness << 5 | uint32_t(supersample == 150 ? 1 : supersample == 200 ? 2 : 0) << 12;
    }
    static bool read(uint64_t word, Config &out) {
        if (word >> 14) return false;
        Config c;
        c.mode = int(word & 3);
        c.quality = unsigned(word >> 2 & 7);
        c.sharpness = unsigned(word >> 5 & 127);
        const unsigned scale = unsigned(word >> 12 & 3);
        c.supersample = scale == 1 ? 150 : scale == 2 ? 200 : 0;
        if (scale == 3 || !c.valid()) return false;
        out = c;
        return true;
    }
    // What is drawn changes in kind: another upscaler, none, or supersampling
    // on or off. The pass is then made anew and an earlier failure forgotten.
    bool rebuilds(const Config &next) const { return mode != next.mode || supersample != next.supersample; }
};

inline unsigned number(const char *value, unsigned fallback, unsigned limit) {
    if (!value || !*value) return fallback;
    char *end = nullptr;
    const long parsed = std::strtol(value, &end, 10);
    return *end || parsed < 0 || parsed > long(limit) ? fallback : unsigned(parsed);
}
// The start. No upscaler named is FSR 3.1, as before; the launcher names "off".
inline Config started(const char *upscaler, const char *quality, const char *sharpness, const char *supersample) {
    Config c;
    if (upscaler) {
        c.mode = !*upscaler || !std::strcmp(upscaler, "off") ? None : !std::strcmp(upscaler, "fsr4") ? Fsr4 :
                 !std::strcmp(upscaler, "dlss") ? Dlss : Fsr3;
    }
    c.quality = number(quality, 1, 4);
    c.sharpness = number(sharpness, 20, 100);
    const unsigned scale = number(supersample, 0, 200);
    c.supersample = scale == 150 || scale == 200 ? int(scale) : 0;
    return c;
}

// The settings wanted, with a count that goes up with each change.
struct Wanted {
    std::atomic<uint64_t> value;
    explicit Wanted(Config first) : value(uint64_t(1) << 32 | first.pack()) {}
    bool set(uint64_t word) {
        Config next;
        if (!Config::read(word, next)) return false;
        uint64_t now = value.load(std::memory_order_relaxed);
        while (uint32_t(now) != next.pack() &&
               !value.compare_exchange_weak(now, ((now >> 32) + 1) << 32 | next.pack(), std::memory_order_relaxed)) {}
        return true;
    }
    uint32_t count() const { return uint32_t(value.load(std::memory_order_relaxed) >> 32); }
    Config config() const {
        Config c;
        Config::read(uint32_t(value.load(std::memory_order_relaxed)), c);
        return c;
    }
};
}

#pragma once
// The Display settings that a save changes in the running Windows player.
//
// The launcher starts the player with them in its environment and sends them
// again, packed into one window message (player-window.h), on every save of
// the Display page. The frame, the frame rate hooks and the HDR output read
// the current ones, so a save needs no restart of the game. Portable and free
// of Windows calls, for its test (tests/live-display.cpp).
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace live_display {
struct Settings {
    int fps = 165;         // the frame limit, 1 to 1000; 0 keeps the game's own rate
    int effectsOff = 0;    // shadows 1, reflections 2, bloom 4 (Bunker's render_effects.h)
    int textureSkip = -1;  // texture sizes left out, 0 to 2; -1 as the game started
    bool idle = false;     // slower frames while nothing moves
    bool vsync = false;    // every frame waits for the screen
    bool hdr = false;      // HDR output is shown

    bool valid() const {
        return fps >= 0 && fps <= 1000 && effectsOff >= 0 && effectsOff < 8 && textureSkip >= -1 && textureSkip <= 2;
    }
    // Bits 0-9 fps, 10-12 effects, 13 idle, 14 V-Sync, 15 HDR, 16-17 textures + 1.
    uint32_t pack() const {
        return uint32_t(fps) | uint32_t(effectsOff) << 10 | uint32_t(idle) << 13 | uint32_t(vsync) << 14 |
               uint32_t(hdr) << 15 | uint32_t(textureSkip + 1) << 16;
    }
    static Settings unpack(uint32_t word) {
        Settings s;
        s.fps = int(word & 1023);
        s.effectsOff = int(word >> 10 & 7);
        s.idle = word >> 13 & 1;
        s.vsync = word >> 14 & 1;
        s.hdr = word >> 15 & 1;
        s.textureSkip = int(word >> 16 & 3) - 1;
        return s;
    }
    // A message's word, or false for one this player does not know.
    static bool read(uint64_t word, Settings &out) {
        if (word >> 18) return false;
        const Settings s = unpack(uint32_t(word));
        if (!s.valid() || s.textureSkip < 0) return false;
        out = s;
        return true;
    }
};

// The settings of the start, from the launcher's environment values.
inline Settings started(const char *fps, const char *effects, const char *idle, const char *vsync, const char *hdr) {
    Settings s;
    if (fps) {
        const int value = std::atoi(fps);
        s.fps = !std::strcmp(fps, "game") ? 0 : value < 1 ? 1 : value > 1000 ? 1000 : value;
    }
    const int mask = effects ? std::atoi(effects) : 0;
    s.effectsOff = mask > 0 && mask < 8 ? mask : 0;
    s.idle = idle != nullptr;
    s.vsync = vsync && !std::strcmp(vsync, "1");
    s.hdr = hdr != nullptr;
    return s;
}

inline std::atomic<uint32_t> &word() {
    static std::atomic<uint32_t> value{started(std::getenv("REINCOMP_TARGET_FPS"), std::getenv("REINCOMP_BUNKER_EFFECTS_OFF"),
                                               std::getenv("REINCOMP_BUNKER_IDLE"), std::getenv("REINCOMP_VSYNC"),
                                               std::getenv("REINCOMP_HDR")).pack()};
    return value;
}
inline Settings current() { return Settings::unpack(word().load(std::memory_order_relaxed)); }
inline bool change(uint64_t message) {
    Settings next;
    if (!Settings::read(message, next)) return false;
    word().store(next.pack(), std::memory_order_relaxed);
    return true;
}

// The render-thread pacer (native-pacing.h) carries limits just above 120.
// With V-Sync on, the screen paces the frames and a second clock would only get in its way.
inline int pacedRate(const Settings &live) { return !live.vsync && live.fps > 120 && live.fps <= 165 ? live.fps : 0; }
}

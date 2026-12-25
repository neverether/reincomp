// The settings a Display save changes in the running player (live-display.h).
#include "../live-display.h"

#include <cstdio>
#include <initializer_list>

static int failures;
static void check(bool ok, const char *what) {
  if (!ok) {
    std::printf("FAIL %s\n", what);
    ++failures;
  }
}

int main() {
  using live_display::Settings;
  using live_display::started;

  // The start: what the launcher put in the environment.
  Settings s = started("1000", "5", "1", "1", "400,160");
  check(s.fps == 1000 && s.effectsOff == 5 && s.idle && s.vsync && s.hdr && s.textureSkip == -1, "the start's settings are read");
  s = started(nullptr, nullptr, nullptr, nullptr, nullptr);
  check(s.fps == 165 && !s.effectsOff && !s.idle && !s.vsync && !s.hdr, "nothing given: 165 fps, all else off");
  check(started("game", nullptr, nullptr, "0", nullptr).fps == 0 && !started("game", nullptr, nullptr, "0", nullptr).vsync, "the game's own rate, V-Sync 0");
  check(started("5000", "9", nullptr, nullptr, nullptr).fps == 1000 && started("0", "9", nullptr, nullptr, nullptr).fps == 1, "the limit stays in 1 to 1000");
  check(started("60", "9", nullptr, nullptr, nullptr).effectsOff == 0 && started("60", "-1", nullptr, nullptr, nullptr).effectsOff == 0, "unknown effects are none");

  // Every value survives the message.
  for (int fps : {0, 1, 30, 144, 165, 1000})
    for (int effects = 0; effects < 8; ++effects)
      for (int textures = 0; textures <= 2; ++textures)
        for (int flags = 0; flags < 8; ++flags) {
          Settings in;
          in.fps = fps, in.effectsOff = effects, in.textureSkip = textures;
          in.idle = flags & 1, in.vsync = flags & 2, in.hdr = flags & 4;
          Settings out;
          const bool ok = Settings::read(in.pack(), out);
          check(ok && out.fps == fps && out.effectsOff == effects && out.textureSkip == textures && out.idle == in.idle &&
                    out.vsync == in.vsync && out.hdr == in.hdr, "a message gives back what was packed");
        }

  // What a player must refuse: a limit above 1000, no texture choice, unknown bits.
  Settings out, wrong;
  wrong.fps = 1001, wrong.textureSkip = 0;
  check(!Settings::read(wrong.pack(), out), "a limit above 1000 is refused");
  wrong = {};
  check(!Settings::read(wrong.pack(), out), "a message always says the textures");
  wrong.textureSkip = 2;
  check(Settings::read(wrong.pack(), out) && !Settings::read(uint64_t(wrong.pack()) | 1u << 18, out) &&
            !Settings::read(uint64_t(wrong.pack()) | uint64_t(1) << 40, out), "unknown bits are refused");

  // A change replaces the current settings; a refused one leaves them.
  Settings next;
  next.fps = 60, next.textureSkip = 1, next.vsync = true;
  check(live_display::change(next.pack()) && live_display::current().fps == 60 && live_display::current().vsync &&
            live_display::current().textureSkip == 1, "a change is the current setting");
  check(!live_display::change(uint64_t(1) << 20) && live_display::current().fps == 60, "a refused change leaves the settings");

  const auto paced = [](int fps, bool vsync) {
    Settings live;
    live.fps = fps, live.vsync = vsync;
    return live_display::pacedRate(live);
  };
  check(!paced(120, false) && paced(121, false) == 121 && paced(165, false) == 165 && !paced(166, false) && !paced(1000, false),
        "the pacer carries 121 to 165");
  check(!paced(144, true), "V-Sync paces the frames itself");

  if (!failures) std::printf("live display: all checks passed\n");
  return failures != 0;
}

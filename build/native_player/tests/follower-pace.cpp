// The characters that follow the player at every frame rate
// (host/follower_pace.h): the stuck check as a speed, and the Carrier's record.
#include "../../../host/follower_pace.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>

using bunker::windows::frame_rate::CarrierPace;
using bunker::windows::frame_rate::StuckDistance;

static int failures = 0;
static void check(bool ok, const char *what) {
  if (!ok) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
  }
}

int main() {
  const float game = 0.05f * 0.05f;  // the game's own distance, squared as it keeps it: 1.5 m/s at 30 fps
  for (float fps : {30.f, 60.f, 120.f, 165.f, 240.f, 700.f, 1000.f}) {
    // What a follower moves in one frame, against the scaled distance.
    auto moving = [&](float speed) { return speed / fps * (speed / fps) >= StuckDistance(game, 1 / fps); };
    check(moving(1.6f) && moving(3.f) && moving(6.f), "walking and running count as moving");
    check(!moving(1.4f) && !moving(0.2f) && !moving(0), "under 1.5 m/s counts as not moving");

    // The Carrier's record of twenty entries has to span over 0.1 s.
    CarrierPace record;
    float span[20] = {};
    int at = 0;
    for (int frame = 0; frame < int(fps) * 2; ++frame) {
      const float all = record.Tick(2, 1 / fps);
      if (all >= 0) span[at++ % 20] = all;
    }
    float total = 0;
    for (float entry : span) total += entry;
    check(total > 0.1f, "twenty entries span over 0.1 s");
    check(std::abs(total - 20 / std::fmin(fps, 60.f)) < 0.05f, "and as long as at 60 fps");
  }
  check(StuckDistance(game, 1 / 30.f) == game && StuckDistance(game, 0.5f) == game, "a frame of 1/30 s or longer keeps the distance");
  check(StuckDistance(game, 0) == game && StuckDistance(game, -1) == game, "no time keeps the distance");
  {
    // Gathered time is handed over whole, records are kept apart, and a
    // record's first update is an entry with its own time.
    CarrierPace pace;
    check(pace.Tick(1, 0.004f) == 0.004f, "first update is an entry");
    check(pace.Tick(2, 0.004f) == 0.004f, "a second record too");
    float all = -1;
    int frames = 0;
    while (all < 0 && frames < 100) all = pace.Tick(1, 0.004f), ++frames;
    check(frames == 5 && std::abs(all - 0.02f) < 1e-5f, "five 4 ms frames make one entry of 20 ms");
    check(pace.Tick(2, 0.004f) < 0, "the other record still waits");
    for (uint64_t record = 3; record < 12; ++record) pace.Tick(record, 0.004f);
    check(pace.Tick(1, 0.004f) == 0.004f, "a forgotten record starts again");
  }
  if (!failures) std::puts("follower pace: all checks passed");
  return failures != 0;
}

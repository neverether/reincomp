#pragma once
// The characters that follow the player (Mama, the Carrier) above the game's
// 30 frames a second (game_frame_rate.h FollowerCheck, CarrierRemember). They
// judge their movement frame by frame:
//
// - A follower that moved less than 5 cm since the last frame counts as not
//   moving, and after a while as stuck. At 30 fps that is 1.5 m/s; at 160 it
//   is a full run, so at high rates she kept giving up and fell behind. The
//   distance is scaled to the frame's length: the same speed at every rate.
//   The game keeps it squared (0.0025, against the move's squared length), so
//   the scale is squared too.
// - The Carrier knows a turn from a record of the last twenty frames, and only
//   when they span over 0.1 s. Above 200 fps they never do, so it kept its old
//   direction until it was too far away and the game put it back. The record
//   takes an entry per 1/60 s instead, holding all the time that went by.
// Portable and free of guest calls, for its test (tests/follower-pace.cpp).
#include <cstdint>

namespace bunker::windows::frame_rate {

// The squared distance that stands for the same speed in a frame of elapsed
// seconds as the game's own does in 1/30 s. Frames that long or longer keep it.
inline float StuckDistance(float squared, float elapsed) {
  const float scale = elapsed * 30;
  return elapsed > 0 && elapsed < 1 / 30.f ? squared * scale * scale : squared;
}

struct CarrierPace {
  static constexpr float kFrame = 1 / 60.f;
  struct Record {
    uint64_t record = 0;
    float waited = 0;
  };
  Record records[8];
  unsigned next = 0;

  // elapsed is the time the game passed to the update. Gives the time since
  // the last entry when one is due, and a negative number when it is not. A
  // record's first update is always an entry.
  float Tick(uint64_t record, float elapsed) {
    Record *known = nullptr;
    for (auto &candidate : records)
      if (candidate.record == record) known = &candidate;
    if (!known) {
      records[next] = {record, 0};
      next = (next + 1) % (sizeof(records) / sizeof(records[0]));
      return elapsed > 0 ? elapsed : 0;
    }
    if (elapsed > 0) known->waited += elapsed;
    if (known->waited + 1e-4f < kFrame) return -1;
    const float all = known->waited;
    known->waited = 0;
    return all;
  }
};

}  // namespace bunker::windows::frame_rate

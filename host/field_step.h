#pragma once
// The physics step that field characters move by (game_frame_rate.h
// FollowFrameTime). ActorController.FixedProcess moves a character by one
// step each tick, and near the frame time there is one tick per frame, so a
// step longer than the frames makes characters run fast and a shorter one
// makes them slow.
//
// The step is 1/rate for the smoothed frame rate rounded to 5 fps (30 up to
// the ceiling). It changes only once the rate has moved 10 fps or more for 30
// consecutive frames, so physics runs on a steady tick. Faster frames are the
// exception: after a load, alt-tab or the idle 30 fps, a step left at 1/30 s
// while frames run at 120 moved Levania four times too fast for about half a
// second until the average caught up. Three frames clearly shorter than the
// step now set it from those frames at once.
// Portable and free of guest calls, for its test (tests/field-step.cpp).
#include <algorithm>
#include <cmath>

namespace bunker::windows::frame_rate {

struct FieldStep {
  float smooth = 1 / 30.f, step = 1 / 30.f, pending = 0, fast_time = 0;
  int held = 0, fast = 0;

  static int RoundedRate(float frame_time, int ceiling) {
    const int rate = int(std::lround(1 / frame_time / 5)) * 5;
    return std::clamp(rate, 30, std::max(30, ceiling));
  }

  // frame_time is the frame's unscaled delta; ceiling the chosen frame rate
  // (at most 240). Returns true when the step changed.
  bool Next(float frame_time, int ceiling) {
    if (!(frame_time > 0)) frame_time = smooth;
    if (frame_time > 0.25f) frame_time = 0.25f;  // a load hitch must not swing the average
    smooth += (frame_time - smooth) * 0.05f;
    if (frame_time < step * 0.75f) {
      fast_time += frame_time;
      if (++fast >= 3) {
        const float recent = fast_time / fast;
        fast = 0, fast_time = 0, held = 0;
        smooth = recent;
        const float choice = 1.f / RoundedRate(recent, ceiling);
        if (choice < step) {
          step = choice;
          return true;
        }
      }
      return false;
    }
    fast = 0, fast_time = 0;
    const int rate = RoundedRate(smooth, ceiling);
    const int current = int(std::lround(1 / step));
    const float choice = std::abs(rate - current) >= 10 ? 1.f / rate : step;
    if (choice == step) {
      held = 0;
    } else if (held == 0 || std::abs(1 / choice - 1 / pending) >= 5) {
      pending = choice;
      held = 1;
    } else if (pending = choice, ++held >= 30) {
      step = choice;
      held = 0;
      return true;
    }
    return false;
  }
};

}  // namespace bunker::windows::frame_rate

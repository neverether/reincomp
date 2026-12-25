// The field physics step (host/field_step.h): frames that speed up get a
// matching step at once; frames that slow down keep the steady, held change.
#include "../../../host/field_step.h"

#include <cmath>
#include <cstdio>

using bunker::windows::frame_rate::FieldStep;

static int failures = 0;
static void check(bool ok, const char *what) {
  if (!ok) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
  }
}
static int rate(const FieldStep &f) { return int(std::lround(1 / f.step)); }

// Frames until the step reaches rate, or -1.
static int settle(FieldStep &f, float frame_time, int ceiling, int target, int limit = 600) {
  for (int i = 1; i <= limit; ++i) {
    f.Next(frame_time, ceiling);
    if (rate(f) == target) return i;
  }
  return -1;
}

int main() {
  {
    // Idle 30 fps (or a load) then back to 120: the step follows in three frames,
    // where it used to take about 60 frames at four times the walking speed.
    FieldStep f;
    for (int i = 0; i < 300; ++i) f.Next(1 / 30.f, 120);
    check(rate(f) == 30, "idle keeps 1/30");
    const int frames = settle(f, 1 / 120.f, 120, 120);
    check(frames == 3, "30 -> 120 follows in three frames");
  }
  {
    // Going slower keeps the held change: no step change for the first 30 frames.
    FieldStep f;
    settle(f, 1 / 120.f, 120, 120);
    for (int i = 0; i < 300; ++i) f.Next(1 / 120.f, 120);
    int frames = settle(f, 1 / 30.f, 120, 30);
    check(frames > 30, "120 -> 30 still waits for the held change");
  }
  {
    // One short frame among steady ones changes nothing.
    FieldStep f;
    for (int i = 0; i < 300; ++i) f.Next(1 / 60.f, 120);
    check(rate(f) == 60, "steady 60");
    f.Next(1 / 200.f, 120);
    f.Next(1 / 60.f, 120);
    f.Next(1 / 200.f, 120);
    check(rate(f) == 60, "isolated short frames are ignored");
  }
  {
    // Steady frames near the step do not wobble it.
    FieldStep f;
    settle(f, 1 / 120.f, 144, 120);
    bool changed = false;
    for (int i = 0; i < 600; ++i) changed |= f.Next(i % 2 ? 1 / 115.f : 1 / 125.f, 144);
    check(!changed, "jitter around 120 keeps the step");
  }
  {
    // The ceiling caps the fast path: 240 fps frames at a 144 cap give 1/144.
    FieldStep f;
    settle(f, 1 / 240.f, 144, 144);
    check(rate(f) == 144, "fast path respects the ceiling");
  }
  {
    // Unlimited (1000) at about 700 fps: characters move one step per frame, so
    // the step has to follow past 240, and stay within 2% of the frame time.
    FieldStep f;
    for (int i = 0; i < 300; ++i) f.Next(1 / 30.f, 1000);
    check(settle(f, 1 / 700.f, 1000, 700) == 3, "30 -> 700 follows in three frames");
    for (int i = 0; i < 2000; ++i) f.Next(i % 2 ? 1 / 680.f : 1 / 720.f, 1000);
    check(std::abs(rate(f) - 700) <= 14, "jitter around 700 stays within 2%");
    check(settle(f, 1 / 400.f, 1000, 400) > 30, "700 -> 400 waits for the held change");
  }
  {
    // A hitch (0.5 s load frame) neither speeds characters up nor swings the step.
    FieldStep f;
    settle(f, 1 / 120.f, 120, 120);
    f.Next(0.5f, 120);
    check(rate(f) == 120, "a single long frame keeps the step");
  }
  if (!failures) std::puts("field step: all checks passed");
  return failures != 0;
}

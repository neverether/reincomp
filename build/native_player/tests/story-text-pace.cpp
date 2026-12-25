// The pace of story text (host/story_text_pace.h): letters at least one frame
// of the pace apart at every higher frame rate, and nothing held otherwise.
#include "../../../host/story_text_pace.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>

using bunker::windows::frame_rate::StoryTextPace;

static int failures = 0;
static void check(bool ok, const char *what) {
  if (!ok) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
  }
}

// Letters shown in four seconds by MessageDarkText.Update: the clock takes
// every frame's time, and a letter appears once it reaches the wait. With no
// pace, as the game does it alone.
static int letters(float fps, float wait, int pace_rate, int *held = nullptr) {
  StoryTextPace pace{1.f / (pace_rate ? pace_rate : 30)};
  float clock = 0;
  int shown = 0;
  for (int frame = 0; frame < int(fps) * 4; ++frame) {
    clock += 1 / fps;
    if (pace_rate && pace.Hold(0x1000, 1 / fps)) {
      if (held) ++*held;
      continue;
    }
    if (clock + 1e-5f >= wait) {
      ++shown, clock = 0;
      pace.Shown(0x1000);
    }
  }
  return shown;
}

int main() {
  for (float fps : {60.f, 90.f, 120.f, 144.f, 165.f, 240.f, 500.f, 700.f, 1000.f}) {
    // English has no wait: a letter per update, 30 a second at most.
    check(std::abs(letters(fps, 0, 30) - 120) <= 2, "30 letters a second at the pace of 30");
    check(std::abs(letters(fps, 0, 60) - 240) <= 4, "60 letters a second at the pace of 60");
    // Japanese and Korean wait 0.08 s between letters, more than a frame of
    // the pace: every letter comes exactly when the game alone shows it.
    int held = 0;
    check(letters(fps, .08f, 30, &held) == letters(fps, .08f, 0), "a language's own wait is left alone");
    // A held update adds its time to the clock, so only frames that could not
    // have shown a letter are held.
    check(held <= int(fps / 30) * 4 * 13, "only the frames right after a letter are held");
  }
  check(letters(30, 0, 60) == 120 && letters(45, 0, 60) == 180 && letters(60, 0, 60) == 240, "up to 60 every frame shows a letter");
  check(letters(30, 0, 30) == 120, "at 30 the pace of 30 holds nothing");
  {
    // Texts are paced apart, and a text's first letter is not held back.
    StoryTextPace pace;
    check(!pace.Hold(1, 1 / 240.f) && !pace.Hold(2, 1 / 240.f), "first updates run");
    pace.Shown(1), pace.Shown(2);
    check(pace.Hold(1, 1 / 240.f) && pace.Hold(2, 1 / 240.f), "the next frame waits");
    // More texts than slots: the oldest is forgotten and starts again.
    for (uint64_t text = 3; text < 12; ++text) check(!pace.Hold(text, 1 / 240.f), "a new text runs");
    check(!pace.Hold(1, 1 / 240.f), "a forgotten text runs");
  }
  {
    // An update that shows no letter holds nothing afterwards.
    StoryTextPace pace;
    pace.Hold(1, 0), pace.Shown(1);
    int frames = 0;
    while (pace.Hold(1, 1 / 240.f)) ++frames;
    check(frames == 7, "a letter holds the frames within 1/30 s");
    check(!pace.Hold(1, 1 / 240.f) && !pace.Hold(1, 1 / 240.f), "updates without a letter keep running");
    // A long frame does not earn a burst of letters afterwards.
    pace.Hold(1, 0.5f), pace.Shown(1);
    check(pace.Hold(1, 1 / 240.f), "no backlog after a hitch");
  }
  if (!failures) std::puts("story text pace: all checks passed");
  return failures != 0;
}

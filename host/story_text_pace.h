#pragma once
// The pace of story text at high frame rates (game_frame_rate.h
// StoryTextUpdate). MessageDarkText.Update adds the frame's time to a clock
// and shows the next letter once the clock reaches the language's wait. The
// English wait is zero, so a letter appears every frame, and the boxes that
// go on by themselves follow the letters: at 240 fps a page reads eight times
// as fast as at 30, the rate the game itself ran at.
//
// Two letters of a text are kept at least one frame of the pace apart (1/30 s,
// or 1/60 s, the most the phones ran at). An update that comes sooner
// after a letter is held; it only adds its time to the text's clock. Languages
// with a wait of their own (Japanese and Korean, 0.08 s) are never held, since
// their letters are further apart than that already.
// Portable and free of guest calls, for its test (tests/story-text-pace.cpp).
#include <cstdint>

namespace bunker::windows::frame_rate {

struct StoryTextPace {
  float frame = 1 / 30.f;  // the shortest time between two letters
  struct Text {
    uint64_t text = 0;
    float since = 0;  // time since its last letter, less what that letter used
  };
  Text texts[8];
  unsigned next = 0;

  Text &Find(uint64_t text) {
    for (auto &candidate : texts)
      if (candidate.text == text) return candidate;
    Text &added = texts[next];
    next = (next + 1) % (sizeof(texts) / sizeof(texts[0]));
    added = {text, frame};  // a text's first letter is never held back
    return added;
  }

  // elapsed is the frame's unscaled time. True when this update comes too
  // soon after the text's last letter.
  bool Hold(uint64_t text, float elapsed) {
    Text &known = Find(text);
    if (elapsed > 0) known.since += elapsed;
    return known.since + 1e-4f < frame;
  }

  // The update that just ran showed a letter. What is left over counts toward
  // the next letter, never toward two.
  void Shown(uint64_t text) {
    Text &known = Find(text);
    known.since = known.since < 2 * frame ? known.since - frame : 0;
    if (known.since < 0) known.since = 0;
  }
};

}  // namespace bunker::windows::frame_rate

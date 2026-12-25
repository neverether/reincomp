#pragma once
#include "../game/guest.h"
// Frame rates above the game's 30, ported from the Bunker Android app's
// display_patch.c (3.7.1 global; same RVAs, il2cpp loaded at 0x80000000).
// Lifted code cannot take byte patches, so each instruction patch there
// becomes guest data written each frame or a guest entry hook here:
//
// - Application.targetFrameRate: the game sets 30 (Generator.OnlyWhenStarting
//   and SetupRenderer); the host writes the chosen rate each frame instead
//   (game_bootstrap.cpp ApplyGameTargetFps).
// - Config.UnSavePowerTargetRenderFrameRate (30, Config..cctor 2C7AC80): the
//   performance presets draw every target/that frames through
//   OnDemandRendering.renderFrameInterval, so at 60 only every 2nd update was
//   drawn. The static is rewritten to the chosen rate once Config exists.
//   Low and power saving share a cached 10 Hz target. They draw every update too.
// - ActorController.FixedProcess (2D5F7A0, from ActorController.FixedUpdate)
//   moves characters on Unity's 1/30 s physics tick, so at higher rates they
//   moved on only some frames. display_patch.c sets the tick to each frame's
//   duration; here it is quantized (1/30 s down to one frame of the chosen
//   rate) with hysteresis instead (see FollowFrameTime). FixedUpdate
//   tail-branches to FixedProcess, so the probe is on FixedUpdate.
// - BattleUpdate.OnStateUpdate (2A6527C) tail-calls KernelBattle.Process
//   (37DC3D0) with (1.0, 0, null) for one 30 Hz battle step per frame; it now
//   runs only once 1/30 s of frame time has built up (display_patch.c
//   battle_step).
// - MessageDarkText.Update (30F1DF4) shows one story letter per frame; above
//   the game's own 30 two letters stay at least 1/30 s apart
//   (story_text_pace.h). BUNKER_STORY_TEXT_RATE=60 allows 60 a second.
// - The characters that follow the player call themselves stuck when they
//   moved under a set distance since the last frame (37FBFA0 through 37FB7C4,
//   and 35C1220); that distance is scaled to the frame's length, which makes
//   it the speed it stood for at 30 (follower_pace.h). The Carrier's
//   Recognizer.Update (37F95F4) records one entry per frame; it gets one per
//   1/60 s.
// The Windows player applies Bunker's summon-list snapping and campaign badge
// timing in its Unity adapters. Flying Mama uses a separate game loop.
// The Linux player keeps the rate it follows in Rate() and installs the last
// two through AddPaceOverrides; its Display edits apply while playing.
// Portable: no platform headers; guest calls go through the supplied caller.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>

#include "../runtime/runtime.h"
#include "field_step.h"
#include "follower_pace.h"
#include "story_text_pace.h"

extern "C" Memory *GAME_SUB(82a6527c)(State &, addr_t, Memory *);  // BattleUpdate.OnStateUpdate (lifted)
extern "C" Memory *GAME_SUB(830f1df4)(State &, addr_t, Memory *);  // MessageDarkText.Update (lifted)
extern "C" Memory *GAME_SUB(837fb7c4)(State &, addr_t, Memory *);  // MovementStrategyFollowingActorByAgent: its moving state (float)
extern "C" Memory *GAME_SUB(835c1220)(State &, addr_t, Memory *);  // MovementStrategyAttachingActorByAgent: "is it stuck" (float)
extern "C" Memory *GAME_SUB(837f95f4)(State &, addr_t, Memory *);  // MovementStrategyAttachingActorByAgent.Recognizer.Update(float)

namespace bunker::windows::frame_rate {

// Guest call with an optional float argument/result in s0.
using FloatCall = std::function<uint64_t(addr_t, const std::vector<addr_t> &, const float *, float *)>;
inline FloatCall &Call() { static FloatCall call; return call; }
inline int32_t &Rate() { static int32_t fps = 0; return fps; }

constexpr addr_t kTimeUnscaledDelta = GAME_PC(84d7ed90), kTimeFixedDelta = GAME_PC(84d7edc4),
                 kTimeSetFixedDelta = GAME_PC(84d7edf8), kTimeFrameCount = GAME_PC(84d7ef50);
// FixedUpdate tail-branches to FixedProcess (2D5F7A0); lifted tail branches skip
// probes, so the probe sits on FixedUpdate, which Unity reaches through dispatch.
// OnStateUpdate likewise tail-branches to KernelBattle.Process (37DC3D0), so
// the battle gate is a direct entry on OnStateUpdate (a virtual, dispatched).
constexpr addr_t kFixedUpdate = GAME_PC(82d62510), kBattleStateUpdate = GAME_PC(82a6527c);
// MessageDarkText: the letter it is at, its clock, "showing a message" and
// "paused" (30F1E34..30F1EAC, 30F1FC4..30F1FD0).
constexpr addr_t kStoryTextUpdate = GAME_PC(830f1df4), kTimeDelta = GAME_PC(84d7ecf4);
constexpr addr_t kStoryTextLetter = 0x28, kStoryTextClock = 0x2c, kStoryTextShowing = 0x30, kStoryTextPaused = 0x58;
// The followers' "has it moved" checks and the class statics holding the
// distance each compares with (37FC0A4..37FC0AC, 35C12F0..35C1320). The first
// check is reached by a tail branch, which hooks do not see, so its caller is
// hooked: it only chooses between that check and another state.
constexpr addr_t kFollowingCheck = GAME_PC(837fb7c4), kAttachingCheck = GAME_PC(835c1220),
                 kCarrierRemember = GAME_PC(837f95f4);
constexpr addr_t kFollowingLimits = GAME_PC(8732f2d8), kAttachingLimits = GAME_PC(87334828);
constexpr addr_t kFollowingDistance = 4, kAttachingDistance = 0x18;
// OnDemandRendering.set_renderFrameInterval stores its clamped argument at
// offset zero in the class statics (il2cpp 4A0A110..4A0A140).
constexpr addr_t kOnDemandClassSlot = GAME_PC(874062c0);
constexpr addr_t kConfigClassSlot = GAME_PC(87383410);  // Config's Il2CppClass* (Config..cctor's GOT load)
constexpr int kLow = 4, kMedium = 3;

// Once per host frame: Config's statics, once the class is initialised.
inline addr_t Statics(addr_t class_slot) {
  addr_t slot = 0, klass = 0, statics = 0;
  recomp::ReadGuestMemory(&slot, class_slot, 8);
  if (!slot) return 0;
  recomp::ReadGuestMemory(&klass, slot, 8);
  if (!klass) return 0;
  recomp::ReadGuestMemory(&statics, klass + 0xb8, 8);
  return statics;
}

// The Config instance used by SetPerformanceLevel (3357B4C..3357B70).
// Resolve it only when needed. The game can replace it when loading a save.
inline addr_t GraphicsConfig() {
  addr_t instance = Statics(GAME_PC(873a0db0));
  for (auto offset : {0, 16, 16}) {
    if (!instance) return 0;
    recomp::ReadGuestMemory(&instance, instance + offset, sizeof(instance));
  }
  return instance;
}

inline int GraphicsLevel(addr_t instance = GraphicsConfig()) {
  int32_t level = 0;
  if (instance) recomp::ReadGuestMemory(&level, instance + 0x18, sizeof(level));
  return level;
}

inline bool ReducedGraphics() {
  const int level = GraphicsLevel();
  return level == kLow || level == kMedium;
}

// Linux applies live Display edits without restarting the player. Remember
// the exact field and value we wrote, so a later edit can update our cap
// without taking ownership of an unrelated game preset.
struct RenderRate {
  addr_t statics = 0;
  int32_t fps = 0;
};
inline void ApplyData(int32_t fps, bool repair_default_interval = true, RenderRate *owned = nullptr,
                      int32_t previous_target = 0) {
  if (fps <= 0) return;
  const auto statics = Statics(kConfigClassSlot);
  int32_t render_rate = 0;
  if (statics) recomp::ReadGuestMemory(&render_rate, statics + 4, 4);
  const bool changing = owned && statics && owned->statics == statics &&
                        render_rate == owned->fps && render_rate > 30 && render_rate != fps;
  // The preset uses integer division and may run before the host updates
  // Config. Repair the stored interval as well as the input to the preset.
  if (const auto demand = Statics(kOnDemandClassSlot)) {
    int32_t interval = 0;
    recomp::ReadGuestMemory(&interval, demand, sizeof(interval));
    // Config..cctor copies the 10 Hz rate into both Low (4) and power
    // saving (5). Leave that static, the preset table and idle pacing alone.
    const bool normal = repair_default_interval && interval > 1 &&
                        (interval == fps / 30 || (changing && interval == fps / render_rate));
    const bool slow = interval > 1 && (render_rate == 30 || render_rate == fps || changing) &&
                      (interval == fps / 10 || (previous_target >= 30 && interval == previous_target / 10));
    if (normal || slow) {
      const int32_t every_frame = 1;
      recomp::WriteGuestMemory(demand, &every_frame, sizeof(every_frame));
      std::fprintf(stderr, "Frame rate: render interval %d -> 1\n", interval);
    }
  }
  if (!statics) return;
  if (fps <= 30) {
    // The limit went down to the game's own rate while playing: give back the value this wrote.
    if (owned && owned->statics == statics && owned->fps == render_rate && render_rate > 30) {
      const int32_t game = 30;
      recomp::WriteGuestMemory(statics + 4, &game, 4);
      *owned = {};
      std::fprintf(stderr, "Frame rate: Config.UnSavePowerTargetRenderFrameRate %d -> 30 (the game's own)\n", render_rate);
    }
    return;
  }
  if (render_rate == 30 || changing) {
    recomp::WriteGuestMemory(statics + 4, &fps, 4);
    if (owned) *owned = {statics, fps};
    std::fprintf(stderr, "Frame rate: Config.UnSavePowerTargetRenderFrameRate %d -> %d (draw every update)\n", render_rate, fps);
  } else if (owned && (owned->statics != statics || owned->fps != render_rate)) {
    *owned = {};
  }
}

inline float FloatResult(addr_t entry) {
  float out = 0;
  Call()(entry, {0}, nullptr, &out);
  return out;
}

// The frame's time, scaled (Time.deltaTime) or not, or a negative number while
// it cannot be asked for. The Linux player supplies Unity's own functions.
using FrameTimeSource = float (*)(bool scaled);
inline FrameTimeSource &FrameTime() { static FrameTimeSource source = nullptr; return source; }

// The frame's length inside a hook on the game's own code: the game's Time
// getter, called as the hooked function calls it. Call() is not for here: it
// hands the call to the game's thread and waits, which held every frame of a
// story scene to the screen's refresh. The Linux player sets FrameTime() to
// Unity's own functions instead.
extern "C" Memory *GAME_SUB(84d7ecf4)(State &, addr_t, Memory *);  // Time.get_deltaTime
extern "C" Memory *GAME_SUB(84d7ed90)(State &, addr_t, Memory *);  // Time.get_unscaledDeltaTime
inline float HookFrameTime(State &s, Memory *&memory, bool scaled) {
  if (FrameTime()) return FrameTime()(scaled);
  const State saved = s;
  memory = scaled ? GAME_SUB(84d7ecf4)(s, kTimeDelta, memory) : GAME_SUB(84d7ed90)(s, kTimeUnscaledDelta, memory);
  float seconds = 0;
  std::memcpy(&seconds, &s.simd.v[0], sizeof(seconds));
  s = saved;
  return seconds;
}

// Story letters a second at most: the game's own 30. 60, the most the phones
// ran at, read as too fast; BUNKER_STORY_TEXT_RATE=60 chooses it to compare.
inline int StoryTextRate() {
  static const int rate = [] {
    const char *v = std::getenv("BUNKER_STORY_TEXT_RATE");
    return v && std::atoi(v) == 60 ? 60 : 30;
  }();
  return rate;
}

inline bool ApplyScenePreset(int preset, bool change = true) {
  if (!Call()) return false;
  const auto instance = GraphicsConfig();
  if (!instance) return false;
  const auto level = GraphicsLevel(instance);
  if (level != preset) {
    if (!change) return false;
    Call()(GAME_PC(82c7ab70), {instance, addr_t(preset), 0}, nullptr, nullptr);
    std::fprintf(stderr, "Scene route: game graphics level %d -> %d\n", level, preset);
    return false;  // confirm the result on the next actor update
  }
  return true;
}

inline void FollowFrameTime() {
  if (!Call()) return;
  // The game's own step, kept from before the first change. It goes back when
  // the Display page lowers the limit to 30 or less while playing.
  static float original = 0;
  if (Rate() <= 30 && original == 0) return;
  static int32_t last_frame = -1;
  const int32_t frame = int32_t(Call()(kTimeFrameCount, {0}, nullptr, nullptr));
  if (frame == last_frame) return;
  last_frame = frame;
  // FixedProcess runs from ActorController.FixedUpdate, so this step is Unity's
  // whole physics tick: near the frame time characters move every frame, and
  // each extra tick per frame costs main-thread time. Instead of
  // display_patch.c's exact per-frame duration, the step follows the frame
  // rate in 5 fps steps (field_step.h), up to the chosen rate: characters
  // move one step per frame, so a step that stopped at 1/240 s moved them
  // three times too fast at 700 fps. BUNKER_PHYSICS_STEP fixes it.
  static const float forced = [] {
    const char *v = std::getenv("BUNKER_PHYSICS_STEP");
    return v ? float(std::atof(v)) : 0.f;
  }();
  static FieldStep field;
  if (Rate() <= 30) {
    if (FloatResult(kTimeFixedDelta) != original) Call()(kTimeSetFixedDelta, {0}, &original, nullptr);
    original = 0;
    field = {};
    return;
  }
  if (original == 0) original = FloatResult(kTimeFixedDelta);
  float step = field.step;
  if (forced > 0) {
    step = forced;
  } else {
    const float frame_time = FloatResult(kTimeUnscaledDelta);
    static const bool trace = std::getenv("BUNKER_PHYSICS_TRACE") != nullptr;
    static int calls = 0;
    if (trace && calls++ % 60 == 0)
      std::fprintf(stderr, "Frame rate: frame %d unscaledDelta %.5f fixedDelta %.5f smooth %.5f step %.5f\n", frame,
                   frame_time, FloatResult(kTimeFixedDelta), field.smooth, field.step);
    const float previous = field.step;
    if (field.Next(frame_time, Rate())) {
      static int logs = 0;
      if (logs++ < 20) std::fprintf(stderr, "Frame rate: physics step 1/%.0f -> 1/%.0f s\n", 1 / previous, 1 / field.step);
    }
    step = field.step;
  }
  if (FloatResult(kTimeFixedDelta) != step) {
    float value = step;
    Call()(kTimeSetFixedDelta, {0}, &value, nullptr);
  }
}

// One 30 Hz battle step once 1/30 s of frame time has built up.
inline bool BattleStep() {
  if (!Call()) return true;
  static double built = 0;
  built += 30.0 * FloatResult(kTimeUnscaledDelta);
  if (built < 1.0) return false;
  built = built >= 2.0 ? 0.0 : built - 1.0;  // at most one step per frame, no backlog
  return true;
}

// BattleUpdate.OnStateUpdate only reads the battle (class init, getters) and
// then tail-calls KernelBattle.Process(1.0, 0, null), so a frame without a
// 30 Hz step skips the whole update.
inline Memory *BattleStateUpdate(State &s, addr_t pc, Memory *memory) {
  if (Rate() > 30 && !BattleStep()) {
    s.gpr.pc.qword = s.gpr.x30.qword;  // return to the caller
    return memory;
  }
  return GAME_SUB(82a6527c)(s, pc, memory);
}

// Story letters no faster than the chosen pace. An update that comes too soon
// after a letter only adds its time to the text's clock, as the update itself
// would have.
inline Memory *StoryTextUpdate(State &s, addr_t pc, Memory *memory) {
  const addr_t text = s.gpr.x0.qword;
  uint8_t showing = 0, paused = 0;
  if (text && Rate() > StoryTextRate()) {
    recomp::ReadGuestMemory(&showing, text + kStoryTextShowing, 1);
    recomp::ReadGuestMemory(&paused, text + kStoryTextPaused, 1);
  }
  const float elapsed = showing && !paused ? HookFrameTime(s, memory, false) : -1;
  if (elapsed < 0) return GAME_SUB(830f1df4)(s, pc, memory);
  static StoryTextPace pace{1.f / StoryTextRate()};
  if (pace.Hold(text, elapsed)) {
    float clock = 0;
    recomp::ReadGuestMemory(&clock, text + kStoryTextClock, sizeof(clock));
    if (const float scaled = HookFrameTime(s, memory, true); scaled > 0) clock += scaled;
    recomp::WriteGuestMemory(text + kStoryTextClock, &clock, sizeof(clock));
    s.gpr.pc.qword = s.gpr.x30.qword;  // return to the caller
    return memory;
  }
  int32_t before = 0, after = 0;
  recomp::ReadGuestMemory(&before, text + kStoryTextLetter, sizeof(before));
  memory = GAME_SUB(830f1df4)(s, pc, memory);
  recomp::ReadGuestMemory(&after, text + kStoryTextLetter, sizeof(after));
  if (after != before) pace.Shown(text);
  return memory;
}

inline float FloatArgument(const State &s) {
  float value = 0;
  std::memcpy(&value, &s.simd.v[0], sizeof(value));
  return value;
}

// A follower's check with its distance scaled to this frame's length, so
// "moved under 5 cm since the last frame" means under 1.5 m/s at every rate.
// The game's own distance is put back afterwards.
template <Memory *(*original)(State &, addr_t, Memory *), addr_t limits, addr_t distance>
inline Memory *FollowerCheck(State &s, addr_t pc, Memory *memory) {
  static float genuine = 0;  // read before anything here has changed it
  const addr_t statics = Rate() > 30 ? Statics(limits) : 0;
  if (statics && !(genuine > 0)) recomp::ReadGuestMemory(&genuine, statics + distance, sizeof(genuine));
  const float scaled = statics ? StuckDistance(genuine, FloatArgument(s)) : genuine;
  if (!(genuine > 0) || scaled == genuine) return original(s, pc, memory);
  recomp::WriteGuestMemory(statics + distance, &scaled, sizeof(scaled));
  memory = original(s, pc, memory);
  recomp::WriteGuestMemory(statics + distance, &genuine, sizeof(genuine));
  return memory;
}

// The Carrier's record takes one entry per 1/60 s, with all the time that
// went by, so twenty of them span a third of a second at every rate.
inline Memory *CarrierRemember(State &s, addr_t pc, Memory *memory) {
  static CarrierPace pace;
  if (const addr_t record = Rate() > 60 ? s.gpr.x0.qword : 0) {
    const float all = pace.Tick(record, FloatArgument(s));
    if (all < 0) {
      s.gpr.pc.qword = s.gpr.x30.qword;  // return to the caller
      return memory;
    }
    std::memcpy(&s.simd.v[0], &all, sizeof(all));
  }
  return GAME_SUB(837f95f4)(s, pc, memory);
}

// The story text and follower hooks. Each looks at Rate() when it runs, so
// they can be installed before the rate is known. Before PublishGuestOverrides.
inline void AddPaceOverrides() {
  recomp::AddGuestDirectEntry(kFollowingCheck, FollowerCheck<GAME_SUB(837fb7c4), kFollowingLimits, kFollowingDistance>);
  recomp::AddGuestDirectEntry(kAttachingCheck, FollowerCheck<GAME_SUB(835c1220), kAttachingLimits, kAttachingDistance>);
  recomp::AddGuestDirectEntry(kCarrierRemember, CarrierRemember);
  recomp::AddGuestDirectEntry(kStoryTextUpdate, StoryTextUpdate);
}

// Before PublishGuestOverrides. fps is the rate of the start; the Display page
// changes Rate() while the game runs (the Windows player's
// NativeSetFrameRate), so every hook looks at it when it runs: the game's own
// rate (0) changes nothing, and 30 or less only the render target.
inline void AddOverrides(int32_t fps) {
  Rate() = fps;
  // Graphics presets pass their own positive render target here. Unity
  // divides Application.targetFrameRate by it to select a frame interval.
  // At 30 this is for Low and power saving, which ask for 10.
  recomp::AddGuestProbe(GAME_PC(829dc4a4), [](State &s) {
    if (Rate() > 0 && int32_t(s.gpr.x0.dword) > 0) s.gpr.x0.qword = uint32_t(Rate());
  });
  // Android computes a second sleep interval here. Its only caller checks
  // d0 <= 0 before waiting (libunity 22BF7C..22BF84). Host frame starts
  // already have deadlines. Keep the real target visible to game scripts.
  // This one stays as the game started: it is Android's pacing, which the
  // desktop players' own frame limit stands in for at every rate.
  if (fps > 120) {
    recomp::AddGuestDirectEntry(GAME_PC(7022beb4), [](State &s, addr_t, Memory *memory) {
      std::memset(&s.simd.v[0], 0, sizeof(s.simd.v[0]));
      s.gpr.pc.qword = s.gpr.x30.qword;
      return memory;
    });
  }
  recomp::AddGuestProbe(kFixedUpdate, [](State &) { FollowFrameTime(); });
  recomp::AddGuestDirectEntry(kBattleStateUpdate, BattleStateUpdate);
  AddPaceOverrides();
  std::fprintf(stderr, "Frame rate: %d fps hooks (physics step follows frame time, 30 Hz battle steps, followers, story text at %d)\n",
               fps, StoryTextRate());
}

}  // namespace bunker::windows::frame_rate

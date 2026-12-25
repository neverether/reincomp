#pragma once
#include "../native_player/hdr-output.h"

namespace hdr {
// The swap and camera hooks are in place: the launcher made this library SDL's
// GL driver, at every start on a graphics card, so that a save of the Display
// page can turn HDR on in a game that started without it.
inline const bool available=std::getenv("REINCOMP_HDR")!=nullptr || std::getenv("REINCOMP_HDR_HOOKS")!=nullptr;
// Display's choice: the start's, then each save's (show, from the display state file).
inline std::atomic<bool> wanted{std::getenv("REINCOMP_HDR")!=nullptr};
inline std::atomic<bool> menu{true}, bypass{};
inline std::atomic<void *> pipeline{};
inline std::atomic<Issue> issue{};
inline std::atomic<Record> record{};
}

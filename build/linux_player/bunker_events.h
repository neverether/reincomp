#pragma once
// The Windows player's story and menu adaptations on Linux (bunker_events.cpp).
#include <atomic>
#include <cstdint>
#include <functional>
#include <vector>

using LinuxGameCall = std::function<uint64_t(uint64_t pc,const std::vector<uint64_t> &args)>;
using LinuxGameSymbol = std::function<uint64_t(const char *name)>;

namespace linux_events {
// Registers every adaptation (before PublishGuestOverrides) and logs one line for each.
// run calls into the game, find names an export of the original IL2CPP library and
// unityThread holds Unity's main thread id once il2cpp_init has run.
void install(LinuxGameCall run,LinuxGameSymbol find,const std::atomic<uint64_t> &unityThread);
struct Installed { uint64_t address; const char *name; bool probe; };
std::vector<Installed> adaptations();
}

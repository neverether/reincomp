#pragma once

#include "filesystem.h"
#include <array>
#include <chrono>
#include <mutex>

namespace bunker::windows {

// Octo's cache probe stats the same three names repeatedly. A writer can
// replace hard links, so invalidate the whole small set, including parents.
class OctoStatCache {
  using Clock = std::chrono::steady_clock;
  struct Entry {
    std::string name;
    AndroidStat value{};
    uint64_t generation = 0;
    Clock::time_point expires;
  };
  std::array<Entry, 64> entries{};
  std::mutex mutex;
  uint64_t generation = 1;
  struct WriteLease {};
  std::weak_ptr<WriteLease> writers;

public:
  using Writer = std::shared_ptr<WriteLease>;
  struct Lookup {
    size_t slot = 0;
    uint64_t generation = 0;
    Clock::time_point expires;
  };
  void Invalidate() {
    std::lock_guard lock(mutex);
    ++generation;
  }
  // A dup shares the same description. A shared mapping can outlive its fd.
  Writer BeginWrite() {
    std::lock_guard lock(mutex);
    if (auto active = writers.lock()) return active;
    auto active = std::make_shared<WriteLease>();
    writers = active;
    ++generation;
    return active;
  }
  bool Find(const std::string &name, Lookup &lookup, AndroidStat &out) {
    std::lock_guard lock(mutex);
    if (!writers.expired()) {
      lookup = {};
      return false;
    }
    const auto now = Clock::now();
    lookup = {std::hash<std::string>{}(name) % entries.size(), generation, now + std::chrono::milliseconds(3)};
    const auto &entry = entries[lookup.slot];
    if (entry.generation != generation || now >= entry.expires || entry.name != name) return false;
    out = entry.value;
    return true;
  }
  void Remember(const std::string &name, const Lookup &lookup, const AndroidStat &value) {
    if (!lookup.generation) return;
    std::lock_guard lock(mutex);
    if (lookup.generation == generation)
      entries[lookup.slot] = {name, value, generation, lookup.expires};
  }
};
}

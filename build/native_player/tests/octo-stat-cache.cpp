#include "../../../host/octo_stat_cache.h"
#include <cassert>

using namespace bunker::windows;

int main() {
  OctoStatCache cache;
  const std::string payload = "/files/octo/v1/301/A/01/payload";
  const std::string parent = "/files/octo/v1/301/A/01";
  OctoStatCache::Lookup lookup, probe;
  AndroidStat written{}, observed{};
  written.size = 123;
  auto store = [&](const std::string &path) {
    assert(!cache.Find(path, lookup, observed));
    // Keep deterministic across a debugger stop or a scheduler preemption.
    lookup.expires += std::chrono::minutes(1);
    cache.Remember(path, lookup, written);
    assert(cache.Find(path, probe, observed) && observed.size == written.size);
  };

  store(parent);
  cache.Invalidate();
  assert(!cache.Find(parent, probe, observed));
  store(payload);
  auto writer = cache.BeginWrite();
  auto duplicate = writer;
  auto secondWriter = cache.BeginWrite();
  writer.reset();
  assert(!cache.Find(payload, probe, observed));
  duplicate.reset();
  assert(!cache.Find(payload, probe, observed));
  secondWriter.reset();
  cache.Remember(payload, lookup, written); // A lookup raced the first writer.
  assert(!cache.Find(payload, probe, observed));
  store(payload);
  lookup.expires = std::chrono::steady_clock::now();
  cache.Remember(payload, lookup, written);
  assert(!cache.Find(payload, probe, observed));
}

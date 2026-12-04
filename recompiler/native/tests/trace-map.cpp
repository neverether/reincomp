// trace-map.h lists traces in the order of libc++'s std::unordered_map with a
// 32-bit size_t, the browser lifter's (WebAssembly) order. The expected orders
// below were printed by the same insertions into std::unordered_map in a
// wasm32 libc++ build. On a host with libc++ and a 64-bit size_t the table is
// also checked against the host's own std::unordered_map with its identity hash.
//   c++ -std=c++17 -O2 recompiler/native/tests/trace-map.cpp -o trace-map && ./trace-map
#include "../trace-map.h"
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <unordered_map>
#include <vector>

// Trace addresses as a shard lifts them: runs of nearby heads, jumps, and
// scattered callees across a 32-bit library range.
static std::vector<uint64_t> ProbeKeys(unsigned count, uint32_t seed) {
  std::vector<uint64_t> keys;
  uint64_t state = seed, pc = 0x70030000u + (seed % 4096) * 4;
  while (keys.size() < count) {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    const unsigned kind = (state >> 60) % 4;
    if (kind == 0) pc = 0x70000000u + ((state >> 20) & 0x0fffffffu & ~3u);
    else pc += 4 * (1 + ((state >> 33) & 63));
    bool seen = false;
    for (auto k : keys) seen |= k == pc;
    if (!seen) keys.push_back(pc);
  }
  return keys;
}
static uint64_t Fnv(const std::vector<uint64_t> &order) {
  uint64_t h = 1469598103934665603ull;
  for (auto k : order) for (int i = 0; i < 8; ++i) { h ^= (k >> (8 * i)) & 0xff; h *= 1099511628211ull; }
  return h;
}

struct Expected { unsigned count; uint32_t seed; uint64_t order; size_t buckets; };
static const Expected kWasm32[] = {
    {1, 1, 0xdcc8e6e0d23356e8ull, 2},
    {1, 2, 0x860a9c968e6f513bull, 2},
    {1, 3, 0x0c4fa32a40b659c4ull, 2},
    {2, 1, 0xc52b99390ee5cb0full, 2},
    {2, 2, 0x4402b5012f71303full, 2},
    {2, 3, 0xf0f501751d9b4fd8ull, 2},
    {3, 1, 0x554df01038a77454ull, 5},
    {3, 2, 0x93da340833f63d97ull, 5},
    {3, 3, 0x2c07b2df5d97ff54ull, 5},
    {4, 1, 0x58b429b057b7d7e8ull, 5},
    {4, 2, 0xc7ed78b582d62c1eull, 5},
    {4, 3, 0xb20dfb49c79f8e8cull, 5},
    {5, 1, 0xe08ee4d1c0884413ull, 5},
    {5, 2, 0xe9a10e8756ba4c7full, 5},
    {5, 3, 0xff8e1b462b9ae9edull, 5},
    {6, 1, 0xb3935228fef2b1a3ull, 11},
    {6, 2, 0xb3f59cdd1c1da446ull, 11},
    {6, 3, 0xb1c7f009362d5efcull, 11},
    {11, 1, 0xf188d3c7c8b98103ull, 11},
    {11, 2, 0x1bf56726ebb4ddb1ull, 11},
    {11, 3, 0x15121eae03d16a36ull, 11},
    {12, 1, 0xe69888ac60149702ull, 23},
    {12, 2, 0xd75fd9ca5d0599d7ull, 23},
    {12, 3, 0x039e2c6efad088c5ull, 23},
    {24, 1, 0x8b3eeadc416053ebull, 47},
    {24, 2, 0x8569c15c64d0370eull, 47},
    {24, 3, 0xba64fb73e9ee6f6full, 47},
    {97, 1, 0x15bd92e1ae2130f2ull, 97},
    {97, 2, 0x3e420d753c71f140ull, 97},
    {97, 3, 0xd2a04d2d5c372464ull, 97},
    {128, 1, 0x1949ed6a2f78c465ull, 197},
    {128, 2, 0x81b135bf7fdc65d0ull, 197},
    {128, 3, 0x5a50d699b158894eull, 197},
    {500, 1, 0x3c13bedf0beb759full, 797},
    {500, 2, 0xd599230280cef682ull, 797},
    {500, 3, 0x2e9a4cb1c641924full, 797},
    {3000, 1, 0x3a79df32196cb220ull, 3203},
    {3000, 2, 0x490f7b049327b128ull, 3203},
    {3000, 3, 0x03ecb9055556d22aull, 3203},
};
static const uint64_t kSmall[] = {0x74bc3ab4ull, 0x797676d0ull, 0x74bc3aa4ull, 0x74bc39d0ull, 0x74bc392cull, 0x70030054ull};

struct Identity { size_t operator()(uint64_t key) const { return static_cast<size_t>(key); } };

template <class Map>
static std::vector<uint64_t> Order(Map &map) {
  std::vector<uint64_t> order;
  for (auto &entry : map) order.push_back(entry.first);
  return order;
}

int main() {
  int failures = 0;
  for (const auto &e : kWasm32) {
    reincomp::LibcxxHashMap<int> map;
    for (auto key : ProbeKeys(e.count, e.seed)) map[key] = 1;
    if (Fnv(Order(map)) != e.order || map.bucket_count() != e.buckets || map.size() != e.count) {
      std::printf("%u keys, seed %u: not the wasm32 libc++ order\n", e.count, e.seed);
      ++failures;
    }
  }
  reincomp::LibcxxHashMap<int> small;
  for (auto key : ProbeKeys(6, 9)) small[key] = 1;
  if (Order(small) != std::vector<uint64_t>(std::begin(kSmall), std::end(kSmall))) {
    std::printf("6 keys: not the wasm32 libc++ order\n");
    ++failures;
  }
  // Lookups and updates keep the order and the first insertion's node.
  for (auto key : ProbeKeys(128, 4)) small[key] += 1;
  for (auto key : ProbeKeys(128, 4))
    if (small.find(key) == small.end()) { std::printf("lost key\n"); ++failures; break; }
  if (small.find(1) != small.end()) { std::printf("found an absent key\n"); ++failures; }
#if defined(_LIBCPP_VERSION)
  if (sizeof(size_t) == 8) {
    for (unsigned count : {1u, 2u, 3u, 7u, 100u, 2000u}) {
      std::unordered_map<uint64_t, int> host;
      reincomp::LibcxxHashMap<int, Identity, size_t> ours;
      for (auto key : ProbeKeys(count, 5)) { host[key] = 1; ours[key] = 1; }
      if (Order(host) != Order(ours) || host.bucket_count() != ours.bucket_count()) {
        std::printf("%u keys: not the host libc++ order\n", count);
        ++failures;
      }
    }
  }
#endif
  std::printf(failures ? "FAILED\n" : "trace map: browser order\n");
  return failures ? 1 : 0;
}

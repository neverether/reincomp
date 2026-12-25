// Display's upscaling settings while the game runs (fsr31-live.h).
#include "../fsr31-live.h"

#include <cstdio>
#include <initializer_list>

using namespace fsr31::live;

static int failures;
static void check(bool ok, const char *what) {
  if (!ok) {
    std::printf("FAIL %s\n", what);
    ++failures;
  }
}

int main() {
  // The start, from the launcher's environment.
  Config c = started("dlss", "3", "45", nullptr);
  check(c.mode == Dlss && c.quality == 3 && c.sharpness == 45 && c.supersample == 0, "DLSS with its quality and sharpness");
  check(started("fsr4", nullptr, nullptr, nullptr).mode == Fsr4 && started("fsr31", "", "", "").mode == Fsr3, "FSR 4 and FSR 3.1");
  check(started(nullptr, nullptr, nullptr, nullptr).mode == Fsr3, "no upscaler named is FSR 3.1, as before");
  check(started("off", "2", "30", "150").mode == None && started("", nullptr, nullptr, nullptr).mode == None, "off and empty are none");
  check(started("off", nullptr, nullptr, "150").supersample == 150 && started("off", nullptr, nullptr, "200").supersample == 200 &&
            started("off", nullptr, nullptr, "175").supersample == 0, "supersampling is 150 or 200");
  c = started("fsr31", "9", "x", "-1");
  check(c.quality == 1 && c.sharpness == 20 && c.supersample == 0, "values out of range are the defaults");

  // Every value survives the message.
  for (int mode : {None, Fsr3, Fsr4, Dlss})
    for (unsigned quality = 0; quality <= 4; ++quality)
      for (unsigned sharpness : {0u, 20u, 100u})
        for (int scale : {0, 150, 200}) {
          Config in{mode, quality, sharpness, scale}, out;
          check(Config::read(in.pack(), out) && out.mode == mode && out.quality == quality && out.sharpness == sharpness &&
                    out.supersample == scale, "a message gives back what was packed");
        }
  Config out;
  check(!Config::read(Config{Fsr3, 1, 20, 0}.pack() | 1u << 14, out) && !Config::read(uint32_t(Fsr3) | 5u << 2, out) &&
            !Config::read(uint32_t(Fsr3) | 101u << 5, out) && !Config::read(uint32_t(Fsr3) | 3u << 12, out),
        "unknown bits and values out of range are refused");

  // Only another kind of picture makes the pass anew.
  const Config fsr{Fsr3, 1, 20, 0};
  check(!fsr.rebuilds(Config{Fsr3, 3, 80, 0}), "quality and sharpness keep the pass's kind");
  check(fsr.rebuilds(Config{Dlss, 1, 20, 0}) && fsr.rebuilds(Config{None, 1, 20, 0}) && Config{None, 1, 20, 0}.rebuilds(Config{None, 1, 20, 150}),
        "another upscaler, off and supersampling change it");

  // The count goes up only with a real change.
  Wanted wanted(fsr);
  const uint32_t first = wanted.count();
  check(wanted.set(fsr.pack()) && wanted.count() == first, "the same settings again are no change");
  check(wanted.set(Config{Dlss, 2, 10, 0}.pack()) && wanted.count() == first + 1 && wanted.config().mode == Dlss &&
            wanted.config().quality == 2 && wanted.config().sharpness == 10, "a change counts and is the current setting");
  check(!wanted.set(uint64_t(1) << 20) && wanted.count() == first + 1 && wanted.config().mode == Dlss, "a refused message changes nothing");

  if (!failures) std::printf("upscaling settings: all checks passed\n");
  return failures != 0;
}

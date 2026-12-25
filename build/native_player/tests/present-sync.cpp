// When the HDR output shows frames without waiting for the screen (present-sync.h).
#include "../present-sync.h"

#include <cstdio>

using present_sync::unsynced;

static int failures = 0;
static void check(bool ok, const char *what) {
  if (!ok) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
  }
}

int main() {
  check(unsynced(1000, 120, true) && unsynced(165, 120, true) && unsynced(121, 120, true), "a limit above the refresh is unsynced");
  check(!unsynced(120, 120, true) && !unsynced(60, 120, true) && !unsynced(30, 60, true), "a limit at or under the refresh stays synced");
  check(unsynced(120, 60, true) && !unsynced(120, 144, true), "the screen in use decides");
  check(!unsynced(0, 120, true), "the game's own rate stays synced");
  check(!unsynced(-5, 120, true) && !unsynced(5000, 120, true), "an invalid limit stays synced");
  check(!unsynced(1000, 120, false), "not where Windows cannot do it");
  check(!unsynced(1000, 0, true), "not without a known refresh");
  check(!unsynced(1000, 120, true, true) && unsynced(1000, 120, true, false), "not with V-Sync on");
  if (!failures) std::puts("present sync: all checks passed");
  return failures != 0;
}

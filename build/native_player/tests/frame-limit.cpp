// The frame limit that the players keep themselves with V-Sync on (host/desktop_pacing.h).
#include "../../../host/desktop_pacing.h"

#include <cmath>
#include <cstdio>
#include <thread>
#include <utility>

using desktop_pacing::Limit;
using desktop_pacing::ownLimit;

static int failures = 0;
static void check(bool ok, const char *what) {
  if (!ok) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
  }
}

// How long that many frames take when each one needs work milliseconds, without a real clock.
static double played(Limit &limit, int frames, double fps, double work, double &now) {
  const double begin = now;
  for (int i = 0; i < frames; ++i) now += limit.wait(now, fps) + work;
  return now - begin;
}

int main() {
  check(ownLimit(60, 144, true) == 60 && ownLimit(30, 60, true) == 30, "V-Sync on keeps a limit below the refresh rate");
  check(!ownLimit(60, 144, false), "Unity keeps the limit with V-Sync off");
  for (auto [fps, hz] : {std::pair{60, 60}, {60, 59}, {59, 60}, {144, 143}, {1000, 144}})
    check(ownLimit(fps, hz, true) > hz * 1.03 && ownLimit(fps, hz, true) > fps * 1.03, "the screen sets the pace at and above its refresh rate");
  check(ownLimit(144, 144, true) < 155, "a minimized window does not run away");
  check(ownLimit(120, 0, true) == 120, "an unknown refresh rate does not lose the limit");
  check(!ownLimit(0, 60, true), "the game's own rate has no limit here");

  double now = 5000;
  Limit limit;
  const double steady = played(limit, 600, 60, 3, now);
  check(std::fabs(steady - 10000) < 20, "600 short frames at 60 take ten seconds");
  played(limit, 1, 60, 25, now);
  check(std::fabs(played(limit, 100, 60, 25, now) - 2500) < 1, "frames that take longer than the limit never wait");
  // Frames shown by a 144 Hz screen, each up to 0.3 ms early or late: the screen's own rate stays.
  Limit screen;
  double waited = 0;
  for (int i = 0; i < 1440; ++i) waited += screen.wait(9000 + i * 1000. / 144 + (i % 7 - 3) * .1, ownLimit(144, 144, true));
  check(waited < 1, "the higher limit leaves V-Sync's own pace alone");
  now += 400;  // a loading pause
  const double after = played(limit, 60, 60, 3, now);
  check(after > 960 && after < 1010, "a pause is not made up for with faster frames");
  check(limit.wait(now, 30) <= 1000. / 30 && limit.wait(now, 144) <= 1000. / 144, "a new limit counts at once");
  check(limit.wait(now, 0) == 0 && limit.due == 0, "no limit, no wait");

  // The real clock: never faster than the limit. A busy computer may take longer.
  Limit real;
  const auto sleep = [](double ms) { std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(ms)); };
  const auto begin = desktop_pacing::Clock::now();
  for (int i = 0; i < 31; ++i) desktop_pacing::hold(real, 100, sleep);
  const double took = std::chrono::duration<double, std::milli>(desktop_pacing::Clock::now() - begin).count();
  check(took > 299, "30 frames at 100 take at least 0.3 seconds");

  if (!failures) std::printf("frame limit: all checks passed (30 frames at 100 took %.1f ms)\n", took);
  return failures != 0;
}

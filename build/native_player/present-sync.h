#pragma once
// Whether the HDR output shows its frames without waiting for the screen.
// Windows holds the HDR picture to the screen's refresh: at a frame limit of
// 1000 a 120 Hz screen showed 120. A frame limit above the refresh asks for
// more than the screen can show whole, so only then, and with Display's
// V-Sync off, the frames go out unsynced (they may tear); at or under the
// refresh nothing changes. With V-Sync on every frame waits for the screen.
// Both are looked at for every frame, so a save of the Display page applies
// while the game runs (live-display.h).

namespace present_sync {
// limit is the Display tab's frame rate, 0 for the game's own. supported is
// what Windows says about unsynced frames in a window.
inline bool unsynced(int limit, int refresh, bool supported, bool vsync = false) {
    return !vsync && supported && refresh > 0 && limit > refresh && limit <= 1000;
}
}

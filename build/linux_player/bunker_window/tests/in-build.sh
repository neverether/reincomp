#!/bin/sh
# In the "build" image: makes bunker-window with its bundled WebKitGTK, runs the checks that
# need the development files and leaves <output folder>/window.tar, the bundle as a release
# ships it. The checkout is mounted at /src. run.sh and release/all.py start this.
set -eu
out=${1:?usage: in-build.sh <output folder>}
runtime=/tmp/runtime
rm -f "$out/window.tar"
python3 /src/build/linux_player/bundle_webkit.py "$runtime"
gcc -O1 /src/build/linux_player/bunker_window/tests/fake_game.c -o "$out/fake_game" -lX11
cd /src/build/linux_player/bunker_window
gcc -Wall -Wextra tests/test_pad.c -o /tmp/test_pad -lm && /tmp/test_pad
gcc -Wall -Wextra tests/test_pad_log.c -o /tmp/test_pad_log -lm && /tmp/test_pad_log
gcc -std=c11 -D_GNU_SOURCE -O2 -Wno-deprecated-declarations tests/test_cursor.c view.c \
    -o /tmp/test_cursor $(pkg-config --cflags --libs gtk+-3.0 webkit2gtk-4.1 x11 xfixes) -ldl -lm
Xvfb :92 -screen 0 1024x768x24 -nolisten tcp &
export DISPLAY=:92 GDK_BACKEND=x11
for n in $(seq 50); do xdpyinfo >/dev/null 2>&1 && break; sleep .1; done
/tmp/test_cursor
GDK_SCALE=2 /tmp/test_cursor
# This host has Mesa GLES. The bare image has desktop GL only (in-bare.sh).
python3 -B tests/test_window.py "$runtime" "$out/fake_game" "$out/renderer" --renderer
tar cf "$out/window.tar" -C "$runtime" bunker-window webkit

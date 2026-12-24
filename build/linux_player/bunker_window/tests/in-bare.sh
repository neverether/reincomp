#!/bin/sh
# In an image without GTK 3 or WebKitGTK: runs the window that in-build.sh packed, from
# another folder than the one it was made in. Screenshots and logs go to <output folder>/<name>.
set -eu
out=${1:?usage: in-bare.sh <output folder> <name>}
name=${2:?usage: in-bare.sh <output folder> <name>}
runtime=/opt/bunker-runtime
mkdir -p "$runtime"
tar xf "$out/window.tar" -C "$runtime"
missing=$(cd "$runtime/webkit" && for f in bin/bunker-window lib/*.so* lib/gstreamer-1.0/*.so lib/x86_64-linux-gnu/webkit2gtk-4.1/WebKit*; do LD_LIBRARY_PATH=$PWD/lib ldd $f; done | grep 'not found' | sort -u || true)
[ -z "$missing" ] || { echo 'The desktop lacks libraries the bundle leaves to it:'; echo "$missing"; exit 1; }
python3 -B /src/build/linux_player/bunker_window/tests/test_window.py "$runtime" "$out/fake_game" "$out/$name"

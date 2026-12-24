#!/bin/sh
# Builds bunker-window with its bundled WebKitGTK and tests it in Docker (x86-64):
#   tests/run.sh [output folder] [image]
# The bundle is made in the "build" image (in-build.sh) and run in IMAGE (in-bare.sh):
# "bunker-window-bare" by default, an Ubuntu 24.04 with an X server and Mesa but neither
# GTK 3 nor WebKitGTK installed. The bundle is left in the output folder as window.tar, with
# screenshots and logs under the image's name.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../../.." && pwd)
out=${1:-$here/out}
image=${2:-bunker-window-bare}
mkdir -p "$out"
out=$(cd "$out" && pwd)
tests=/src/build/linux_player/bunker_window/tests
docker build -q --platform linux/amd64 --target build -t bunker-window-build "$here" >/dev/null
[ "$image" != bunker-window-bare ] || docker build -q --platform linux/amd64 --target bare -t bunker-window-bare "$here" >/dev/null
docker run --rm --platform linux/amd64 --shm-size=1g -v "$repo":/src:ro -v "$out":/out bunker-window-build sh "$tests/in-build.sh" /out
docker run --rm --platform linux/amd64 --shm-size=1g -v "$repo":/src:ro -v "$out":/out "$image" sh "$tests/in-bare.sh" /out "$image"

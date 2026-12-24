set -euo pipefail
# Unpacks the Bunker window that the linux-window stage built and tested from this commit.
export TOP=/build/@RUN@
mkdir -p "$TOP"
rm -rf "$TOP/window"
mkdir "$TOP/window"
tar xf /r/@RUN@/window/window.tar -C "$TOP/window"
test -x "$TOP/window/webkit/bin/bunker-window" && test -x "$TOP/window/bunker-window"
sha256sum "$TOP/window/webkit/bin/bunker-window" "$TOP/window/webkit/SOURCE"
echo WINDOW-DONE

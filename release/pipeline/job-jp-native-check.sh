set -euo pipefail
export N=/r/@RUN@
export TOP=/build/@RUN@ R=/r/@RUN@ h=/r/@RUN@/log D=/build/@RUN@/desk B=/build/@RUN@/b
export PATH=/build/env/bin:/build/go/bin:/build/node-v22.14.0-linux-x64/bin:$HOME/.cargo/bin:/usr/lib/llvm-18/bin:/build/@RUN@/protoc/bin:$PATH
export GOTOOLCHAIN=local GOMAXPROCS=5 GOWORK=off PYTHONDONTWRITEBYTECODE=1
mkdir -p "$TOP"; cd "$TOP"
cd "$D"
export LD_LIBRARY_PATH=/build/llvm18/usr/lib/x86_64-linux-gnu
until [[ -f /build/native-tools/tools.json && -f /r/@RUN@/japanese/build-report.json ]]; do sleep 10; done
mkdir -p /build/@RUN@/win-jp
kit=/build/@RUN@/win-jp/site
if ! test -d "$kit";then cp -a /r/@RUN@/japanese/work-jp/site "$kit";fi
for k in kit.json game-plan.json;do cmp "$kit/windows-jp/$k" "/r/@RUN@/japanese/work-jp/site/windows-jp/$k";done
exe="/build/@RUN@/win-jp/check/Nier Reincarnation JP.exe"
rm -rf /build/@RUN@/win-jp/check; mkdir -p /build/@RUN@/win-jp/check
nice -n 8 node build/portable_native.mjs "$kit" /prev/inputs/jp/game.apk /prev/inputs/jp/20240405123139.bin.e "$exe" /build/native-tools 5 new --work /build/@RUN@/win-jp/check/work --shards /build/native-shards --check 16
cmp "$exe" "/r/@RUN@/japanese/Nier Reincarnation JP.exe"
rm -rf /build/@RUN@/win-jp/check
echo "Same EXE with 16 shards and the link checked against the browser tools"

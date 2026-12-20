set -euo pipefail
export TOP=/build/@RUN@ R=/r/@RUN@ h=/r/@RUN@/log D=/build/@RUN@/desk B=/build/@RUN@/b
export PATH=/build/env/bin:/build/go/bin:/build/node-v22.14.0-linux-x64/bin:$HOME/.cargo/bin:/usr/lib/llvm-18/bin:/build/r212/protoc/bin:$PATH
export GOTOOLCHAIN=local GOMAXPROCS=5 GOWORK=off PYTHONDONTWRITEBYTECODE=1
mkdir -p "$TOP"; cd "$TOP"
for key in LICENSE.remill.txt global-native-shards inputs linux-tools native-shards native-tools python-prefix shards-global shards-jp unity upscale wheels;do test -e /build/$key; test -e "$TOP/$key" || ln -s /build/$key "$TOP/$key";done
test -e protoc || ln -s /build/r212/protoc "$TOP/protoc"
if [[ ! -d window30 ]];then mkdir -p window30; tar xf /r/local212/window30.tar -C window30;fi
test -x window30/webkit/bin/bunker-window && test -x window30/bunker-window
test -e window || ln -s window30 window
if [[ ! -d "$D" ]];then git clone -q --no-local /r/@RUN@/reincomp "$D";fi
cd "$D"
test "$(git rev-parse HEAD)" = "@COMMIT@"
cmp /build/desk/build/native_player/generate_abi.py build/native_player/generate_abi.py
cp -a /build/desk/build/native_player/abi-2019.4.29f1 build/native_player/
test -e "$TOP/field-hook-vm" || cp -a /build/r212/field-hook-vm "$TOP/field-hook-vm"
diff -qr --strip-trailing-cr build/native_player/abi-2019.4.29f1 "/r/@RUN@/releases/@VERSION@/work/generated/abi"
cd "$TOP"
if [[ ! -d "$B" ]];then
 git clone -q --no-local --branch v@BUNKER@ --depth 1 "file:///r/@RUN@/bunker" "$B"
 cd "$B"
 test "$(cat VERSION)" = @BUNKER@
 git submodule init
 for sub in lunar-tear lunar-base lunar-tear-masterdata-patcher lunar-scripts;do git config "submodule.upstream/$sub.url" "/r/local220/bunker/upstream/$sub";done
 git -c protocol.file.allow=always submodule update --init --recursive --jobs 4
 python -B scripts/prepare.py >"$h/prepare-bunker.log" 2>&1
 make -C server proto >>"$h/prepare-bunker.log" 2>&1
 test -z "$(git status --porcelain)"
fi
echo INIT-DONE

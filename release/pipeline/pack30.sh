set -euo pipefail
export TOP=/build/@RUN@ R=/r/@RUN@ h=/r/@RUN@/log D=/build/@RUN@/desk B=/build/@RUN@/b
export PATH=/build/env/bin:/build/go/bin:/build/node-v22.14.0-linux-x64/bin:$HOME/.cargo/bin:/usr/lib/llvm-18/bin:$PATH
export GOTOOLCHAIN=local GOMAXPROCS=4 GOWORK=off PYTHONDONTWRITEBYTECODE=1
cd "$D"
reg=$1
case "$reg" in
 global) kit=/r/@RUN@/releases/@VERSION@/work/site/windows;dest=/r/@RUN@/releases/@VERSION@;pin=linux-release.json;;
 jp) kit=/r/@RUN@/japanese/work-jp/site/windows-jp;dest=/r/@RUN@/japanese;pin=linux-jp-release.json;;
 *) exit 1;;
esac
stage="$TOP/stage-$reg"
sha256sum -c "$TOP/tested-$reg.sha256"
cmp "$stage/GameAssembly.so" "$TOP/assembly-$reg/GameAssembly.so"
python -Bu build/linux_player/web_runtime.py --stage "$stage" --assembly-sha256 "$(sha256sum "$stage/GameAssembly.so"|cut -d' ' -f1)" --python-prefix "$(cat "$TOP/python-prefix")" --wheels "$TOP/wheels" --bunker "$TOP/b" --game-plan "$kit/game-plan.json" --window "$TOP/window30" --remill-license /build/LICENSE.remill.txt --upscaler-work "$TOP/upscale" --out "$TOP/linux-$reg"
python -Bu /r/@RUN@/src/check30.py "$reg"
mkdir -p "$dest/linux"
cp -p "$TOP/linux-$reg/"*.tar.gz "$dest/linux/"
cp "$TOP/linux-$reg/$pin" "$dest/linux/$pin"
if [[ $reg == global ]];then cp "$TOP/linux-$reg/$pin" "$dest/$pin";fi
cmp "$TOP/linux-$reg/"*.tar.gz "$dest/linux/"*.tar.gz
echo "Verified $reg archive"
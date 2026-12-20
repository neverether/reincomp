set -euo pipefail
export TOP=/build/@RUN@ R=/r/@RUN@ h=/r/@RUN@/log D=/build/@RUN@/desk B=/build/@RUN@/b
export PATH=/build/env/bin:/build/go/bin:/build/node-v22.14.0-linux-x64/bin:$HOME/.cargo/bin:/usr/lib/llvm-18/bin:$PATH
export GOTOOLCHAIN=local GOMAXPROCS=4 GOWORK=off PYTHONDONTWRITEBYTECODE=1
cd "$D"
while ! test -x /build/linux-tools/poll-instrument || ! test -e /build/unity/UnityPlayer_s.debug || ! test -x /build/env/bin/python || ! test -x "$HOME/.cargo/bin/cargo";do sleep 10;done
cargo --version
export CC=gcc CXX=g++
for region in global;do
    headfile=game/heads-il2cpp.txt
    if [[ "$region" == jp ]];then headfile=game/jp/heads-il2cpp.txt;fi
    mkdir -p "$TOP/inputs/$region" "$TOP/scratch-$region"
    cp "/prev/inputs/$region/libil2cpp.so" "$TOP/inputs/$region/"
    if [[ ! -s "$TOP/assembly-$region/GameAssembly.so" ]];then
    echo "Compiling $region $(date -u)"
    nice -n 7 python -u build/linux_player/build_game_assembly.py --lib "$TOP/inputs/$region/libil2cpp.so" --unity "$TOP/unity" --bunker "$TOP/b" --toolchain "$TOP/linux-tools" --heads "$headfile" --out "$TOP/assembly-$region" --jobs 7 --scratch "$TOP/scratch-$region" --shards "$TOP/shards-$region" >"$h/linux-assembly-$region.log" 2>&1 || { tail -20 "$h/linux-assembly-$region.log" | cut -c1-205;exit 1;}
    fi
    sha256sum "$TOP/assembly-$region/GameAssembly.so" |tee "$h/linux-assembly-$region.sha256"
done
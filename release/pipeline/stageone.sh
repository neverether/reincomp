set -euo pipefail
export TOP=/build/@RUN@ R=/r/@RUN@ h=/r/@RUN@/log D=/build/@RUN@/desk B=/build/@RUN@/b
export PATH=/build/env/bin:/build/go/bin:/build/node-v22.14.0-linux-x64/bin:$HOME/.cargo/bin:/usr/lib/llvm-18/bin:$PATH
export GOTOOLCHAIN=local GOMAXPROCS=4 GOWORK=off PYTHONDONTWRITEBYTECODE=1
cd "$D"
python /r/@RUN@/src/prepare-one.py "$1"
for reg in "$1";do
    stage="$TOP/stage-$reg"
    install="$TOP/install-$reg"
    assembly="$TOP/assembly-$reg/GameAssembly.so"
    until [[ -s "$h/linux-assembly-$reg.sha256" ]]; do sleep 20;done
    test -s "$assembly" && test -s "$install/.qa-verified"
    sha256sum --check "$h/linux-assembly-$reg.sha256"
    if [[ ! -d "$stage" ]];then
       python -B -u build/linux_player/stage.py --install "$install" --unity "$TOP/unity" --out "$stage" --game-assembly "$assembly" --grpc-package /r/deps/grpc.core.2.26.0.nupkg --firebase-package /r/deps/com.google.firebase.app-9.6.0.tgz >"$h/stage-$reg.log" 2>&1 || { tail -11 "$h/stage-$reg.log" |cut -c1-152;exit 1;}
    fi
    test "$(sha256sum "$stage/Reincarnation_Data/Managed/Metadata/global-metadata.dat"|cut -d' ' -f1)" = "$(cat "$install/.qa-verified")"
    cmp "$stage/GameAssembly.so" "$assembly"
    if [[ ! -f "$stage/tools/unity-common-strings.json" ]];then python -B build/native_player/prepare-common-strings.py "$stage/tools/unity-common-strings.json";fi
    ldd "$stage/GameAssembly.so" |grep 'not found' && exit 1 || true
    echo "Verified stage $reg"
done
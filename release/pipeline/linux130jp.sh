set -euo pipefail
S=/r/@RUN@/src
bash $S/stageone.sh jp
( bash $S/qa-linux.sh jp stage sj > /r/@RUN@/log/sj.log 2>&1 || echo "FAILED $?" >> /r/@RUN@/log/sj.log ) &
qa=$!
bash $S/runjob-route-sj.sh > /r/@RUN@/log/route-sj.log 2>&1
cd /build/@RUN@
cp /r/@RUN@/log/qa-sj/active.png /r/@RUN@/log/qa-sj/response.png
touch run-sj/stop
wait $qa || true
cmp stage-jp/GameAssembly.so assembly-jp/GameAssembly.so
sha256sum /build/@RUN@/stage-jp/GameAssembly.so > tested-jp.sha256
bash $S/pack30.sh jp
echo LINUX-JP-DONE

set -euo pipefail
S=/r/@RUN@/src
bash $S/stageone.sh global
mkdir -p /r/@RUN@/log
( bash $S/qa-linux.sh global stage sg > /r/@RUN@/log/sg.log 2>&1 || echo "FAILED $?" >> /r/@RUN@/log/sg.log ) &
qa=$!
bash $S/runjob-route-sg.sh > /r/@RUN@/log/route-sg.log 2>&1
cd /build/@RUN@
cp /r/@RUN@/log/qa-sg/active.png /r/@RUN@/log/qa-sg/response.png
touch run-sg/stop
wait $qa || true
cmp stage-global/GameAssembly.so assembly-global/GameAssembly.so
sha256sum /build/@RUN@/stage-global/GameAssembly.so > tested-global.sha256
bash $S/pack30.sh global
echo LINUX-DONE

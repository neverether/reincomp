set -euo pipefail
export TOP=/build/@RUN@ R=/r/@RUN@ h=/r/@RUN@/log D=/build/@RUN@/desk B=/build/@RUN@/b
export PATH=/build/env/bin:/build/go/bin:/build/node-v22.14.0-linux-x64/bin:$HOME/.cargo/bin:/usr/lib/llvm-18/bin:$PATH
export GOTOOLCHAIN=local GOMAXPROCS=4 GOWORK=off PYTHONDONTWRITEBYTECODE=1
cd "$D"
mkdir -p /build/@RUN@/qa-tools
test -s /build/LICENSE.remill.txt
patch="$B/android/app/src/main/python/patcher"
for reg in global;do
 f=20240404193219.bin.e
 [[ "$reg" == jp ]] && f=20240405123139.bin.e
 dir="$TOP/profiles/$reg"
 mkdir -p "$dir/assets/assets/release" "$dir/save"
 patched="$dir/assets/assets/release/20240404193219.bin.e"
 if [[ ! -s "$patched" ]];then python -B "$patch/patch_masterdata.py" --input "/prev/inputs/$reg/$f" --output "$patched" >"$h/master-$reg.log" 2>&1 || { tail -6 "$h/master-$reg.log";exit 1;}; fi
 PYTHONPATH="build:recompiler/web:$patch" python -B - "$reg" "$patched" <<'PY'
import game_regions as regions
from master_digest import table_digest
from pathlib import Path
import sys
r,source=sys.argv[1:];p=Path(source)
profile=regions.PROFILES[r]
assert table_digest(p.read_bytes())==profile["masterTablesSHA256"],"Unexpected patched tables"
print(r,'tables verified, exact encoding',regions.digest(p)==profile["patchedMasterSHA256"])
PY
 test -f /r/resources/revisions/0/list.bin
 if ! test -e "$dir/assets/assets/revisions";then ln -s /r/resources/revisions "$dir/assets/assets/revisions";fi
 if ! test -e "$dir/save/game.db";then cp /r/deps/menu-checkpoint.db "$dir/save/game.db";fi
done
PYTHONPATH=build:build/linux_player CGO_ENABLED=0 python - <<'PY'
from pathlib import Path as P
import os,shutil
from bunker_runtime import build_linux_server
work=P('/build/@RUN@/qa-tools')
build_linux_server(shutil.which("go"),P("/build/@RUN@/b/server"),work/'bunker-server','@BUNKER@',os.environ.copy(),work)
PY
for reg in global; do
 dir="$TOP/profiles/$reg"
 offset=33100; if [[ "$reg" == jp ]];then offset=33600;fi
 # -self-test reports and keeps serving until it is stopped: the report decides, and ends the wait.
 # Drawing the first banners takes minutes on a busy machine, and an interrupt before that is lost.
 "$TOP/qa-tools/bunker-server" -port-offset "$offset" -data "$dir/save" -assets "$dir/assets" -self-test < /dev/null >"$h/server-$reg-self.log" 2>&1 &
 server=$!
 for i in {1..600};do grep -q '^{"checks":' "$h/server-$reg-self.log" && break;kill -0 "$server" 2>/dev/null || break;sleep 1;done
 signal=INT;grep -q '^{"checks":' "$h/server-$reg-self.log" || signal=KILL
 kill -$signal "$server" 2>/dev/null || :;wait "$server" || :
 grep -q '^{"checks":.*"ok":true}$' "$h/server-$reg-self.log" || { tail -5 "$h/server-$reg-self.log"|cut -c1-144;exit 1; }
 tail -2 "$h/server-$reg-self.log"|cut -c1-120
done
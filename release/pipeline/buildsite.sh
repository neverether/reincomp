set -euo pipefail
export TOP=/build/@RUN@ R=/r/@RUN@ h=/r/@RUN@/log D=/build/@RUN@/desk B=/build/@RUN@/b
export PATH=/build/env/bin:/build/go/bin:/build/node-v22.14.0-linux-x64/bin:$HOME/.cargo/bin:/usr/lib/llvm-18/bin:/build/@RUN@/protoc/bin:$PATH
export GOTOOLCHAIN=local GOMAXPROCS=5 GOWORK=off PYTHONDONTWRITEBYTECODE=1
mkdir -p "$TOP"; cd "$TOP"
kind="$1"
cd "$B"
out="$TOP/preview-$kind"
test ! -e "$out/bunker"
python -Bu - "$kind" "$out" <<'PY'
import json,os,sys,shutil
from pathlib import Path
from web.build_site import desktop_release,notice_bundle,check_output,SOURCES,PYTHON
kind=sys.argv[1]
assert kind in ('both','full')
R=Path(os.environ['R'])
top=Path(os.environ['TOP'])
b=Path(os.environ['B'])
out=Path(sys.argv[2])/'bunker'
jp=out.parent/'reincomp'
version=(b/'VERSION').read_text().strip()
assert version=='@BUNKER@'
for d in (out,jp): (d/'bundles').mkdir(parents=True)
for name in ('index.html','app_identity.js','app.js','worker.js','windows-worker.js','desktop-inputs.js','game-apk.js','linux-worker.js','linux-play.sh'):
 shutil.copy2(b/'web'/name,out/name)
shutil.copytree(b/'web'/'originals',out/'originals',ignore=shutil.ignore_patterns('*.py','__pycache__'))
for name in PYTHON:
 target=out/'py'/name
 target.parent.mkdir(parents=True,exist_ok=True)
 shutil.copy2(b/SOURCES.get(name,name),target)
(out/'py/manifest.json').write_text(json.dumps(PYTHON))
complete=kind=='full'
g=Path("/r/@RUN@/releases/@VERSION@")
meta={'version':version,'windows':True}
meta.update(desktop_release(out,version,g/'work/site/windows',g/'publish/runtime' if complete else None,top/'linux-global/linux-release.json'))
meta['jp']=desktop_release(jp,version,R/'japanese/work-jp/site/windows-jp',R/'candidate/runtime' if complete else None,top/'linux-jp/linux-jp-release.json','jp')
meta['jp']['separateSite']=True
assert meta['reincompVersion']==meta['jp']['reincompVersion']=='@VERSION@'
(out/'version.json').write_text(json.dumps(meta))
for d in (out,jp):
 notice_bundle(next((g/'work').glob('bunker-notices-*.zip')),d/'bundles')
 print('Checked desktop site',d,check_output(d))
PY
cd "$out";tar cf "$R/preview-$kind.tar" bunker reincomp
echo "Built $kind preview"
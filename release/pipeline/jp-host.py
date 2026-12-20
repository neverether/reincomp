from pathlib import Path
import sys, os, json, shutil
from argparse import Namespace
r=Path(__file__).resolve().parents[1]
prior=r.parent.with_name("@PREV_NAME@")
d=r/'reincomp-build'
sys.path[:0]=[str(d/'build'),str(d/'build/native_player'),str(d/'release'),str(d/'recompiler/web')]
import portable_inputs as pi, portable_host as ph, game_regions
from native_release import prepare_windows_pod_files
from generate_abi import generate
from check_player import check_kit
data=json.loads((r/'machine.json').read_bytes())
jpout=r/'japanese'
work=jpout/'work-jp'
work.mkdir(parents=True,exist_ok=True)
old=r/'releases/@VERSION@/work'
for name,sha in [pi.KIT,pi.NOTICES,ph.PROTOC]:
    if not (work/name).exists():shutil.copy2(old/name,work/name)
    assert pi.digest(work/name)==sha
for name in ('go-mod-cache','go-build-cache','proto-tools'):
    if not (work/name).exists():shutil.copytree(old/name,work/name)
a=Namespace(**{key:Path(data[key]) for key in ('unity_player','llvm','cxx','go','node','edge')},apk=prior/'inputs/jp/game.apk',master=prior/'inputs/jp/20240405123139.bin.e',jobs=4)
assert game_regions.check_pair(a.apk,a.master)=='jp'
abi=work/'generated/abi'
generate(a.apk,a.unity_player,a.llvm,abi,None)
site=pi.prepare(work,'jp')
windows=site/'windows-jp'
bunker=ph.public_bunker(work)
release=work/'release'
ph.dependencies(windows,release)
ph.build_go(bunker,work,a.go,release/'game','jp')
prepare_windows_pod_files(release/'pods',bunker)
ph.build_native(a,work,bunker,release,abi)
report=ph.prepare_site(a,work,windows,bunker,release,verify=False)
check_kit(windows)
(jpout/'build-report.json').write_text(json.dumps(report,indent=2))
print('Japanese host and server verified')
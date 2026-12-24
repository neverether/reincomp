import os,sys,hashlib,tarfile,json,pathlib
from pathlib import Path
reg=sys.argv[1]
top=Path(os.environ['TOP'])
suffix='-jp' if reg=='jp' else ''
out=top/('linux-'+reg)
pin=json.loads((out/f'linux{suffix}-release.json').read_bytes())
assert pin['bunkerVersion']=='@BUNKER@' and pin['reincompVersion']=='@VERSION@'
assert pin['asset']==f'reincomp-linux{suffix}-x86_64-@VERSION@.tar.gz'
archive=out/pin['asset']
def sha(f): return hashlib.file_digest(f,'sha256').hexdigest()
assert archive.stat().st_size==pin['size']
with archive.open('rb') as f: assert sha(f)==pin['sha256']
seen=set();needed=['GameAssembly.so','bunker-server','launcher','bunker-window','webkit/bin/bunker-window','webkit/SOURCE','tools/update.json','tools/archive-media','tools/shader-builder','tools/shader_library.py','tools/shader-bundles.txt','pods/VERSION','pods/app/japanese_campaigns.json','Reincarnation.x86_64','UnityPlayer.so']
with tarfile.open(archive,'r|gz') as tar:
 for p in tar:
  path=pathlib.PurePosixPath(p.name)
  assert not path.is_absolute() and '..' not in path.parts and p.isfile() and p.name not in seen
  assert not p.name.lower().endswith(('.db','.apk','.pak','.bin.e','/global-metadata.dat','/libil2cpp.so','.log')),p.name
  assert not path.name.startswith(("libGLES","libGLdispatch","libEGL.")),p.name
  if p.name in ("webkit/bin/bunker-window","bunker-window"):
   with (top/"window"/p.name).open("rb") as w: assert sha(tar.extractfile(p))==sha(w)
  seen.add(p.name)
  if p.name=='GameAssembly.so':
   assert sha(tar.extractfile(p))==(top/f'tested-{reg}.sha256').read_text().split()[0]
  elif p.name=='tools/update.json':
   content=json.load(tar.extractfile(p))
   assert content.get('region','global')==reg
   assert content['metadata']['patchedSHA256']==(top/('install-'+reg)/'.qa-verified').read_text()
  elif p.name=='pods/VERSION':assert tar.extractfile(p).readline().strip()==b'Bunker @BUNKER@'
  elif p.name=='pods/app/japanese_campaigns.json':
   expected=json.loads((top/'b/server/internal/masterdata/japanese_campaigns.json').read_bytes())
   actual=json.load(tar.extractfile(p))
   assert expected and actual==expected,'packaged campaign data differs from the pinned Bunker catalog'
   print(reg,len(actual),'campaigns match the pinned Bunker catalog')
  elif p.name in ['bunker-window','bunker-server','launcher','Reincarnation.x86_64','tools/archive-media','tools/shader-builder']: assert p.mode & 0o111, p.name
assert set(needed)<=seen,set(needed)-seen
print(reg,len(seen),'files verified, upscaling libraries',[p for p in sorted(seen) if p.endswith('.so') and ('Fsr' in p or 'dlss' in p.lower())])

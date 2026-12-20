from pathlib import Path,PurePosixPath
import json,zipfile,hashlib,sys,os
reg,mode,path=sys.argv[1:]
assert mode in ('trial','official') and reg in ('global','jp')
r=Path(__file__).resolve().parents[1]
p=Path(path)
suffix='-jp' if reg=='jp' else ''
assert p.stem==f'reincomp-builder{suffix}-@VERSION@'
out=r/'private-tests'/f'tools-{mode}-{reg}'
out.mkdir(exist_ok=False)
assert not (out/p.stem).exists()
with zipfile.ZipFile(p) as z:
 seen=set()
 for f in z.infolist():
  name=PurePosixPath(f.filename)
  assert name.parts[0]==p.stem and not name.is_absolute() and '..' not in name.parts and not any(':' in component or '\\' in component for component in name.parts)
  assert f.filename.lower() not in seen
  seen.add(f.filename.lower())
  assert not f.filename.lower().endswith(('.apk','.pak','.ipa','.bin.e','.dat','.db','.pem','.key','.pdb'))
  z.extract(f,out)
base=out/p.stem
config=json.loads((base/'builder.json').read_bytes())
assert config['format']==1 and config['version']=='@VERSION@' and config['bunkerVersion']=='@BUNKER@'
assert ('jp' in config)==(reg=='jp')
assert ('windowsRuntime' in config)==(reg=='global')
manifest=config if reg=='global' else config['jp']
for file,expected in config['files'].items():
 target=(base/file).resolve()
 assert target.is_relative_to(base.resolve())
 with target.open('rb') as handle: assert hashlib.file_digest(handle,'sha256').hexdigest()==expected,file
assert (base/'reincomp-builder.exe').is_file()
assert (base/'reincomp-builder').is_file()
assert (base/'linux'/manifest['linuxRelease']['asset']).is_file()
print('Checked',len(config['files']),'offline builder files for',reg,mode,config['version'])

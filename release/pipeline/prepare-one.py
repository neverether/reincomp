import os,json,sys,shutil,zipfile,hashlib
from pathlib import Path
top=Path(os.environ['TOP'])
r=Path(os.environ['R'])
d=top/'desk'
sys.path[:0]=[str(d/'build'),str(d/'build/native_player')]
from package_assets import stage
from game_regions import PROFILES,digest
for reg in sys.argv[1:]:
    profile=PROFILES[reg]
    kit=r/('japanese/work-jp' if reg=='jp' else 'releases/@VERSION@/work')
    name='windows-jp' if reg=='jp' else 'windows'
    plan=json.loads((kit/'site'/name/'game-plan.json').read_bytes())
    ready=top/('install-'+reg)
    if (ready/'.qa-verified').is_file():continue
    assert plan.get('region','global')==reg and plan['apkSHA256']==profile['apkSHA256']
    assert digest(Path('/prev/inputs')/reg/profile['masterName'])==profile['masterSHA256']
    if reg=='jp' or 'masterSHA256' in plan:assert plan['masterSHA256']==profile['masterSHA256']
    apk=Path('/prev/inputs')/reg/'game.apk'
    assert digest(apk)==profile['apkSHA256']
    m=plan['metadata']
    with zipfile.ZipFile(apk) as z: data=bytearray(z.read(m['path']))
    assert hashlib.sha256(data).hexdigest()==m['sourceSHA256']==profile['metadataSHA256']
    for e in m['edits']:
        offset=e['offset']; replace=bytes.fromhex(e['bytes'])
        assert 0<=offset<=len(data)-len(replace)
        data[offset:offset+len(replace)]=replace
    assert hashlib.sha256(data).hexdigest()==m['patchedSHA256']
    tmp=top/('prepare-'+reg)
    tmp.mkdir(exist_ok=False)
    stage(apk,tmp,bytes(data),linux=False,japanese=reg=='jp')
    src=kit/'release'
    for lic in ('grpc','firebase'):shutil.copytree(src/'licenses'/lic,tmp/'licenses'/lic)
    names=src/'game/unity-common-strings.json'
    if names.exists():shutil.copyfile(names,tmp/'game'/names.name)
    assert digest(tmp/'game/WindowsPlayer_Data/Managed/Metadata/global-metadata.dat')==m['patchedSHA256']
    assert digest(tmp/'data/native/libil2cpp.so')==profile['il2cppSHA256']
    assert (tmp/'data/apk-assets/google-services-desktop.json').exists()
    (tmp/'.qa-verified').write_text(m['patchedSHA256'])
    tmp.rename(ready)
    print(reg,'regional APK matches, patched metadata verified',m['patchedSHA256'][:12],'ready')

from pathlib import Path
import sys,xml.etree.ElementTree as ET,zipfile,base64
r=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(r/'reincomp/build/native_player'))
from checkpoint_prefs import save_entries,text,WINDOW_KEYS
reg,slot=sys.argv[1:]
slot=Path(slot).resolve(strict=True)
assert slot.parent==r/'private-tests'/reg
prev={'global':'run-g1c','jp':'run-j1b'}[reg]
with zipfile.ZipFile(r.parent/'deps/test-profiles-linux.zip') as z:
 prefs=ET.fromstring(z.read(prev+'/home/.config/unity3d/unknown/unknown/prefs'))
 entries={}
 for e in prefs:
  key=e.attrib['name']
  if key.startswith(WINDOW_KEYS) or e.attrib['type']!='string': continue
  entries[key]=b'\x01'+text(base64.b64decode(e.text or '',validate=True).decode('utf8'))
 assert 'PlayerRegistrations' in entries and 'already_play_flag' in entries
 server=slot/('.bunker-player-jp' if reg=='jp' else '.bunker-player')/'data/server'
 for n in ['auth.db','auth.key']:
  with (server/n).open('xb') as out: out.write(z.read(prev+'/data/save/'+n))
 (server/'skip_startup.conf').write_text('enabled=on\nskip_news=on\nhide_roulette=on\n')
 save_entries(entries,slot/'qa-prefs.bin')
 print('Loaded private QA checkpoint preferences',reg,len(entries))
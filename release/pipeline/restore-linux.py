from pathlib import Path
import sqlite3, zipfile,sys,shutil
folder=Path(sys.argv[1]).resolve()
assert str(folder).startswith('/build/@RUN@/run-')
reg,kind=sys.argv[2:]
prev=('run-j1b' if reg=='jp' else 'run-g1c')
q=folder/'data/save'
where=folder/'home/.config'
p='unity3d/unknown/unknown/prefs'
with zipfile.ZipFile('/r/deps/test-profiles-linux.zip') as z:
 for name in ('auth.db','auth.key','game.db','game.db-wal'):
  src=prev+'/data/save/'+name
  if src in z.namelist(): (q/name).write_bytes(z.read(src))
 prefs=z.read(prev+'/home/.config/'+p)
 for f in ([where/p,where/'reincomp-jp'/p] if reg=='jp' else [where/p]):
  f.parent.mkdir(parents=True,exist_ok=True)
  f.write_bytes(prefs)
db=sqlite3.connect(q/'game.db')
assert db.execute('pragma quick_check').fetchone()==('ok',)
assert db.execute('select is_current_progress from user_portal_cage where user_id=1').fetchone()==(1,)
db.close()
print('Restored regional gameplay QA checkpoint')
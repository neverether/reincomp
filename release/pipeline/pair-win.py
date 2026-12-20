import sys,sqlite3,shutil
from pathlib import Path
r=Path(__file__).resolve().parents[1]
reg,run=sys.argv[1:]
assert reg in ('global','jp') and run.isalnum()
slot=r/'private-tests'/reg/run
p=slot/('.bunker-player-jp' if reg=='jp' else '.bunker-player')/'data/server/game.db'
assert p.resolve()==p and p.is_file() and (slot/'source.sha256').is_file()
assert not Path(str(p)+'-wal').exists() or not Path(str(p)+'-wal').stat().st_size
old=sqlite3.connect(p.as_uri()+'?mode=ro',uri=True)
info=old.execute('select uuid from users order by user_id').fetchall()
assert len(info)==2
old.close()
dest=p.with_name('game-paired.db')
assert not dest.exists()
source=sqlite3.connect((r.parent/'deps/menu-checkpoint.db').as_uri()+'?mode=ro',uri=True)
db=sqlite3.connect(dest)
source.backup(db)
source.close()
with db:
 assert db.execute('select count(*) from users').fetchone()==(1,)
 assert db.execute('update users set uuid=? where user_id=1',info[1]).rowcount==1
 assert db.execute('pragma quick_check').fetchone()==('ok',)
 assert db.execute('select current_quest_flow_type,saved_ctx_active from user_main_quest').fetchone()==(1,0)
db.close()
backup=slot/'first-test-save'
backup.mkdir()
for name in ['game.db-shm','game.db-wal','game.db']:
 f=p.with_name(name)
 if f.exists(): f.rename(backup/name)
dest.rename(p)
print('One-player checkpoint paired to the local test installation')
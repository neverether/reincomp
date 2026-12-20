from pathlib import Path
import sys,sqlite3,datetime
reg,run=sys.argv[1:]
r=Path(__file__).resolve().parents[1]
assert reg in ['jp','global'] and run.isalnum()
slot=r/'private-tests'/reg/run
p=slot/('.bunker-player-jp' if reg=='jp' else '.bunker-player')/'data'
assert p==p.resolve() and (slot/'source.sha256').is_file()
kit=r/('japanese/work-jp/site/windows-jp' if reg=='jp' else 'releases/@VERSION@/work/site/windows')
sys.path.insert(0,str(kit))
from qa_unpacked import unpack_tables
master=unpack_tables((p/'import-master.bin.e').read_bytes(),['m_dokan'])
now=int(datetime.datetime.now().timestamp()*1000)
active={d[0] for d in master['m_dokan'] if d[3]<=now<d[4]}
db=sqlite3.connect((p/'server/game.db').as_uri()+'?mode=rw',uri=True)
assert db.execute('select count(*) from users').fetchone()==(1,)
assert db.execute('select current_quest_flow_type,saved_ctx_active from user_main_quest').fetchone()==(1,0)
with db:
 db.executemany('insert or ignore into user_dokan_confirmed values(1,?)',[(v,) for v in sorted(active)])
 assert db.execute('pragma quick_check').fetchone()==('ok',)
db.close()
print('Prepared returning QA player with',len(active),'current announcements already seen')
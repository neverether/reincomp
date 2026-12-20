# Only mark the destination of this disposable game's next login.
import sys, sqlite3, pathlib
p=pathlib.Path(sys.argv[1]).resolve(strict=True)
assert p.name=='game.db' and ('private-tests' in p.parts or (str(p).startswith('/build/run-') and p.parent.name=='save'))
c=sqlite3.connect(p)
assert c.execute('pragma quick_check').fetchone()==('ok',)
assert c.execute('select count(*) from users').fetchone()==(1,)
assert c.execute('select current_quest_flow_type,saved_ctx_active from user_main_quest').fetchone()==(1,0)
with c:
 assert c.execute('update user_portal_cage set is_current_progress=1 where user_id=1').rowcount==1
c.close()
print('Isolated one-user Portal Cage checkpoint ready')
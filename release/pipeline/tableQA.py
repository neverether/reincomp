from pathlib import Path
import sys,json,hashlib
reg,kit,data=sys.argv[1:]
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,kit)
from master_digest import table_digest
p=json.loads((root/'reincomp/game/regions.json').read_bytes())[reg]
d=Path(data)
original=(d/'original-master.bin.e').read_bytes()
master=(d/'import-master.bin.e').read_bytes()
assert hashlib.sha256(original).hexdigest()==p['masterSHA256']
assert table_digest(master)==p['masterTablesSHA256']
print('Original digest and all patched tables match',reg,p['masterTablesSHA256'][:16])

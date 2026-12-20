from pathlib import Path
import sys,json,os,datetime
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'japanese/work-jp/site/windows-jp'))
from master_digest import *
def unpack_tables(master,keys):
    data=unpad(AES.new(bytes.fromhex(DEFAULT_KEY),AES.MODE_CBC,bytes.fromhex(DEFAULT_IV)).decrypt(master),16)
    stream=msgpack.Unpacker(raw=False,strict_map_key=False)
    stream.feed(data);toc=next(stream);start=stream.tell()
    r={}
    for name in keys:
        off,size=toc[name];part=data[start+off:start+off+size]
        val=msgpack.unpackb(part,raw=False,strict_map_key=False)
        if isinstance(val,msgpack.ExtType):
            length,block=read_lz4_ext_header(val.data)
            val=msgpack.unpackb(lz4.block.decompress(block,uncompressed_size=length),raw=False,strict_map_key=False)
        r[name]=val
    return r
def read(reg):
    path=Path(os.environ['TOP'])/'profiles'/reg/'assets/assets/release'
    return unpack_tables(next(path.glob('*.bin.e')).read_bytes(),['m_dokan','m_dokan_content_group','m_dokan_text'])
if __name__=="__main__":
    for reg in ('jp','global'):
        d=read(reg)
        today=int(datetime.datetime.now().timestamp()*1000)
        dok=d['m_dokan']
        acts=[r for r in dok if r[3]<=today<r[4]]
        print(reg,len(dok),len(acts),'selected (first, last)',dok[:1],dok[-1:])
        print('Active',[(r[0],r[1],r[5]) for r in acts[:17]])
        for r in dok:
            if r in acts or r[0] in [310,311,172]:
                print(r[0],[(g[2],g[3]) for g in d['m_dokan_content_group'] if g[0]==r[5]][:4])

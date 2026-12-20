"""Run the packaged Windows launcher on a private QA desktop. No input to the interactive desktop."""
import os, sys, ctypes as C, time, json, subprocess, socket, hashlib, struct, uuid
from ctypes import wintypes as W
from pathlib import Path
R=Path(__file__).resolve().parents[1]
reg,run=sys.argv[1:3]
assert reg in ('global','jp') and run.replace('-','').isalnum()
jp=reg=='jp'
slot=R/'private-tests'/reg/run
root=slot/('.bunker-player-jp' if jp else '.bunker-player')
data=root/'data'
exe=slot/('Nier Reincarnation JP.exe' if jp else 'Nier Reincarnation.exe')
profile=json.loads((data/'launcher.json').read_bytes())
assert not profile['updates'] and (slot/'source.sha256').is_file()
assert (data/'assets/assets/revisions/0/list.bin').is_file()
port=profile['assetPort']
for p in (port,port-77,port-5080):
 with socket.socket() as s: s.bind(('127.0.0.1',p))
salt=str(uuid.uuid4())[:8]
qa=slot/('run-'+salt)
qa.mkdir()
print('QA directory',qa,flush=True)
route=sys.argv[3] if len(sys.argv)>3 else 'Quest'
assert route in ('Bootstrap','Portal','Quest','All','Gacha','Menu','SummonRates','Subquests')
image=qa/'screen.png'
os.environ.update(REINCOMP_BENCH_PROFILE='release-'+reg+'-'+salt,
                  REINCOMP_ROUTE_CHECKPOINT='1',REINCOMP_NATIVE_CAPTURE='1', REINCOMP_CHECKPOINT_PREFS=str(slot/'qa-prefs.bin'),
                  REINCOMP_OPEN_SCREEN=('Quest' if route in ('Portal','Bootstrap') else route),REINCOMP_SCREEN_CAPTURE_FILE=str(image))
class SI(C.Structure):
 _fields_=[('cb',W.DWORD),('lpReserved',W.LPWSTR),('lpDesktop',W.LPWSTR),('lpTitle',W.LPWSTR),
 ('dwX',W.DWORD),('dwY',W.DWORD),('dwXSize',W.DWORD),('dwYSize',W.DWORD),('dwXCountChars',W.DWORD),('dwYCountChars',W.DWORD),
 ('dwFillAttribute',W.DWORD),('dwFlags',W.DWORD),('wShowWindow',W.WORD),('cbReserved2',W.WORD),('lpReserved2',C.c_void_p),
 ('hStdInput',W.HANDLE),('hStdOutput',W.HANDLE),('hStdError',W.HANDLE)]
class PI(C.Structure):
 _fields_=[('hProcess',W.HANDLE),('hThread',W.HANDLE),('pid',W.DWORD),('tid',W.DWORD)]
u=C.WinDLL('user32',use_last_error=True)
k=C.WinDLL('kernel32',use_last_error=True)
def bind(mod,proc,ret,*args):
 f=getattr(mod,proc); f.restype=ret;f.argtypes=list(args);return f
create=bind(u,'CreateDesktopW',W.HANDLE,W.LPCWSTR,W.LPCWSTR,C.c_void_p,W.DWORD,W.DWORD,C.c_void_p)
closeDesk=bind(u,'CloseDesktop',W.BOOL,W.HANDLE)
createProc=bind(k,'CreateProcessW',W.BOOL,W.LPCWSTR,W.LPWSTR,C.c_void_p,C.c_void_p,W.BOOL,W.DWORD,C.c_void_p,W.LPCWSTR,C.POINTER(SI),C.POINTER(PI))
wait=bind(k,'WaitForSingleObject',W.DWORD,W.HANDLE,W.DWORD)
close=bind(k,'CloseHandle',W.BOOL,W.HANDLE)
procOpen=bind(k,'OpenProcess',W.HANDLE,W.DWORD,W.BOOL,W.DWORD)
query=bind(k,'QueryFullProcessImageNameW',W.BOOL,W.HANDLE,W.DWORD,W.LPWSTR,C.POINTER(W.DWORD))
endProc=bind(k,'TerminateProcess',W.BOOL,W.HANDLE,W.UINT)
winPID=bind(u,'GetWindowThreadProcessId',W.DWORD,W.HWND,C.POINTER(W.DWORD))
post=bind(u,'PostMessageW',W.BOOL,W.HWND,W.UINT,W.WPARAM,W.LPARAM)
cb=C.WINFUNCTYPE(W.BOOL,W.HWND,W.LPARAM)
enum=bind(u,'EnumDesktopWindows',W.BOOL,W.HANDLE,cb,W.LPARAM)
deskname='reincomp-qa-'+salt
desk=create(deskname,None,None,0,0xf01ff,None)
if not desk:raise C.WinError(C.get_last_error())
pi=PI();si=SI();si.cb=C.sizeof(SI);si.lpDesktop=deskname;si.wShowWindow=0;si.dwFlags=1
args=subprocess.list2cmdline([str(exe),'-assets',str(data/'assets'),'-nosound','-fps','30','-render','1280x720'])
players=set()
@cb
def find(hwnd,param):
 pid=W.DWORD();winPID(hwnd,C.byref(pid))
 handle=procOpen(0x1000,False,pid.value)
 if handle:
  buf=C.create_unicode_buffer(32768);n=W.DWORD(len(buf))
  if query(handle,0,buf,C.byref(n)):
   program=Path(buf.value)
   if program==root/'game/WindowsPlayer.exe':
    players.add(pid.value)
    if param:post(hwnd,0x10,0,0)
   elif param and (program==exe or program.is_relative_to(root)):post(hwnd,0x10,0,0)
  close(handle)
 return True
# -nosound leaves the Windows player with an open audio session: mute it for the whole test.
quiet=subprocess.Popen(['pwsh','-NoProfile','-File',str(Path(__file__).with_name('mute-audio.ps1')),'-Root',str(slot)],
                       stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,creationflags=0x08000000)
try:
 if not createProc(str(exe),C.create_unicode_buffer(args),None,None,False,0x08000000,None,str(slot),C.byref(si),C.byref(pi)):raise C.WinError(C.get_last_error())
 close(pi.hThread)
 target=image if route!='All' else qa/'screen-Menu.png'
 if route=='Portal':target=root/'game/bridge-native.png'
 start=time.monotonic()
 begin=time.time()-2
 print('Isolated launcher',pi.pid,flush=True)
 arrived=False
 while time.monotonic()-start<510:
  if wait(pi.hProcess,1000)==0:break
  enum(desk,find,0)
  if route=='Bootstrap':
   server=data/'server.log'
   if server.is_file() and b'DataService/GetUserData OK' in server.read_bytes():
    time.sleep(5)
    arrived=True
    print("Saved local test registration",flush=True)
    break
  if target.is_file() and target.stat().st_size>10000 and target.stat().st_mtime>=begin:
   time.sleep(2)
   raw=target.read_bytes()
   assert raw.startswith(b'\x89PNG') and b'IEND' in raw[-16:]
   if route=='Portal':
    logs=[x for x in [root/'game/frame-state.log',root/'data/frame-state.log',root/'frame-state.log',slot/'frame-state.log'] if x.is_file() and x.stat().st_mtime >= begin]
    if not any(b'bg005001' in x.read_bytes() for x in logs):continue
    image.write_bytes(raw)
    print('Portal Cage scene verified', flush=True)
   print('Captured',route,struct.unpack('>II',raw[16:24]),'in',round(time.monotonic()-start,1),'seconds',flush=True)
   arrived=True
   break
  if (qa/'stop').exists():break
 assert arrived, 'The check did not reach the requested screen. Review private test logs.'
 print('Player IDs on QA desktop',sorted(players))
 for logname in ('player.log','game.log','server.log','frame-state.log'):
  log=data/logname
  if log.is_file():print(logname,log.stat().st_size)
finally:
 if pi.hProcess:
  enum(desk,find,1)
  if wait(pi.hProcess,17000)!=0:
   for pid in players:
    proc=procOpen(0x1001,False,pid)
    if proc:
     buf=C.create_unicode_buffer(32768);n=W.DWORD(len(buf))
     if query(proc,0,buf,C.byref(n)) and Path(buf.value)==root/'game/WindowsPlayer.exe':endProc(proc,0)
     close(proc)
   if wait(pi.hProcess,12000)!=0:
    endProc(pi.hProcess,1)
    print('Forced an isolated QA launcher to exit')
  close(pi.hProcess)
 closeDesk(desk)
 quiet.kill()

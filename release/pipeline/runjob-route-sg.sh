set -euo pipefail
export N=/r/@RUN@
set -eu
label=sg
cd /build/@RUN@
for i in {1..210};do
 if test -s "run-$label/player.pid";then break;fi
 if grep -q '^FAILED' "$N/log/$label.log" 2>/dev/null;then exit 1;fi
 sleep 5
done
cd "run-$label"
. ./x.env
export PATH=/build/env/bin:$PATH
python -Bu - "$N" "$label" <<'PY'
import time,os,sys,subprocess
from pathlib import Path
from PIL import Image,ImageStat,ImageChops,ImageGrab
base=Path(sys.argv[1])
label=sys.argv[2]
folder=Path('log')/('qa-'+label)
out=base/folder
def see(name,x,y):
 r=Image.open(base/'pre29'/folder/(name+'.png')).convert('RGB')
 end=time.time()+240
 best=255
 while time.time()<end:
  im=ImageGrab.grab(xdisplay=os.environ['DISPLAY']).convert('RGB')
  assert im.size==r.size==(1280,720)
  if im.getbbox():
   mean=ImageStat.Stat(ImageChops.difference(r,im)).mean
   if max(mean)<best:
    best=max(mean)
    im.save(out/'active.png')
   if max(mean)<7.5:
    print(time.strftime('%H:%M:%S'),label,name,'verified', [round(v,3) for v in mean])
    im.save(out/(name+'.png'))
    if x:
     subprocess.run(['xdotool','search','--onlyvisible','--name','Nier Reincarnation','windowfocus'],check=True)
     subprocess.run(['xdotool','mousemove',str(x),str(y),'sleep','.3','mousedown','1','sleep','.3','mouseup','1'],check=True)
    return
  time.sleep(2)
 raise RuntimeError('Manual inspection needed for '+name+' '+str(best))
see('title',640,648)
see('download',778,554)
see('dialog',0,0)
PY
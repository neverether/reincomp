set -euo pipefail
export TOP=/build/@RUN@ R=/r/@RUN@ h=/r/@RUN@/log D=/build/@RUN@/desk B=/build/@RUN@/b
export PATH=/build/env/bin:/build/go/bin:/build/node-v22.14.0-linux-x64/bin:$HOME/.cargo/bin:/usr/lib/llvm-18/bin:$PATH
export GOTOOLCHAIN=local GOMAXPROCS=4 GOWORK=off PYTHONDONTWRITEBYTECODE=1
cd "$D"
ulimit -c 0
reg=$1
kind=$2
label=$3
[[ "$reg" == global || "$reg" == jp ]] && [[ "$kind" == stage || "$kind" == runtime ]] && [[ "$label" =~ ^[A-Za-z0-9-]+$ ]] || exit 21
dir=/build/@RUN@/run-$label
logs=/r/@RUN@/log/qa-$label
mkdir "$dir" "$logs"
offset=33100; display=145
if [[ "$reg" == jp ]];then offset=33600;display=146;fi
if [[ "$kind" == runtime ]];then display=$((display+2));offset=$((offset+300));fi
for port in 8003 8080 3000;do if ss -Hlt "sport = :$((port+offset))" |grep -q .;then echo "Port is taken";exit 1;fi;done
export DISPLAY=:$display XAUTHORITY="$dir/x.auth"
touch "$XAUTHORITY";chmod 600 "$XAUTHORITY";xauth -f "$XAUTHORITY" add "$DISPLAY" . "$(openssl rand -hex 16)"
export HOME="$dir/home" XDG_CONFIG_HOME="$dir/home/.config" XDG_CACHE_HOME="$dir/home/.cache" XDG_RUNTIME_DIR="$dir/home/run"
mkdir -pm700 "$HOME" "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME" "$XDG_RUNTIME_DIR"
unset WAYLAND_DISPLAY XDG_SESSION_TYPE SESSION_MANAGER DBUS_SESSION_BUS_ADDRESS
export LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=4 GALLIUM_THREAD=0 MESA_SHADER_CACHE_DISABLE=false
export GDK_BACKEND=x11 SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy
export REINCOMP_BUNKER_PORT_OFFSET="$offset" REINCOMP_LOCAL_STORIES=1 REINCOMP_DESKTOP_BUNDLES=1 REINCOMP_MUTE_AUDIO=1 REINCOMP_MOD_BUNDLES="" REINCOMP_TARGET_FPS=30 REINCOMP_UPSCALER=""
printf 'export DISPLAY=%q XAUTHORITY=%q\n' "$DISPLAY" "$XAUTHORITY" >"$dir/x.env"
Xvfb "$DISPLAY" -screen 0 1280x720x24 -nolisten tcp -noreset -auth "$XAUTHORITY" >"$logs/display.log" 2>&1 &
xp=$!;gp=;bp=;lp=
cleanup(){
 trap - EXIT INT TERM HUP
 for p in "$gp" "$lp";do if [[ "$p" ]];then kill -TERM "$p" 2>/dev/null || :;fi;done
 if [[ "$bp" ]];then kill -INT "$bp" 2>/dev/null || :;fi
 sleep 2
 kill "$xp" 2>/dev/null || :
}
trap cleanup EXIT INT TERM HUP
for i in {1..45};do xrandr >/dev/null 2>&1 && break; sleep .3;done
xrandr|head -3
cp -a "$TOP/profiles/$reg" "$dir/data"
data="$dir/data"
printf 'enabled=on\nhide_roulette=on\n' > "$data/save/skip_startup.conf"
python /r/@RUN@/src/restore-linux.py "$dir" "$reg" "$kind"
if [[ "$kind" == stage ]];then
 player="$TOP/stage-$reg"
 export REINCOMP_INSTALL_ROOT="$player" REINCOMP_PLAYER_DATA="$data"
 export REINCOMP_DISPLAY_FILE="$data/display-state" REINCOMP_VIEW_STATE="$data/bunker-view.json"
 cd "$player"
 "$TOP/qa-tools/bunker-server" -data "$data/save" -assets "$data/assets" -port-offset "$offset" > "$logs/server.log" 2>&1 &
 bp=$!
 for i in {1..180};do if grep -q 'Local server ready:' "$logs/server.log";then break;fi;kill -0 "$bp" || break;sleep .25;done
 grep 'Local server ready:' "$logs/server.log" || { tail -4 "$logs/server.log"|cut -c1-140;exit 2; }
 ./Reincarnation.x86_64 -force-glcore -screen-width 1280 -screen-height 720 -screen-fullscreen 0 -logFile "$dir/player.log" -nosound > "$logs/game.log" 2>&1 &
 gp=$!
else
 player="$TOP/site-$reg"
 state=.reincomp;if [[ "$reg" == jp ]];then state=.reincomp-jp;fi
 data="$player/$state"
 test -e "$player/Play.sh"
 mkdir -p "$data"
 test ! -e "$data/save" && test ! -e "$data/resources"
 cp -a "$dir/data/save" "$data/save"
 cp -a "$dir/data/assets" "$data/resources"
 printf '{"updates":false,"autoInstall":false,"assetPort":%s,"newDesign":true}\n' "$((offset+8080))" > "$data/launcher.json"
 cd "$player"
 ./Play.sh --no-launcher -- -screen-width 1280 -screen-height 720 -screen-fullscreen 0 -nosound > "$logs/launcher.log" 2>&1 &
 lp=$!
 for i in {1..560}; do
   kill -0 "$lp" 2>/dev/null || break
   for p in $(pgrep -P "$lp" || :);do
     path=$(readlink /proc/"$p"/exe || :)
     if [[ "$path" == "$data/"*"/Reincarnation.x86_64" ]]; then gp=$p;break 2;fi
   done
   sleep .5
 done
 if [[ -z "$gp" ]]; then tail -6 "$logs/launcher.log"|cut -c1-128;exit 3;fi
 ln -s "$data/player.log" "$dir/player.log"
fi
echo "Started isolated player $gp on display $DISPLAY"
printf '%s\n' "$gp" >"$dir/player.pid"
for i in {1..2400};do
 if [[ -e "$dir/stop" ]]; then echo 'Ending QA session on request'; exit 0;fi
 if ! kill -0 "$gp" 2>/dev/null;then echo 'Player exited'; tail -9 "$dir/player.log"|cut -c1-160;exit 4;fi
 if (( i % 30 == 0 ));then python /r/src/capture.py "$logs/frame.png" || true;fi
 sleep 1
done
exit 5
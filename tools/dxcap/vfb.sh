#!/usr/bin/env bash
# tools/dxcap.sh's runs, several in a row, on one display of their own: an
# Xvfb started here, never the desktop's, so no window opens there and the
# machine stays free (docs/DEVELOPMENT.md, The display). Either engine draws
# on it, the original under Wine and DXEngine alike, by Mesa's CPU drivers --
# an Xvfb has no GPU -- and their shots compare as on any one display.
#
#   tools/dxcap/vfb.sh <file of runs>
#
# The file names one run a line, "<name> | <VAR=value ...> | <dxcap.sh's
# words>", a line that begins with # passed over:
#
#   orig-d3d | DXCAP_WINDOW=1024x768 DXCAP_RENDERER=D3D | original FarConsole 75
#   dxe-vk   | DXCAP_WINDOW=1024x768 DXCAP_SETTINGS=tools/dxcap/lavapipe-settings.json | dxe FarConsole 01_NYC_UNATCOIsland.dx 90
#
# A dxe run names a Settings.json that asks for the CPU driver (CPUDriver:
# lavapipe-settings.json, llvmpipe-settings.json) or the software device's
# (software-settings.json): without one each GPU device counts Mesa's CPU
# driver as not starting. An original run's console travels by itself: give it
# no DXCAP_MISSION_MAP with ".dx", a console's TargetMap being the map's name
# alone. Each run's name, folder and exit go to <file>.out, a line each, and
# its output to <file>.<name>.log; this script's exit is the number of runs
# that did not end 0.
#
#   VFB_WATCH=<secs>  the display's root window saved every <secs> s of a run
#                     into <file>.<name>.watch/, with the windows there: what
#                     a run that keeps no shot was showing (ImageMagick's
#                     import, xwininfo)
#   VFB_WM=<command>  a window manager started on the display first, for a
#                     run that wants one; neither engine does
#
# Wants Xvfb, and Mesa's lavapipe and llvmpipe.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DXE="$(cd "$HERE/../.." && pwd)"
R="${DX_ROOT:-$(cd "$DXE/.." && pwd)}"
RUNS="$R/build/dxcap/runs"
OUT="$R/build/dxcap/vfb"
say() { printf '%s\n' "$*"; }

[ $# -eq 1 ] && [ -f "$1" ] || { sed -n '2,8p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 2; }
list="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
command -v Xvfb > /dev/null || { say "vfb.sh: no Xvfb"; exit 1; }
mkdir -p "$OUT"
desk="${DISPLAY:-}"

# Xvfb names a free display itself; a screen larger than any run's window,
# its RandR off so that full screen there switches nothing
: > "$OUT/display"
Xvfb -displayfd 1 -screen 0 1280x1024x24 -extension RANDR -nolisten tcp > "$OUT/display" 2> "$OUT/xvfb.log" &
XVFB_PID=$!
WM_PID=""
trap '[ -z "$WM_PID" ] || kill "$WM_PID" 2>/dev/null; kill "$XVFB_PID" 2>/dev/null; wait 2>/dev/null' EXIT
tries=0
while [ ! -s "$OUT/display" ] && [ "$tries" -lt 50 ]; do
    sleep 0.1
    tries=$((tries + 1))
done
[ -s "$OUT/display" ] || { say "vfb.sh: Xvfb gave no display"; cat "$OUT/xvfb.log"; exit 1; }
d=":$(< "$OUT/display")"
[ "$d" != "$desk" ] || { say "vfb.sh: $d is the desktop's display"; exit 1; }

if [ -n "${VFB_WM:-}" ]; then
    # shellcheck disable=SC2086
    DISPLAY="$d" WAYLAND_DISPLAY="" $VFB_WM > "$OUT/wm.log" 2>&1 &
    WM_PID=$!
    sleep 2
    kill -0 "$WM_PID" 2>/dev/null || say "vfb.sh: the window manager did not stay -- $(tail -3 "$OUT/wm.log" | tr '\n' ' ' | cut -c1-300)"
fi

# A run's display is this one alone: the desktop's are not named
unset DISPLAY WAYLAND_DISPLAY SDL_VIDEODRIVER
export DXCAP_DISPLAY="$d"
say "the display: $d (Xvfb, pid $XVFB_PID)"

# trim <text>: without the blanks around it, a quoted value's own kept
trim() {
    local s="$1"
    s="${s#"${s%%[![:space:]]*}"}"
    s="${s%"${s##*[![:space:]]}"}"
    printf '%s' "$s"
}

# newest: the newest run's folder
newest() { find "$RUNS" -mindepth 1 -maxdepth 1 -type d -printf '%T@ %p\n' 2>/dev/null | sort -n | tail -1 | cut -d' ' -f2-; }

# watch_root <folder> <secs>: the root window saved every <secs> s, and the
# windows there listed. import is given the root by name, so it waits for no
# click and holds no pointer grab (docs/DEVELOPMENT.md, Running the original).
watch_root() {
    local dir="$1" every="$2" n=0
    mkdir -p "$dir"
    while :; do
        sleep "$every"
        n=$((n + 1))
        DISPLAY="$d" timeout 5 import -silent -window root "$dir/$(printf '%03d' "$n").png" 2>> "$dir/watch.log" || true
        { say "-- sample $n, $(date +%H:%M:%S)"; DISPLAY="$d" xwininfo -root -tree 2>/dev/null | grep -E '^ +0x' | head -12; } >> "$dir/watch.log"
    done
}

bad=0
: > "$list.out"
cd "$DXE" || exit 1
while IFS='|' read -r name envs words; do
    name="${name//[[:space:]]/}"
    [ -n "$name" ] || continue
    case "$name" in \#*) continue ;; esac
    envs="$(trim "$envs")"
    words="$(trim "$words")"
    say "== $name, $(date +%H:%M:%S): $envs tools/dxcap.sh $words"
    wpid=""
    if [ -n "${VFB_WATCH:-}" ]; then
        watch_root "$list.$name.watch" "$VFB_WATCH" &
        wpid=$!
    fi
    # shellcheck disable=SC2086
    (
        [ -z "$envs" ] || eval "export $envs"
        tools/dxcap.sh $words
    ) > "$list.$name.log" 2>&1 < /dev/null
    rc=$?
    [ -z "$wpid" ] || { kill "$wpid" 2>/dev/null; wait "$wpid" 2>/dev/null; }
    run="$(newest)"
    say "$name $run $rc" >> "$list.out"
    say "   exit $rc; run $run"
    say "   $(tail -4 "$list.$name.log" | tr '\n' ' ' | cut -c1-400)"
    [ "$rc" = 0 ] || bad=$((bad + 1))
done < "$list"
say "done, $(date +%H:%M:%S): $bad run(s) did not end 0"
exit "$bad"

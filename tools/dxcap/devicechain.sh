#!/usr/bin/env bash
# Which device draws where the one chosen does not start (docs/ENGINE.md,
# Which device draws; DXEngine/RenderDeviceChain.h): the chain checked apart
# from the engine, then run for real on a display with no GPU -- an Xvfb of
# this script's own, where Mesa's CPU drivers are all there is, which each GPU
# device counts as not starting unless one is asked for (CPUDriver). Each run
# is ProveConsole's on Liberty Island, two shots and an exit, its log read and
# its shots looked at for a picture; none is compared with the original's, so
# no run wants the desktop's display.
#
#   tools/dxcap/devicechain.sh [<case>...]
#
#   table    tools/dxcap/devicechain_check.cpp: the chain for each device
#            chosen, what starting it logs and returns, a throw of the
#            log's own at each of its lines and a start's throw that is no
#            std::exception among it
#   chain    Vulkan chosen, no CPU driver asked for: the Vulkan device does
#            not start, nor the GL device in its place, and the software
#            device draws
#   gl       Vulkan chosen, a CPU driver asked for and Vulkan's drivers
#            hidden (VK_DRIVER_FILES): the GL device draws in its place
#   vulkan   Vulkan chosen, a CPU driver asked for: it draws, nothing tried
#            in its place
#   named    the GL device chosen, no CPU driver asked for: the software
#            device in its place, the Vulkan device not tried
#   software the software device chosen: it draws, with its own settings,
#            nothing said to have not started
#   noddraw  chain's, full screen in the ini and -noddraw on the command
#            line: the software device, drawing in a GPU device's place, in
#            a window
#   noddraw-gl  gl's, so: the GL device is not the software device, and
#            stays full screen
#   nohard   vulkan's with -nohard on the command line: the software device
#            alone, with WindowedRenderDevice's settings, the Vulkan device
#            not tried
#
# Wants g++, Xvfb, and Mesa's lavapipe and llvmpipe; DXCAP_ENGINE names
# another build than linux-x86_64's and DXCAP_BACKEND the window's backend
# (tools/dxcap.sh). On an x86 PC the GL in Vulkan's place is desktop OpenGL;
# an ARM build's is OpenGL ES, which the table checks where it is built for
# one and a handheld runs; a build never run where it is made proves its own
# as the check compiles for it, DEVICECHAIN_GL naming its GL, which this
# script's table does not (devicechain_check.cpp).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DXE="$(cd "$HERE/../.." && pwd)"
R="$(cd "$DXE/.." && pwd)"
RUNS="$R/build/dxcap/runs"
OUT="$R/build/dxcap/devicechain"
SECS="${DEVICECHAIN_SECS:-90}"
MAP=01_NYC_UNATCOIsland.dx
bad=0
say() { printf '%s\n' "$*"; }

mkdir -p "$OUT"
cases=("$@")
[ ${#cases[@]} -gt 0 ] || cases=(table chain gl vulkan named software noddraw noddraw-gl nohard)

# settings <file> <type> <cpu driver: true|false>: a Settings.json of
# lavapipe-settings.json's, that device named
settings() {
    python3 -I "$HERE/devicechain.py" settings "$HERE/lavapipe-settings.json" "$1" "$2" "$3"
}

# has <log> <words>, hasnt <log> <words>: a line of the log with them, or none
has() { grep -a -q -F -- "$2" "$1" || { say "  BAD: no line with \"$2\""; return 1; }; }
hasnt() { ! grep -a -q -F -- "$2" "$1" || { say "  BAD: a line with \"$2\": $(grep -a -m1 -F -- "$2" "$1" | cut -c1-160)"; return 1; }; }

XVFB_PID=""
DISPLAY_FILE="$OUT/display"
start_display() {
    [ -z "$XVFB_PID" ] || return 0
    command -v Xvfb > /dev/null || { say "devicechain.sh: no Xvfb"; exit 1; }
    : > "$DISPLAY_FILE"
    # A screen of the runs' size, so that full screen there switches nothing
    Xvfb -displayfd 1 -screen 0 640x480x24 -extension RANDR -nolisten tcp > "$DISPLAY_FILE" 2> "$OUT/xvfb.log" &
    XVFB_PID=$!
    local tries=0
    while [ ! -s "$DISPLAY_FILE" ] && [ "$tries" -lt 50 ]; do
        sleep 0.1
        tries=$((tries + 1))
    done
    [ -s "$DISPLAY_FILE" ] || { say "devicechain.sh: Xvfb gave no display"; cat "$OUT/xvfb.log"; exit 1; }
    # The run's display is this one alone: the desktop's are not named
    DXCAP_DISPLAY=":$(< "$DISPLAY_FILE")"
    export DXCAP_DISPLAY
    unset DISPLAY WAYLAND_DISPLAY SDL_VIDEODRIVER
}
trap '[ -z "$XVFB_PID" ] || { kill "$XVFB_PID" 2>/dev/null; wait "$XVFB_PID" 2>/dev/null; }' EXIT

# newest: the newest run's folder's name
newest() { find "$RUNS" -mindepth 1 -maxdepth 1 -type d -printf '%T@ %f\n' 2>/dev/null | sort -n | tail -1 | cut -d' ' -f2-; }

# run <case> <type> <cpu driver> [<VAR=value>...]: a run on those settings,
# its folder in DIR and its engine's log in LOG; dxcap.sh ends a run whose
# device gave way to another as failed, which here is the case
DIR=""
LOG=""
run() {
    local name="$1" kind="$2" cpu="$3"
    shift 3
    start_display
    settings "$OUT/$name-settings.json" "$kind" "$cpu"
    local before after
    before="$(newest)"
    (cd "$DXE" && env "$@" DXCAP_SETTINGS="$OUT/$name-settings.json" DXCAP_WINDOW=640x480 \
        tools/dxcap.sh dxe ProveConsole "$MAP" "$SECS") > "$OUT/$name.out" 2>&1
    after="$(newest)"
    DIR="$RUNS/$after"
    LOG="$DIR/engine.log"
    if [ -z "$after" ] || [ "$after" = "$before" ] || [ ! -f "$LOG" ]; then
        say "  BAD: no run made (see $OUT/$name.out)"
        DIR=/dev/null
        LOG=/dev/null
        return 1
    fi
    say "  $DIR"
}

# drew: the run's game drawn and ended by its console -- its two shots there,
# neither nearly black, its exit clean and no error of the engine's
drew() {
    local rc shots
    rc="$(cat "$DIR/exit" 2>/dev/null)"
    [ "$rc" = 0 ] || { say "  BAD: the run's exit ${rc:-unknown}, not 0"; return 1; }
    shots="$(find "$DIR" -maxdepth 1 -name 'Shot*.bmp' | wc -l)"
    [ "$shots" = 2 ] || { say "  BAD: $shots shots, not 2"; return 1; }
    python3 -I "$HERE/devicechain.py" lit "$DIR"/Shot*.bmp || { say "  BAD: a shot nearly black"; return 1; }
    hasnt "$LOG" "DXEngine error"
}

for c in "${cases[@]}"; do
    say "$c"
    ok=1
    case "$c" in
        table)
            if g++ -std=c++20 -Wall -Wextra -Werror -I "$DXE/DXEngine" -o "$OUT/devicechain_check" "$HERE/devicechain_check.cpp" > "$OUT/table.out" 2>&1 &&
                "$OUT/devicechain_check" >> "$OUT/table.out" 2>&1; then
                :
            else
                sed 's/^/  /' "$OUT/table.out" | head -40
                ok=0
            fi
            ;;
        chain)
            run chain Vulkan false || ok=0
            has "$LOG" "The Vulkan device did not start (" || ok=0
            has "$LOG" "): the GL device is tried in its place" || ok=0
            has "$LOG" "), nor the GL device in its place (" || ok=0
            has "$LOG" "): the software device draws in its place" || ok=0
            has "$LOG" "The software device with WindowedRenderDevice's settings" || ok=0
            has "$LOG" "Software device: " || ok=0
            hasnt "$LOG" "draws in the Vulkan device's place" || ok=0
            drew || ok=0
            ;;
        gl)
            run gl Vulkan true VK_DRIVER_FILES=/nonexistent/none.json VK_ICD_FILENAMES=/nonexistent/none.json || ok=0
            has "$LOG" "The Vulkan device did not start (" || ok=0
            has "$LOG" "): the GL device is tried in its place" || ok=0
            has "$LOG" "The GL device draws in the Vulkan device's place" || ok=0
            has "$LOG" "GLDrv: llvmpipe" || ok=0
            hasnt "$LOG" "the software device draws in its place" || ok=0
            hasnt "$LOG" "Software device: " || ok=0
            drew || ok=0
            ;;
        vulkan)
            run vulkan Vulkan true || ok=0
            has "$LOG" "Vulkan device: llvmpipe" || ok=0
            hasnt "$LOG" "did not start" || ok=0
            hasnt "$LOG" "in its place" || ok=0
            hasnt "$LOG" "device's place" || ok=0
            drew || ok=0
            ;;
        named)
            run named OpenGL false || ok=0
            has "$LOG" "The GL device did not start (" || ok=0
            has "$LOG" "): the software device draws in its place" || ok=0
            has "$LOG" "The software device with WindowedRenderDevice's settings" || ok=0
            has "$LOG" "Software device: " || ok=0
            hasnt "$LOG" "The Vulkan device" || ok=0
            hasnt "$LOG" "is tried in its place" || ok=0
            hasnt "$LOG" ", nor the " || ok=0
            drew || ok=0
            ;;
        software)
            run software Software false || ok=0
            has "$LOG" "Software device: " || ok=0
            hasnt "$LOG" "did not start" || ok=0
            hasnt "$LOG" "in its place" || ok=0
            hasnt "$LOG" "WindowedRenderDevice's settings" || ok=0
            hasnt "$LOG" "GLDrv:" || ok=0
            hasnt "$LOG" "Vulkan device:" || ok=0
            drew || ok=0
            ;;
        noddraw)
            run noddraw Vulkan false DXCAP_FULLSCREEN=1 DXCAP_FLAGS=-noddraw || ok=0
            has "$LOG" "): the software device draws in its place" || ok=0
            has "$LOG" "-noddraw: the software device in a window" || ok=0
            has "$LOG" "Window: 640x480, in a window" || ok=0
            drew || ok=0
            ;;
        noddraw-gl)
            run noddraw-gl Vulkan true DXCAP_FULLSCREEN=1 DXCAP_FLAGS=-noddraw VK_DRIVER_FILES=/nonexistent/none.json VK_ICD_FILENAMES=/nonexistent/none.json || ok=0
            has "$LOG" "The GL device draws in the Vulkan device's place" || ok=0
            hasnt "$LOG" "-noddraw: the software device in a window" || ok=0
            has "$LOG" "Window: full screen" || ok=0
            drew || ok=0
            ;;
        nohard)
            run nohard Vulkan true DXCAP_FLAGS=-nohard || ok=0
            has "$LOG" "-nohard: the software device" || ok=0
            has "$LOG" "The software device with WindowedRenderDevice's settings" || ok=0
            has "$LOG" "Software device: " || ok=0
            hasnt "$LOG" "did not start" || ok=0
            hasnt "$LOG" "in its place" || ok=0
            hasnt "$LOG" "Vulkan device:" || ok=0
            hasnt "$LOG" "GLDrv:" || ok=0
            drew || ok=0
            ;;
        *)
            say "  BAD: no such case (table, chain, gl, vulkan, named, software, noddraw, noddraw-gl, nohard)"
            ok=0
            ;;
    esac
    if [ "$ok" = 1 ]; then say "  ok"; else bad=$((bad + 1)); fi
done

[ "$bad" = 0 ] || { say "$bad case(s) failed"; exit 1; }
say "all ok"

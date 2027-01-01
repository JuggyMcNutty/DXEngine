#!/usr/bin/env bash
# The mods side by side with the original, each as DXLauncher plays it
# (docs/DEVELOPMENT.md, scripted runs of a mod). The mods are the reference's
# (reference/mods, reference/mods/README.md); each is made a profile of
# DXLauncher's in a scratch home of its own, and both engines run it from
# that profile's inis (tools/dxcap.sh's DXCAP_SOURCE_INI).
#
#   tools/dxcap/mods.sh import            each mod a profile in build/dxcap/mods-home
#   tools/dxcap/mods.sh rando             DXCapture.u compiled against the
#                                         Randomizer's DeusEx.u (build/dxcap-rando)
#   tools/dxcap/mods.sh revcap            compile DXRevCap.u, a console made from Revision's
#   tools/dxcap/mods.sh hxfix             HXFix.u built with HX's HCC (build/hxfix),
#                                         an HX folder with it as its installer
#                                         leaves one (build/hxcoop/HX), its profile
#   tools/dxcap/mods.sh own               Revision's and The Nameless Mod's inis, made from
#                                         their own defaults into build/mods-own/<mod>,
#                                         saves, cache and DXEngine's folder there
#   tools/dxcap/mods.sh side <console> [<secs>] [<mod>...]
#                                         each mod in both engines under that
#                                         console class (IntroConsole, ModStartConsole),
#                                         its shots' pairs in build/mods-side/<console>
#   tools/dxcap/mods.sh coop [<secs>] [original]
#                                         HX's co-op: DXEngine hosting from the
#                                         HXFix profile, a second DXEngine joining
#                                         (or the original's HX.exe under Wine,
#                                         from build/hxfix), on Xvfb :77
#                                         (build/hxcoop/run)
#
# The mods: zodiac, hotelcarone, gmdx, dxrando, transcended, hx, and by name
# alone revision and tnm, which run from a System folder of their own
# (Steam's, gamefiles/Revision; tnm's packages Steam's Workshop item
# 1774011024, TNM_WORKSHOP its folder where it is not found). A side run
# is at 1024x768 (4:3: DXEngine's view wider than 4:3 sees more at the sides,
# by choice) and 60 frames a second, on the desktop's display.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DXE="$(cd "$HERE/../.." && pwd)"
R="$(cd "$DXE/.." && pwd)"
REF="$R/reference/mods"
HOME_DIR="$R/build/dxcap/mods-home"
CLI="$R/deusex-launcher/linux-x86_64/build/linux-x86_64/launcher/dxl-cli"
ENGINE="${DXCAP_ENGINE:-$R/build/linux-x86_64/engine/DXEngine}"
WINE="$HOME/.local/share/Steam/compatibilitytools.d/${DXCAP_PROTON:-Proton-CachyOS Latest}/files/bin/wine"
ALL="zodiac hotelcarone gmdx dxrando transcended hx"
OWN="$R/build/mods-own"
say() { printf '%s\n' "$*" >&2; }
die() { printf 'mods.sh: %s\n' "$*" >&2; exit 1; }

# folder <mod>: the mod's folder under reference/mods
folder() {
    case "$1" in
        zodiac) echo "$REF/Zodiac_Full" ;;
        hotelcarone) echo "$REF/HotelCarone_v1.14m" ;;
        gmdx) echo "$REF/GMDX_v9.0.3" ;;
        dxrando) echo "$REF/DXRando_v3.7.1.12" ;;
        transcended) echo "$REF/Transcended_2025-10-11/Mods/Transcended" ;;
        hx) echo "$REF/HX-0.9.89.4" ;;
        hxcoop) echo "$R/build/hxcoop/HX" ;;
        *) die "no mod $1 ($ALL)" ;;
    esac
}

cli() { DXL_HOME="$HOME_DIR" DXL_ENGINE="$ENGINE" "$CLI" "$@"; }

cmd_import() {
    [ -x "$CLI" ] || die "no dxl-cli at $CLI: build deusex-launcher's linux-x86_64"
    rm -rf "$HOME_DIR"
    mkdir -p "$HOME_DIR/data/dxlauncher/mods"
    cli --game="$R/gamefiles" --import > /dev/null
    local m
    for m in $ALL; do
        ln -s "$(folder "$m")" "$HOME_DIR/data/dxlauncher/mods/$m"
        cli --game="$R/gamefiles" --import --mod="$HOME_DIR/data/dxlauncher/mods/$m" --profile="$m" | grep -v '^\['
    done
    cli --mods | grep -E '^[a-z]|natives|does not play'
}

# DXRevCap.u, the console made from Revision's own (tools/dxcap/Revision),
# compiled in a folder with Revision's System beside the harness's UCC
cmd_revcap() {
    local cap="$R/build/dxcap" rc="$R/build/dxcap-rev" from="$R/gamefiles/Revision/System" f
    [ -f "$cap/System/UCC.exe" ] || die "tools/dxcap.sh setup first"
    [ -f "$from/Revision.u" ] || die "no Revision in gamefiles"
    rm -rf "$rc"
    mkdir -p "$rc/System" "$rc/DXRevCap/Classes"
    cp -a "$cap/System/." "$rc/System/"
    rm -f "$rc"/System/*.u "$rc"/System/DXCap*
    for f in "$cap"/System/*.u; do case "${f##*/}" in DXCap*|DXRev*) ;; *) ln -s "$(readlink -f "$f")" "$rc/System/" ;; esac; done
    for f in "$from"/*.u "$from"/*.dll; do ln -sf "$f" "$rc/System/"; done
    for f in Textures Sounds Music Maps; do ln -sfn "$(readlink -f "$cap/$f")" "$rc/$f"; done
    cp "$HERE"/Revision/Classes/*.uc "$rc/DXRevCap/Classes/"
    python3 -I - "$rc/System/DeusEx.ini" "$from/../" <<'PY'
import re, sys
p, rev = sys.argv[1:]
s = open(p, encoding='latin1', newline='').read()
nl = '\r\n' if '\r\n' in s else '\n'
z = 'Z:' + rev.replace('/', '\\')
paths = ''.join('Paths=%s%s%s' % (z, d, nl) for d in ('Textures\\*.utx', 'Sounds\\*.uax', 'HDTP\\Textures\\*.utx', 'HDTP\\System\\*.u'))
s = re.sub(r'(?m)^(Paths=\.\.\\System)', lambda m: paths + m[1], s, count=1)
more = ''.join('EditPackages=%s%s' % (n, nl) for n in ('EngineI', 'RevisionUI', 'DXOgg', 'Precipitation', 'MoreTriggers', 'RF', 'RevisionDeco', 'RevisionPawn', 'Revision', 'DXRevCap'))
s = re.sub(r'(?m)^EditPackages=DXCapture\r?\n', lambda m: more, s)
open(p, 'w', encoding='latin1', newline='').write(s)
PY
    (cd "$rc/System" && env WINEPREFIX="$cap/prefix" WINEDEBUG=-all "$WINE" UCC.exe make > "$rc/ucc.out" 2>&1) || true
    grep -aE "Error|error\(s\)" "$rc/System/UCC.log" >&2 || true
    [ -f "$rc/System/DXRevCap.u" ] || die "UCC made no DXRevCap.u -- $rc/System/UCC.log"
    cp "$rc/System/DXRevCap.u" "$cap/System/"
    say "compiled: build/dxcap/System/DXRevCap.u"
}

cmd_rando() {
    local cap="$R/build/dxcap" rc="$R/build/dxcap-rando"
    [ -f "$cap/System/DXCapture.u" ] || die "tools/dxcap.sh compile first"
    rm -rf "$rc"
    mkdir -p "$rc/System" "$rc/DXCapture"
    cp -a "$cap/System/." "$rc/System/"
    rm -f "$rc/System/DXCapture.u" "$rc/System/DXCapTwin.u" "$rc/System/DeusEx.u"
    ln -s "$(folder dxrando)/System/DeusEx.u" "$rc/System/DeusEx.u"
    local d
    for d in Textures Sounds Music Maps; do ln -sfn "$(readlink -f "$cap/$d")" "$rc/$d"; done
    cp -a "$cap/DXCapture/." "$rc/DXCapture/"
    (cd "$rc/System" && env WINEPREFIX="$cap/prefix" WINEDEBUG=-all "$WINE" UCC.exe make > "$rc/ucc.out" 2>&1) || true
    grep -aE "error\(s\)" "$rc/System/UCC.log" >&2 || true
    [ -f "$rc/System/DXCapture.u" ] || die "UCC made no DXCapture.u -- $rc/System/UCC.log"
    say "compiled: build/dxcap-rando/System/DXCapture.u"
}

cmd_hxfix() {
    local g="$R/build/hxfix" hx="$(folder hx)/System" fix="$REF/deus-ex-coop-main/HXFix" m="$R/build/hxcoop/HX"
    rm -rf "$g"
    mkdir -p "$g/System"
    local d f n
    for d in "$R"/gamefiles/*/; do
        d=${d%/}; n=${d##*/}
        [ "$n" = System ] || ln -s "$d" "$g/$n"
    done
    for f in "$R"/gamefiles/System/*.u "$R"/gamefiles/System/*.dll "$R"/gamefiles/System/*.int; do
        ln -s "$f" "$g/System/${f##*/}"
    done
    for f in "$hx"/*; do rm -f "$g/System/${f##*/}"; cp "$f" "$g/System/"; done
    cp "$fix/System/HXFix.int" "$g/System/"
    mkdir -p "$g/HXFix"
    cp -r "$fix/Classes" "$g/HXFix/"
    cp "$g/System/HXDefault.ini" "$g/System/HX.ini"
    cp "$g/System/HXDefUser.ini" "$g/System/HXUser.ini"
    register "$g/System/HX.ini"
    (cd "$g/System" && env WINEPREFIX="$R/build/dxcap/prefix" WINEDEBUG=-all "$WINE" HCC.exe make > "$g/hcc.out" 2>&1) || true
    grep -aE "Error|Success -" "$g/System/HCC.log" >&2 || true
    [ -f "$g/System/HXFix.u" ] || die "HCC made no HXFix.u -- $g/System/HCC.log"
    # HX's folder as HXFix's installer leaves it (Install-HXFix.ps1)
    rm -rf "$R/build/hxcoop"
    mkdir -p "$m/System"
    cp "$hx"/* "$m/System/"
    cp "$g/System/HXFix.u" "$fix/System/HXFix.int" "$m/System/"
    register "$m/System/HXDefault.ini"
    [ -d "$HOME_DIR" ] || die "tools/dxcap/mods.sh import first"
    ln -sfn "$m" "$HOME_DIR/data/dxlauncher/mods/hxcoop"
    rm -rf "$HOME_DIR/config/dxlauncher/profiles/hxcoop"
    cli --game="$R/gamefiles" --import --mod="$HOME_DIR/data/dxlauncher/mods/hxcoop" --profile=hxcoop | grep -v '^\['
    say "built: build/hxfix/System/HXFix.u; build/hxcoop/HX; the hxcoop profile"
}

# workshop: the folder of Steam's Workshop items of the game's, in the
# distrobox the host's
workshop() {
    local s
    for s in ${TNM_WORKSHOP:+"$(dirname "$TNM_WORKSHOP")"} "$HOME/.local/share/Steam/steamapps/workshop/content/397550" \
        "/run/host/var/home/$USER/.local/share/Steam/steamapps/workshop/content/397550"; do
        [ ! -d "$s/1774011024" ] || { echo "$s"; return; }
    done
    die "no Workshop item 1774011024 (The Nameless Mod): set TNM_WORKSHOP"
}

# The inis a mod's launcher makes from its defaults, the Workshop's folder
# named where it is: for the original by a short link on the prefix's X:,
# which spins at its start on that folder's whole path
cmd_own() {
    local ws; ws="$(workshop)"
    ln -sfn "$ws" "$R/build/dxcap/ws"
    python3 -I - "$R" "$ws" "$OWN" <<'PY'
import os, re, sys
root, ws, own = sys.argv[1:]
for mod, system, name in (('revision', 'System', 'Revision'), ('tnm', 'TNM2', 'TNM')):
    src = '%s/gamefiles/Revision/%s/%s' % (root, system, name)
    out = '%s/%s' % (own, mod)
    for d in ('Save', 'Cache', 'engine'):
        os.makedirs(os.path.join(out, d), exist_ok=True)
    for ini, base in (('dxe.ini', ws), ('original.ini', 'X:\\ws')):
        s = open(src + 'Default.ini', encoding='latin1', newline='').read()
        def item(m):
            path = base + m[2]
            return m[1] + (path if base[1] == ':' else path.replace('\\', '/'))
        s = re.sub(r'^((?:Paths|OggPath)=)(?:\.\.\\){4}workshop\\content\\397550([^\r\n]*)', item, s, flags=re.M)
        # In each section that has one: the mods' launcher reads its paths
        # from [<Name>Internal.LaunchSystem], where there is one, for
        # [Core.System]'s
        for key, d in (('SavePath', 'Save'), ('CachePath', 'Cache')):
            s, n = re.subn(r'^%s=[^\r\n]*' % key, lambda m: '%s=%s/%s' % (key, out, d), s, flags=re.M)
            assert n >= 1, (key, src)
        open(os.path.join(out, ini), 'w', encoding='latin1', newline='').write(s)
    open(os.path.join(out, 'User.ini'), 'wb').write(open(src + 'DefUser.ini', 'rb').read())
PY
    for m in revision tnm; do cp "$HERE/lavapipe-settings.json" "$OWN/$m/engine/Settings.json"; done
    say "made: build/mods-own/revision, build/mods-own/tnm"
}

# register <ini>: HXFix after HX's EditPackages and ServerPackages, its query
# for HX's, as HXFix's installer does
register() {
    python3 -I - "$1" <<'PY'
import sys
p = sys.argv[1]
raw = open(p, 'rb').read().decode('latin1')
nl = '\r\n' if '\r\n' in raw else '\n'
out = []
for l in raw.split(nl):
    if l in ('ServerPackages=HXFix', 'EditPackages=HXFix'):
        continue
    if l == 'ServerActors=HX.HXUdpServerQuery':
        l = 'ServerActors=HXFix.HXFixUdpServerQuery'
    out.append(l)
    if l == 'ServerPackages=HX':
        out.append('ServerPackages=HXFix')
    if l == 'EditPackages=HX':
        out.append('EditPackages=HXFix')
open(p, 'wb').write(nl.join(out).encode('latin1'))
PY
}

cmd_side() {
    local console="${1:?console class}" secs="${2:-140}"
    shift 2 || shift $#
    local mods="${*:-$ALL}" out="$R/build/mods-side/$console" id p o d f n t
    mkdir -p "$out"
    t="$(folder transcended)/System"
    for id in $mods; do
        p="$HOME_DIR/config/dxlauncher/profiles/$id"
        case "$id" in
            revision|tnm) p="$OWN/$id"; [ -f "$p/dxe.ini" ] || die "tools/dxcap/mods.sh own first" ;;
            *) [ -f "$p/DeusEx.ini" ] || die "no profile $id: tools/dxcap/mods.sh import" ;;
        esac
        (
            unset DXCAP_MOD_DLLS DXCAP_PACKAGE_DIR DXCAP_SYSTEM DXCAP_EXE DXCAP_EXE_FILE DXCAP_TITLE
            case "$id" in
                hx|hxcoop) export DXCAP_MOD_DLLS="$(folder hx)/System/HX.dll" ;;
                # It installs over the game's System: a file there is found
                # before any path's
                gmdx) export DXCAP_MOD_DLLS="$(find -L "$(folder gmdx)/System" -maxdepth 1 \( -iname '*.int' -o -iname '*.u' \) | paste -sd ' ')" ;;
                transcended) export DXCAP_MOD_DLLS="$t/RF.dll $t/EngineI.dll $t/RenderExt.dll $t/HTK.dll $t/lib3ds.dll $t/WinDrvExt.dll $t/WinDrvLite.dll $t/msvcr120.dll" ;;
                dxrando)
                    [ -f "$R/build/dxcap-rando/System/DXCapture.u" ] || die "tools/dxcap/mods.sh rando first"
                    export DXCAP_PACKAGE_DIR="$R/build/dxcap-rando/System" ;;
            esac
            export DXCAP_SOURCE_INI="$p/DeusEx.ini" DXCAP_USERINI="$p/User.ini"
            export DXCAP_WINDOW="${DXCAP_WINDOW:-1024x768}" DXCAP_FPS="${DXCAP_FPS:-60}"
            case "$id" in
                # Steam's Revision.exe starts only under Steam's client;
                # TNM.exe is the same build of the same launcher
                revision) export DXCAP_SYSTEM="$R/gamefiles/Revision/System" DXCAP_EXE=Revision.exe
                    export DXCAP_EXE_FILE="$R/gamefiles/Revision/TNM2/TNM.exe" DXCAP_TITLE="Deus Ex: Revision" ;;
                # No OpenGLDrv.dll in its folder: the game's
                tnm) export DXCAP_SYSTEM="$R/gamefiles/Revision/TNM2" DXCAP_EXE=TNM.exe DXCAP_TITLE="The Nameless Mod"
                    export DXCAP_MOD_DLLS="$R/gamefiles/System/OpenGlDrv.dll" ;;
            esac
            [ -z "${DXCAP_SYSTEM:-}" ] || export DXCAP_SOURCE_INI="$p/original.ini"
            # The original writes the paths it looks in to buffers of 256 on its
            # stack and crashes past them (a package it does not find, on
            # paths this deep): short names on the prefix's X: for the original
            if [ -z "${DXCAP_SYSTEM:-}" ]; then
                ln -sfn "$HOME_DIR/data/dxlauncher/mods" "$R/build/dxcap/m"
                ln -sfn "$R/gamefiles" "$R/build/dxcap/g"
                python3 -I - "$p/DeusEx.ini" "$out/$id-original.ini" "$HOME_DIR" "$R" <<'PY'
import sys
src, dst, home, root = sys.argv[1:]
out = []
for line in open(src, encoding='latin1', newline=''):
    key, eq, value = line.partition('=')
    if eq and value.startswith(root + '/gamefiles/'):
        line = key + eq + ('X:/g' + value[len(root + '/gamefiles'):]).replace('/', '\\')
    elif eq and value.startswith(home):
        rest = value[len(home):]
        mods = '/data/dxlauncher/mods/'
        rest = 'X:/m/' + rest[len(mods):] if rest.startswith(mods) else 'X:/mods-home' + rest
        line = key + eq + rest.replace('/', '\\')
    out.append(line)
open(dst, 'w', encoding='latin1', newline='').writelines(out)
PY
                export DXCAP_SOURCE_INI="$out/$id-original.ini"
            fi
            # The Randomizer's own store, each run's from nothing
            rm -f "$R/build/dxcap/game/System/DXRDataStorage.ini"
            [ "${DXCAP_ONLY:-}" = dxe ] || "$DXE/tools/dxcap.sh" original "$console" "$secs" > "$out/$id-original.txt" 2>&1 || true
            [ -z "${DXCAP_SYSTEM:-}" ] || { export DXCAP_SOURCE_INI="$p/dxe.ini" DXCAP_USERDIR="$p/engine"; unset DXCAP_SETTINGS; }
            [ -n "${DXCAP_SYSTEM:-}" ] || export DXCAP_SOURCE_INI="$p/DeusEx.ini"
            # On an Xvfb, Mesa's Vulkan on the CPU: with no settings the
            # software device draws, with no coronas, as SoftDrv's ini has it
            [ -n "${DXCAP_SYSTEM:-}" ] || [ -z "${DXCAP_DISPLAY:-}" ] || export DXCAP_SETTINGS="${DXCAP_SETTINGS:-$DXE/tools/dxcap/lavapipe-settings.json}"
            rm -f "$R/build/dxcap/game/System/DXRDataStorage.ini"
            [ "${DXCAP_ONLY:-}" = original ] || "$DXE/tools/dxcap.sh" dxe "$console" DX.dx "$secs" > "$out/$id-dxe.txt" 2>&1 || true
        )
        o=$(ls -dt "$R"/build/dxcap/runs/original-"$console"-* | head -1)
        d=$(ls -dt "$R"/build/dxcap/runs/dxe-"$console"-* | head -1)
        echo "=== $id: $(basename "$o") $(ls "$o" | grep -c Shot) shots, $(grep -aci critical "$o/DeusEx.log") fatal; $(basename "$d") $(ls "$d" | grep -c Shot) shots, exit $(cat "$d/exit" 2>/dev/null)"
        for f in "$o"/Shot0*.png; do
            [ -f "$f" ] || continue
            n=${f##*Shot}; n=${n%.png}
            [ -f "$d/Shot$n.bmp" ] || continue
            magick "$f" -resize 50% "$out/.o.png" && magick "$d/Shot$n.bmp" -resize 50% "$out/.d.png" &&
                magick "$out/.o.png" "$out/.d.png" +append "$out/$id-$n.png"
        done
        rm -f "$out/.o.png" "$out/.d.png"
    done
}

cmd_coop() {
    local secs="${1:-80}" client="${2:-dxe}" p="$HOME_DIR/config/dxlauncher/profiles/hxcoop" out="$R/build/hxcoop/run" host hp
    [ -f "$p/DeusEx.ini" ] || die "tools/dxcap/mods.sh hxfix first"
    rm -rf "$out"; mkdir -p "$out/client/engine"
    export DISPLAY=:77
    pgrep -f "[X]vfb :77" > /dev/null || { Xvfb :77 -screen 0 1920x1080x24 -nolisten tcp > /dev/null 2>&1 & sleep 1; }
    cp "$p/DeusEx.ini" "$p/User.ini" "$out/client/"
    sed -i 's/^Name=Player\r\?$/Name=Paul/' "$out/client/User.ini"
    sed -i 's/^StartupFullscreen=True/StartupFullscreen=False/' "$p/DeusEx.ini" "$out/client/DeusEx.ini"
    local s
    for s in "$p/engine/Settings.json" "$out/client/engine/Settings.json"; do
        python3 -I - "$s" <<'PY'
import json, os, sys
p = sys.argv[1]
d = json.load(open(p)) if os.path.exists(p) else {}
d.setdefault("RenderDevice", {}).update({"Type": "Vulkan", "CPUDriver": True, "Antialias": "Off"})
os.makedirs(os.path.dirname(p), exist_ok=True)
json.dump(d, open(p, "w"), indent=2)
PY
    done
    host=$(cli --profile=hxcoop --print-command "01_NYC_UNATCOIsland?Listen?Game=HXFix.HXFixGameInfo" | grep -v "^#" | tail -1)
    host=${host//DXE_DISPLAY_BACKEND=SDL3/DXE_DISPLAY_BACKEND=X11}
    export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json SDL_AUDIO_DRIVER=dummy ALSOFT_DRIVERS=null
    timeout -s INT "$secs" bash -c "$host" > "$out/host.out" 2>&1 &
    hp=$!
    sleep 25
    if [ "$client" = original ]; then
        # HX.exe of build/hxfix's game folder (mods.sh hxfix), HXFix in it,
        # joining by its command line; its log as it exits
        local g="$R/build/hxfix/System"
        [ -f "$g/HX.exe" ] || die "tools/dxcap/mods.sh hxfix first"
        # a game that has run (HX's first-time pages below 1100, hx-dll.md), in a
        # window, its player named apart from the host's
        sed -i 's/^FirstRun=[0-9]*/FirstRun=1100/; s/^StartupFullscreen=True/StartupFullscreen=False/' "$g/HX.ini"
        sed -i 's/^Name=Player\r\?$/Name=Paul/' "$g/HXUser.ini" 2>/dev/null || true
        rm -f "$g/HX.log"
        # started, held its time, then closed by Windows' taskkill so its log
        # is written as it exits (as tools/dxcap.sh's stop_original)
        (cd "$g" && env WINEPREFIX="$R/build/dxcap/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="winemenubuilder.exe=d" \
            "$WINE" HX.exe "127.0.0.1:7790" -windowed > "$out/client.out" 2>&1 &)
        sleep $((secs - 35))
        env WINEPREFIX="$R/build/dxcap/prefix" WINEDEBUG=-all "$WINE" taskkill /im HX.exe > /dev/null 2>&1 || true
        local i=0
        while pgrep -x HX.exe > /dev/null && [ $i -lt 10 ]; do sleep 1; i=$((i + 1)); done
        pkill -KILL -x HX.exe || true
        sleep 3
        cp "$g/HX.log" "$out/client.log" || true
    else
        (cd "$R/gamefiles/System" && timeout -s INT $((secs - 30)) "$ENGINE" --no-launcher "$R/gamefiles" \
            --ini="$out/client/DeusEx.ini" --userini="$out/client/User.ini" --userdir="$out/client/engine" \
            --url=127.0.0.1:7790 > "$out/client.out" 2>&1) || true
        cp "$out/client/engine/DXE-Log-LastRun.txt" "$out/client.log" 2>/dev/null || true
    fi
    wait "$hp" || true
    cp "$p/engine/DXE-Log-LastRun.txt" "$out/host.log" || true
    grep -aE "joined as|Server Package: HXFix|PKG=HXFix|Login: |Welcomed by server" "$out/host.log" "$out/client.log" | sed 's/\[[^]]*\] //' || true
    grep -aiE "Unknown native|script error|Accessed None|Critical" "$out/host.log" "$out/client.log" | head -5 || true
}

cmd="${1:-help}"; shift || true
case "$cmd" in
    import) cmd_import ;;
    rando) cmd_rando ;;
    revcap) cmd_revcap ;;
    hxfix) cmd_hxfix ;;
    own) cmd_own ;;
    side) cmd_side "$@" ;;
    coop) cmd_coop "$@" ;;
    *) sed -n '2,35p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
esac

# The engine

DXEngine is a hard fork of [Surreal Engine](https://github.com/dpjudas/SurrealEngine), an
open-source reimplementation of Unreal Engine 1 that recognises this build of Deus Ex directly
(`DeusEx.exe` SHA1 `2a933e26aa9cfb33b37f78afe21434caa031f14a` is its `DEUS_EX_1112fm` database
entry), for Deus Ex.

It carries what [Port Ex Machina](https://github.com/JuggyMcNutty/port-ex-machina)'s ports need
(their launchers, embedded GPUs, pads) and what Deus Ex needs to play as the original does. Its
default branch is `main`.

What matches the original and what differs is
[`NATIVES.md`](NATIVES.md); how to work on it, [`DEVELOPMENT.md`](DEVELOPMENT.md).

## How it is kept

- **Pinned in the workspace.** Port Ex Machina's `ENGINE-PIN.txt` names the commit of `main` the
  ports build, and its `scripts/engine.sh` fetches, checks, builds and pins the clone
  ([the repositories](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/docs/DEVELOPMENT.md#the-repositories)).
  Builds go to `build/<port>/engine` in the parent folder of the repositories, never into the
  clone.
- **A branch for a port with code of its own.** A port whose engine needs code the other ports
  must not carry -- a console's build, display and GPU, or an app's start and its on-screen
  pad -- has a branch named after it, `xbox360` the Xbox 360's and `android` Android's, each
  pinned on a line of its own and checked out beside the clone, `DXEngine-<branch>/`. It holds
  that code alone and merges `main` at each pin; a change that serves every port goes on `main`
  ([an engine branch](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/docs/PORTING.md#an-engine-branch)).
- **A hard fork.** Not in Surreal Engine's fork network; nothing is merged from it or sent to
  it; a fix worth having is ported by hand, as a commit of DXEngine's own. The two differ at the
  core, and Surreal Engine's contribution rules do not apply here.
- **Deus Ex's alone.** No other game's code, nor Surreal Engine's platforms and tools that Deus
  Ex does not use: other UE1 games do not start.

## The engine's tools

The workspace builds, stages, runs and pins the engine
([quick start](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/README.md#quick-start)).
In this clone, the engine's own:

```sh
tools/perf/perf.sh on|off|save         # the profiling hooks (below)
tools/perf/frame-report.py <run>...    # a PerfConsole run's frame by area and function (DEVELOPMENT.md)
tools/host-tools.sh                    # perf and the validation layer, into the repositories' deps/
tools/natives_audit.py                 # the original's natives against DXEngine's (NATIVES.md);
                                       # --mod <dir>...: what a mod's packages need, lacking
tools/dxcap.sh                         # scripted runs of both engines (DEVELOPMENT.md)
```

## Changing the engine

Commit the change here with the docs it affects (this one, [`NATIVES.md`](NATIVES.md) and
[`DEVELOPMENT.md`](DEVELOPMENT.md)), push it, then pin it in the workspace. Pushing and pinning
wait for the owner's go-ahead
([the workspace's rules](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/AGENTS.md#rules)).

- Each commit's message says what it changes, why, and how it was checked.
- DXEngine's history is published and never rewritten.
- Temporary debug hooks never reach a commit ([the rule](DEVELOPMENT.md#temporary-debug-hooks)).

### The profiling hooks

The frame-time profiling hooks are `tools/perf/perf-instrumentation.patch`, applied for a
profile and never committed: `tools/perf/perf.sh on`, and `off` afterwards.

- **Take them off before changing the engine**: a commit made with them on carries them. Commit
  before putting them back: `on` cannot merge over uncommitted changes to a file the hooks
  touch, and says so.
- **The patch is against DXEngine's head**, so a commit that touches the same lines moves
  them. `on` then falls back to a three-way merge (and stops if that leaves conflicts), and
  `save` rewrites the patch from the tree (all of it but `docs/` and `tools/`), so the next `on`
  and `off` apply cleanly.

With the hooks on, the engine builds with frame pointers (a little slower on the Smart Pro) and
reads [the hooks' variables](#settings-and-environment). `DXE_PERF_SAMPLE=<file>` is a
sampling profiler for devices without `perf`: it samples the main thread's CPU time, recording
each sample's program counter and the return addresses a frame-pointer walk finds, one block per
60-frame report, with `/proc/self/maps` beside it.
[`tools/perf/sample-report.py`](../tools/perf/sample-report.py) (Python 3, and the port
toolchain's `nm` for a cross build) turns that into self and inclusive time per function,
optionally under one caller (`--root ULevel::Tick`: the game tick) or with the callers of one
(`--callers`). A leaf function keeps no frame record, so its samples show its caller's caller as
the next frame. Profiling on a device:
[the PortMaster package's README](https://github.com/JuggyMcNutty/dxlauncher/blob/portmaster/ports/portmaster/README.md#measuring).

### Natives from the original

Where DXEngine has a Deus Ex native wrong or as a stub
([how stubs show](NATIVES.md#how-it-is-known)), the original is in the game's DLLs.
[dx-reverse-info](https://github.com/JuggyMcNutty/dx-reverse-info) is what has been read of
them, and
[working on the binaries](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/README.md#working-on-the-binaries)
says how to read more; `tools/natives_audit.py` lists the stubs.

## Running it

Each launcher starts it for every real launch: DXLauncher, every port's, by its words, and
`main`'s through its `run-game.sh`. By hand, from the game's directory:

```sh
DXEngine --no-launcher /path/to/deusex --url=01_NYC_UNATCOIsland.dx
```

A game's folder is one whose `System/DeusEx.exe` is a build the engine knows, `System` and
`DeusEx.exe` in any case, as Windows finds them: a copy recased on a case-sensitive file system
is the game still. The engine never runs the exe: one of no hash it knows (another launcher's in
the stock one's place, a patched or a localized one) is 1112fm, with a warning in the log, when
`System`'s `Core.u`, `Engine.u` and `DeusEx.u` are 1112fm's, each with a GUID of
`UE1GameDatabase.h`'s list in its header, by the owner's choice (the original checks no hash at
all). The GUIDs are GOG's and Steam's copies', the same files; a copy that
carries others is a row more there, and in DXLauncher's list, which Port Ex Machina's
`scripts/dx.sh check` holds to it.

- `--help` (`-h`) lists the options below.
- `--no-launcher` (`-n`) puts the log on stderr, as `--verbose` (`-v`) does, and opens no error
  window: an error goes to stderr alone. A game folder given that is not the game is an error
  that says why (no folder, no `System` with `DeusEx.exe`, an exe of a build the engine does not
  know beside a package that is not 1112fm's, named). With no game folder given, the engine
  runs the game whose `System` folder (in any case) it starts in, or on Windows the Deus Ex the
  registry names; with neither, it says no game is found and exits.
- **A map is `--url=<map>` (or `-u=<map>`, `--url <map>`).** An option that takes a value
  (`--url`, `--ini`, `--userini`, `--system`, `--userdir`, `--cmdline`, `--timeline`,
  `--audit-natives`) takes
  the next word when it has no `=`, unless that word starts with `-`.
- **`--server`** runs a dedicated server of the `--url` map, as the original's `-SERVER`: no
  window, sound or player; `--lanplay` gives it the LAN tick rate
  ([multiplayer](NATIVES.md#multiplayer)). It takes command lines on its standard input, each
  run as the original's log window runs a typed line (`say <text>`, `servertravel <map>`,
  `exit`), its output and "Unrecognized command" in the log; the input's end is ignored. On
  Windows the engine is a windowed program, which a console's prompt hands no input: its
  input is a pipe or a file given it (`DXEngine.exe --server ... < commands.txt`). Given no
  output of its own (a pipe, a file), it writes to the console it is started from, `--help`,
  `--version` and the log, the prompt coming back before the text; started with no console, an
  error before its error window can open (a missing `DXEngine.pk3`) shows in a message box.
- **SIGTERM, SIGINT or SIGHUP quits as a closed window does**: at the next frame, the inis
  written back, exit 0, whatever the window (a dedicated server too). A signal in the stop's
  first two seconds is taken for the same stop, as a logout's or a shutdown's reaches the engine
  and its launcher, which passes it on; one after them kills at once, as a stuck engine needs. The Fatal Error window closes on one within a tenth of a
  second, the engine exiting with 1, or, up before the engine installs its handler (an error as
  it starts), through SDL's own (an SDL window) or the signal's default (the X11 window).
  Windows has no such signals: there a launcher's `Quit` (below) does so, the Fatal Error
  window's too. A pipe the log goes to (`-n`, `-v`) that its reader closes stops nothing: the
  lines after are lost, the engine runs on.
- `Running.ini` is the launcher's crash sentinel, not the engine's: a run under a launcher that
  is killed leaves it behind like any crash; a run by hand has none.
- `--ini=<file>` and `--userini=<file>` name the inis to read and write back, as the original's
  `INI=` and `USERINI=`; the `shot` console command writes the next `ShotNNNN.bmp` into the
  game's System folder (with `--userdir`, its `Screenshots` folder); `--timeline=<file>` gives
  keys, typed text, a virtual pad, the pointer and console commands at set times.
  [Scripted runs](DEVELOPMENT.md#scripted-runs-of-both-engines) use all three.
- **`--system=<dir>`** is the original's `System` folder for a mod that runs from one of its
  own, its launcher and `Core.dll` there (Transcended's, Revision's, The Nameless Mod's): its
  relative paths (`Paths`, `SavePath`, `CachePath`, `INI=`, `USERINI=`), its classes' config
  files and its `.int` files are taken from there, as the original takes them from its
  `Core.dll`'s folder ([mods](NATIVES.md#mods)); `Default.ini` and `DefUser.ini` from there,
  else the game's. Without it, the game's `System`.
- **`--userdir=<dir>`** is the engine's own folder in place of `~/.config/DXEngine` (in
  `XDG_CONFIG_HOME` where that is set; with no `HOME`, the user's home from the system's user
  database; Windows' `%LOCALAPPDATA%\DXEngine`):
  `Settings.json`, the last run's log (`DXE-Log-LastRun.txt`, begun as the engine starts and
  added to line by line, so that a crash leaves the run's log up to it, then written whole as
  the run ends, a fatal error's line in it: a long run's first 1,000 lines and its last
  100,000, the count of those between said; two engines run with one folder write one file,
  the last to end the one kept), the crash reports of MSVC's build alone, the shots (its
  `Screenshots` folder) and a class's own config file (a mod's, as `DXMTL.ini`), read from
  `<dir>` first, else from the System folder (`--system`'s, else the game's), and written to
  `<dir>`. The engine makes the folder; without the option nothing changes.
- **`--version`** prints `DXEngine <commit> (<date>)` and a `features:` line, the words for
  what a launcher can rely on (`userdir`; `loadgame-url`, a start URL of `?loadgame=N`:
  [the command line](NATIVES.md#the-command-line); `int-paths`, a mod's `.int` files read from
  its own folders: [mods](NATIVES.md#mods); `system`, `--system`; `game-by-packages`, a game
  folder of an unknown exe taken by its packages; `open-link`, the launcher's `OpenLink`;
  `launcher-mark`, `DXL_LAUNCHER_MARK_FD`; `vulkan-device`, `Settings.json`'s `"Device"`;
  `audit-natives`, the option below; `dxcontroller-pad`, the pad's DXController mode:
  [the mode](#the-pads-dxcontroller-mode); `join-handback`, a join handed back as `join <url>`,
  below), and exits before anything is loaded.
- **`--audit-natives=<dir>`** reads the packages (`.u`) of a folder -- a mod's `System` --
  with the game's for what they import, and prints on standard output each native function
  they declare that the engine has no native for, as a call of one finds none ("Unknown native
  function": by its number, else by its class's and its own name), then exits 0: a line
  `native-audit: <dir>`; for a package not read (damaged, or an import not found)
  `damaged: <file>: <why>`, the others read on; `lacks: <Package>.<Class>.<Function>`, with
  ` (<number>)` for a numbered one, each once, in order; and last `natives: <n> declared, <n>
  the engine has, <n> it lacks`. A native it lacks counts where a script can reach it: in a
  package that takes a game package's place, that another of the folder's packages imports, or
  that an ini of the folder names a class of; one in a package apart from all three, which the
  mod's own DLLs alone would load, stops no game here and is told on a line of its own,
  `apart: <Package>: <n> the engine lacks, ...`, counted in none of the three numbers. The
  folder's packages are found before the paths', those of the `Textures`, `Sounds` and `Music`
  beside it (a mod's) next. `Editor.u` is passed over: its natives, the brush builders', are
  the editor's own, which no game calls and the engine has none of, the game's own `System`
  holding the package too. No window, sound or map: the folder's classes are loaded with the
  game's they build on, and nothing is written, not even the last run's log. No game or no
  such folder is an error on standard error, exit 1. DXLauncher asks it of a mod before it
  makes the mod a profile ([mods](NATIVES.md#mods)).
- **`--cmdline=<line>`** is the original's command line, which the launchers pass on (the
  recreated one, dxlauncher's `main`, and DXLauncher): its start URL, `-server`,
  `-lanplay`, `PORT=`, `MULTIHOME=`, `-PRIMARYNET`, `INI=`, `USERINI=`, `EXEC=`, `-norunaway`
  and safe mode's flags, over the options above
  ([the command line](NATIVES.md#the-command-line)).
- **`DXL_LAUNCHER_FD`** in the environment is the line to the engine of the launcher that
  started it, which stays for the game's run as the original's process does: a socket's
  descriptor, on Windows an inherited pipe's handle, taken out of the environment once opened,
  so that nothing the engine starts takes its number for a line. The engine says `hello` as it
  starts and `ready` once its first map is in, takes `TakeFocus`, `Open <url>` and `Quit` (the
  launcher's stop, as a closed window quits), and `OpenLink <host:port>`, a server's link a
  second start handed on, which it opens only where its game is a network client's, a player
  going from one server to another, and otherwise logs, the game staying as it is: by choice,
  where the original opens any first word of a handed line, so that a web page's link never
  ends a single-player game unasked (bugs.md D.96). It passes a `RELAUNCH` as `relaunch <line>`
  before it exits. With `DXL_LAUNCHER_JOIN=1`, which DXLauncher sets where it wired DXController
  for the game, a join that a server refuses for `DeusEx`'s GUID, the server's the stock
  `DeusEx.u`'s, goes to the launcher as `join <host:port>` (with the URL's `?password=`), the
  game showing "Joining without DXController" a moment and then ending, and the launcher starts
  it again on that server without the mod (DXLauncher's
  [DXController](https://github.com/JuggyMcNutty/dxlauncher/blob/linux-x86_64/docs/LAUNCHER.md#dxcontroller));
  a server of any other `DeusEx.u` is refused as before; the lines and their meaning are
  [the game and the launcher](https://github.com/JuggyMcNutty/dxlauncher/blob/main/README.md#the-game-and-the-launcher)
  (DXLauncher's alike:
  [the game and the launcher](https://github.com/JuggyMcNutty/dxlauncher/blob/linux-x86_64/docs/LAUNCHER.md#the-game-and-the-launcher)).
  **`DXL_LAUNCHER_MARK_FD`** is DXLauncher's mark of a game running, which the engine holds to
  its end, as the original's mutex is the game's: a descriptor, on Windows the values of
  inherited handles of two named mutexes, the launcher's mark and, a client's, its mark of a
  game playing (`<mark>` or `<mark>,<playing>`); taken out of the environment and kept from
  anything the engine starts in turn, a relaunch of its own among them. Started by hand, with
  nothing set, nothing changes.

## Measuring it

### Profiling and validating on the desktop

A device may have no `perf` and no Vulkan validation layer (the Smart Pro has neither), so
validation runs against the desktop's build (`scripts/dx.sh build linux-x86_64 engine`), and
so can a quick CPU profile. The desktop's proportions are not a device's (the Smart Pro's
Cortex-A53 pays far more for a cache miss), so what to work on next for a device is decided by
its own samples. `tools/host-tools.sh` unpacks copies of Linux `perf` and the Khronos
validation layer, each pinned by version and SHA256, into the `deps/` beside the repositories
without installing anything.
From their parent folder:

```sh
DXEngine/tools/host-tools.sh
cd gamefiles    # the engine is started from the game's directory
# CPU profile of Liberty Island, recording from 25 s in (after the load):
LD_LIBRARY_PATH=../deps/perf/usr/lib ../deps/perf/usr/bin/perf record -F 2000 --delay=25000 -o /tmp/dxe.data -- \
    timeout 55 ../build/linux-x86_64/engine/DXEngine --no-launcher "$PWD" --url=01_NYC_UNATCOIsland.dx
LD_LIBRARY_PATH=../deps/perf/usr/lib ../deps/perf/usr/bin/perf report -i /tmp/dxe.data --no-children --sort symbol
# Synchronization validation (add DXE_VK_NO_BINDLESS=1 for the per-batch descriptor path):
VK_LAYER_PATH=$PWD/../deps/vulkan-layers/layers VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation \
VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true \
    timeout 60 ../build/linux-x86_64/engine/DXEngine --no-launcher "$PWD" --url=01_NYC_UNATCOIsland.dx
```

`--call-graph dwarf` on `perf record` gives callers (the desktop build has no frame pointers
unless the hooks are on). Against the original, the harness measures both engines' frames the
same way ([measuring both engines](DEVELOPMENT.md#measuring-both-engines)).

### Against the original

Liberty Island's level start, the player idle, both engines on the desktop's Xwayland through
OpenGL, no vsync, 1280x720 (`PerfConsole`, `DXCAP_PERF=1`), three alternating runs of each, at
engine `53c82f0` on the development machine (Ryzen 9 7940HS, Radeon 780M). Milliseconds a frame
of the main thread, by area (`frame-report.py --mean`), and the same with the view turning
(`PerfTurnConsole`):

| | Original | DXEngine |
|---|---|---|
| Frame (frames a second) | 4.34 (230) | 3.21 (311) |
| Main thread on the CPU | 4.10 | 3.01 |
| Cycles, instructions a frame | 22.1 M, 28.8 M | 15.2 M, 27.6 M |
| Scene render | 1.46 (`Render.dll`), 0.10 fractal textures (`Fire.dll`) | 1.81, the fractal textures in it |
| Script VM and objects | 0.42 (`Core.dll`) | 0.36 |
| Game tick, AI, physics, collision | 0.39 (`Engine.dll`, `DeusEx.dll`) | 0.19 |
| Render device, GL driver | 0.32, 0.40 | 0.08, 0.22 |
| C runtime | 0.95 | 0.14 |
| Turning: frame (frames a second), cycles | 2.14 (466), 10.3 M | 1.60 (627), 7.2 M |
| Instructions a cycle | 1.30 | 1.81 |
| Main thread off the CPU | 0.24 | 0.20 |
| The original's own counters: its game, its client | 0.49, 3.85 | |
| DXEngine's render by part: the visibility walk, meshes, light maps | | about 1.1, 0.27, 0.1 |

DXEngine's frame is the shorter, held and turning: its main thread takes fewer cycles a frame
for about as many instructions, and is off the CPU a little less. Its render takes a little
longer than the original's: the visibility walk (`DrawPolygon` and `DrawSpan`,
`ProcessNodeSurface`, `ProcessNode`, the box tests), meshes (`DrawLodMeshFaceDX`), light maps.
The walk waits on memory, not on arithmetic, so the original's own savings gain nothing here, or
lose: each node's box tested one frame in 16 while it shows, each point transformed once a frame
into a cache, a surface outside one side rejected without a clip
([a frame](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/render-dll.md#a-frame));
nor does skipping the nodes of zones not yet seen, or asking ahead (prefetch) for a node's
surfaces and far child. The cache's misses cost more than the transforms they save.

### The software device against Mesa's

Liberty Island's level start and Hong Kong's market, the player held (`PerfConsole`) and turning
on the spot (`PerfTurnConsole`), no vsync, at 640x480 and 1280x720 in the harness's X11 window,
three alternating runs of each, at engine `1f411ca` on the development machine (Ryzen 9 7940HS,
8 cores, 16 threads): frames a second, and in brackets the 99th percentile's frame in
milliseconds. Mesa 26.2.4's CPU drivers, lavapipe under the Vulkan device and llvmpipe under the
GL device ([how](DEVELOPMENT.md#the-software-device)), use every core too.

| | Software device | Vulkan on lavapipe | GL on llvmpipe |
|---|---|---|---|
| Liberty Island, held, 640x480 | 162 (7) | 95 (12) | 95 (12) |
| Liberty Island, held, 1280x720 | 103 (11) | 53 (22) | 54 (21) |
| Liberty Island, turning, 640x480 | 255 (7) | 122 (11) | 123 (12) |
| Liberty Island, turning, 1280x720 | 120 (11) | 63 (21) | 64 (20) |
| Hong Kong's market, held, 640x480 | 216 (6) | 114 (10) | 110 (11) |
| Hong Kong's market, held, 1280x720 | 107 (11) | 60 (19) | 60 (19) |
| Hong Kong's market, turning, 640x480 | 295 (5) | 150 (9) | 148 (10) |
| Hong Kong's market, turning, 1280x720 | 139 (10) | 88 (18) | 86 (18) |

The software device draws 1.6 to 2.1 times the frames of either, its slowest within 7 ms at
640x480 and 11 ms at 1280x720 ([which device draws](#rendering)).

## Settings and environment

The engine reads `Settings.json` from its own folder ([running it](#running-it)), and never
writes it; a UTF-8 byte order mark at its start is passed over, as DXLauncher's reader passes
it (editors on Windows add one).
DXLauncher, every port's, writes one in each profile's folder of its own
(`--userdir`); `main`'s launcher, the original recreated, writes none and leaves `HOME` as it
is. A key left out keeps its default, and so does a key of another type than its own (a string
where true or false or a number goes, `"UseVSync": "true"`), the log naming it. DXEngine's keys:

| Key | What it does |
|---|---|
| `Performance.RenderScale` | The scene drawn at this fraction of the window's size (0.25 to 1; default 1) and scaled up to it, by the Vulkan, GL and software devices ([how](#settings-the-launcher-exposes)). |
| `"Type": "GLES"` in `RenderDevice` | The GL device on an OpenGL ES 3.1 context or later (DXLauncher's `[GLES]` renderer, `data/renderers.ini`). |
| `"Type": "Software"` in `RenderDevice` | The software device, which draws on the CPU (DXLauncher's `[Software]` renderer; [rendering](#rendering)). |
| `"Type": "Vulkan"`, `"OpenGL"` or `"D3D11"` in `RenderDevice` | The Vulkan device, the GL device on a desktop GL context, or the D3D11 device, Windows' own, which no launcher offers ([for advanced users](https://github.com/JuggyMcNutty/DXEngine/blob/main/README.md#for-advanced-users)). |
| `"Antialias"`, `"Light"`, `"Gamma"` in `RenderDevice` | `Off`, `MSAA2x` or `MSAA4x`; `Normal`, `OneX` or `BrighterActors`; `D3D9` or `XOpenGL` ([rendering](#rendering)). |
| `"UseVSync"`, `"Hdr"`, `"HdrScale"`, `"Bloom"`, `"BloomAmount"`, `"GammaCorrectScreenshots"`, `"UseDebugLayer"` in `RenderDevice` | Vsync (on unless the key says otherwise), HDR and its scale, bloom and its amount (0 to 255, 128 each), screenshots written gamma-corrected (on unless the key says otherwise: a shot as the screen shows it, as `D3DDrv`'s `ReadPixels` takes it through the ramp), and the Vulkan validation layer or D3D11's debug layer where the machine has it. |
| `"Contrast"`, `"Saturation"`, `"GammaOffset"`, `"GammaOffsetRed"`, `"GammaOffsetGreen"`, `"GammaOffsetBlue"`, `"LODBias"` in `RenderDevice` | On every device: the present's colour correction, the picture unchanged at 1 each, contrast about the middle grey (0.1 to 4) and saturation toward the pixel's grey (0 to 1); its gamma's offsets, every channel's and each one's, added to the gamma (-1 to 1, 0 each by default); and the textures' mip bias (-2 to 2, -0.5 by default, `D3DDrv`'s as Wine draws it: each draw's mip the floor of log2 of its texels to a pixel), the console's `LODBIAS` changing it until the device's mode is set again ([small](NATIVES.md#small)), GL ES's in its scene shader, which no ES sampler takes. |
| `"Device"` in `RenderDevice` | The GPU the Vulkan device takes, by its name, or a part of it (`"Radeon"`, `"RTX 4060"`), without regard to case; empty or left out, the first by type (DXLauncher's Graphics page, its GPU row; [rendering](#rendering)). |
| `"CPUDriver": true` in `RenderDevice` | The Vulkan device on Mesa's lavapipe, or the GL device on llvmpipe, a GPU passed over (DXLauncher's `[VulkanCPU]` and `[OpenGLCPU]` renderers; [rendering](#rendering)). |
| `Gamepad` | The pad: `Enabled`, `DeadZone`, `LookSensitivityX` and `LookSensitivityY`, `InvertY`, `CursorSpeed`, and `DXController`, the pad as the DXController mod's scripts take it, of the others `Enabled` alone read then ([the mode](#the-pads-dxcontroller-mode)) ([the controller](https://github.com/JuggyMcNutty/dxlauncher/blob/linux-x86_64/docs/LAUNCHER.md#the-controller)); in a rootless container (podman's: distrobox, toolbox), where the host's root is unmapped and libudev drops its messages, SDL watches `/dev/input` itself (`SDL_JOYSTICK_DISABLE_UDEV`), so a pad plugged in after the start is found. |

The environment:

| Variable | What it does |
|---|---|
| `DXE_VK_NO_BINDLESS=1` | Forces the Vulkan device's per-batch descriptor-set path, the one a GPU without descriptor indexing (the Smart Pro's, for one) takes. |
| `DXE_DISPLAY_BACKEND` | The window backend: `SDL2`, `SDL3`, `X11` or `Win32`. Unset, or naming one the build lacks: the first that starts of Wayland, X11, SDL3 and SDL2, on Windows of SDL3, Win32 and SDL2. The launchers set it to the SDL backend their port's engine is built with, the one with the pad ([which](#running-on-our-devices)); the log's `Window:` line names the one that started, a `Window: no <name> window:` line before it each one tried that did not start, with its reason, and a `Window: the <name> window reads no pad` line one with no pad (the X11, Wayland and Win32 windows). |
| `DXE_FONT`, `DXE_MONOSPACE_FONT` | The font files DXWidgets' default loader takes for its UI and monospace fonts in a build without GLib and fontconfig, before the usual DejaVu and Noto files. Unused by the engine, whose UI's fonts are `DXEngine.pk3`'s. |
| `DXL_LAUNCHER_FD` | The launcher's line ([running it](#running-it)). |
| `DXE_SW_REFERENCE=1`, `check` | The software device shades with its float reference in its pipelines' place; with `check`, with both, each from the same frame, and logs every 60 frames how far apart they came out ([rendering](#rendering)). |
| `DXE_SW_GENERAL=1` | The software device draws with its general pipeline alone, which its specialized ones match to the bit. |
| `DXE_MESH_FACES=0`, `check` | A mesh's draws go through its faces themselves, none taking those worked out ahead on the scene's workers ([rendering](#rendering)); with `check`, each that could take them goes through both, the batches compared byte for byte, each draw that differs logged with a `MESHFACES:` line, and a count every 2,000 draws. |
| `DXE_SW_THREADS=<n>` | The software device's threads, the game's among them: n in place of one for every CPU the process may run on (1, the game's alone). |
| `DXE_GC_DRYRUN=1` | Each collection marks and frees nothing: the log has what would go, by where it lives and by class, and the first holder outside them of each object of a level left behind ([objects and memory](#objects-and-memory)). |
| `DXE_GC_STRESS=<frames>` | A collection every that many frames, besides the map loads'. |
| `DXE_PROPERTY_DUMP=1` | Each property window's rows to the log as it opens, every row opened in turn (`PROPDUMP:` lines: name, value, editor, a combo's choices, its buttons): the harness's comparison with the original's window. |
| `DXE_GC_VERIFY=1` | Each collection checks that every pointer it is handed is a live object before reading it, walks all of the code, and logs the holders of pointers that are not, of code's references to code that reach an object not permanent, and of what the list kept from the code's last walk would have missed ([objects and memory](#objects-and-memory)). |
| `DXE_PERF_LOG=1`, `DXE_PERF_DETAIL=1`, `DXE_PERF_TURN=<aBaseX>`, `DXE_PERF_SAMPLE=<file>` | Only with [the profiling hooks](#the-profiling-hooks) on: where the frame goes, every 60 frames on stderr; tick by actor class and script functions by self time (which inflates what it measures); the player turning on the spot; the sampling profiler. |

## What it changes from Surreal Engine

By area, as the code stands. Each device's numbers are its port's, such as the Smart Pro's in
[the PortMaster package's Performance](https://github.com/JuggyMcNutty/dxlauncher/blob/portmaster/ports/portmaster/README.md#performance).

### Running on our devices

- **The version**: every build stamps DXEngine's commit and its date into `dxe_version.h`
  (`cmake/version.cmake`, a step of every build that rewrites the header only when the text
  changes, so only what reads it recompiles); `GetDeusExVersion` shows it under the main menu,
  as `1.112fm DXEngine <commit> (<date>)`, and `--version` prints it. A tree with uncommitted
  changes to tracked files reads `-dirty`; one without git, `unknown`.
- **Headless and embedded**: `--no-launcher` ([running it](#running-it)); a non-zero exit after
  a caught exception, which the launcher's crash sentinel reads. The cross build for an embedded
  aarch64 device is SDL2 only (no X11, Wayland or desktop GL), and takes SDL from pkg-config and
  a host-built `zipdir`. Every Linux build is at glibc 2.28, by a Buildroot SDK. The desktop's,
  linux-x86_64's, has its SDL3 built in (the launcher's), and linux-aarch64's, cross-built too,
  its SDL2, both without the Wayland window of its own, which needs waylandpp, and both with
  OpenAL Soft built from `Thirdparty/openal-soft` and shipped beside the engine as
  `libopenal.so.1` (`DXE_BUNDLE_OPENAL`), which it finds by its run path, the folder it is in,
  the desktop's PipeWire, PulseAudio or ALSA opened at run time: a system with no OpenAL Soft
  of its own plays
  ([what it is made of](https://github.com/JuggyMcNutty/dxlauncher/blob/linux-x86_64/ports/linux-x86_64/README.md#what-it-is-made-of)).
  The UI's fonts are `DXEngine.pk3`'s.
- **Big-endian machines** (the Xbox 360's PowerPC): the game's files are little endian, and
  every value read from or written to one goes through `LittleEndian`
  (`DXEngine/Utils/ByteOrder.h`), nothing on a little-endian machine: the typed reads and writes
  of a file, a package and an object's stream, and the places that take a struct whole -- a
  mesh's packed vertices, a WAV's 16-bit samples for Low Sound Quality, a demo's packet headers,
  a 565 texture's words for the GPU, the software device's texels and shots; a palette's
  colours, R, G, B and A in memory, read or made as words by shifts (a light's palette colour,
  the nearest colour of one, a snapshot's grey ramp), as the canvas's RGBA images made BGRA
  are, and the low-quality fog map's texels. A WAV's samples of one byte (8-bit PCM, A-law,
  µ-law) and of three (24-bit PCM) are read as the file holds them, dr_wav's big-endian swap
  kept to its 16- and 32-bit words (`Thirdparty/dr_wav.h`, its `DXEngine:` notes). The script's
  bytecode is the engine's own copy, written in the machine's order as it loads. A script
  struct's bool that native code reads -- a particle's and a laser beam's `bActive`, an
  alliance's `bPermanent` -- is the first bit of its word by its mask, as a `UBoolProperty`
  sets it, never a C bitfield, whose bit a big-endian compiler takes from the word's top.
- **The Xbox 360** (this branch, `xbox360`; the port's `engine.cmake` on DXLauncher's `xbox360`
  branch): a title, `DXEngine.xex`, built by xsdk's toolchain (CMake's `XSDK`) and packed by its
  `elf2xex` under a title ID of its own. Everything in it is built with `-mstrict-align`: GCC
  otherwise merges two 32-bit stores into one 64-bit `std` wherever it knows a word's alignment
  alone, and one into the GPU's write-combined memory at an address not 8-byte aligned raises an
  alignment exception that hangs the whole console, as the canvas's tiles did, storing their
  zeros so into the vertex buffer, at the first HUD drawn. The title's stack size is every
  thread's there, each stack committed whole: the title keeps xsdk's 1 MB, and the engine runs
  on a thread of its own with the scripts' 16 MB, the main thread waiting on it. A thread starts
  on its maker's hardware thread there: the scene's workers and the software device's move to one
  each, the scene's four on the other two cores, so that the engine's thread has its core to itself:
  one on its second hardware thread took about half of it, Area 51's bunker 37.3 ms a frame where it
  takes 35.5. The
  title's 480 MB hold its GPU's memory too: the Vulkan device's vertex, index and staging
  buffers take 30 MiB where the desktop's take 148, and the collector's resident figure is the
  title's pages as the kernel counts them (`MmQueryStatistics`). Its Vulkan is vulkan4xenon's,
  linked in: the port's build renames its entry points `v4x_vk*`, so volk's pointers keep the
  API's names, and volk starts from `v4x_vkGetInstanceProcAddr`. The Vulkan device draws its
  scene at ten bits a channel, as the desktop's, with a D24S8 depth buffer, vulkan4xenon's one
  (`SceneTextures.h`): at eight, the present's brightness curve parted the darkest levels into
  steps, the near-blacks black and the darks' hues off. vulkan4xenon samples ten bits by
  nearest alone and draws a blit into 8_8_8_8 alone, any other blit or copy made on the CPU a
  row at a time, the frame's whole time: so the scene reaches the present's image by a draw,
  the present and the bloom's first step read it by nearest at its own size, the render scale
  held at 1 (`SupportsRenderScale`), and the bloom's own images, which its steps filter, are
  B8G8R8A8 (`BloomFormat`). It binds its textures a batch at a time; a texture's
  changed rectangle goes as whole rows, which vulkan4xenon copies straight in, where a part of
  each row it reads back from the GPU's write-combined memory first, slowly. Its staging buffer
  is in vulkan4xenon's cached memory, the CPU's own (`BufferManager::CreateUploadBuffer`),
  which each copy from it into an image, made on the CPU, reads at the cache's speed. From the
  write-combined memory it took before, which the CPU reads at some 40 MB/s, Liberty Island's
  first frame waited 1.4 s on its textures and light maps (bugs.md ENG.64), and with the
  copies vulkan4xenon drew on the GPU from there, those it could, the light maps of some
  surfaces came out wrong, which ones changing from build to build: wall tops lit, a plaque and
  a bench dark, where the desktop's are not (bugs.md REN.97). Its shaders are
  compiled on the console by vulkan4xenon's xost, whose GLSL they keep to (`XENOS`): a vertex's
  flags a float, its bits read by float maths after rounding, as xost interpolates every
  varying, `flat` or not; the pixel's depth from the vertex, not `gl_FragCoord.w`; the dither's
  size given, not queried; the blur's texel step a push constant, not an offset; a mirror's clip
  plane in clip space, `dot(gl_Position, plane)` being the one clip distance xost takes. The
  scene's fragment shader is a variant for each set of flags a draw takes (`SPECIALIZED_FLAGS`),
  what the draw does not use left out, compiled the first time a draw takes it
  (`ShaderManager::SceneVariant`, `RenderPassManager::GetPipeline`): xost runs both arms of every
  branch whose arm samples a texture, so the one shader for all the flags fetched every texture
  and worked out every path for every pixel, 117 instructions and 11 fetches where a wall with a
  light map alone takes 8 and 2, and Liberty Island's GPU took 32.8 ms a frame where it takes
  12.3 with the variants, the frame's picture the same. A detail texture's bands are those the
  surface's nearest corner reaches, the view's depth across a polygon least at a corner. The Vulkan
  device runs on a thread of its own, on the second core's first hardware thread at a priority over
  the scene's worker there (`DXEngine/Xbox360/DeviceThread.cpp`): each call the engine makes is
  recorded with copies of what it was given and made there in its order, so that the device's
  vertices, batches and uploads and the frame's submission to the GPU run beside the engine's work,
  the device called from that thread alone once made, as xsdk's GPU layer is called from one thread
  at a time. What it reads through the copies is what it would have read at the call: a texture new
  to its cache is uploaded at the call itself, the engine waiting; a texture's changed texels are
  written before the frame's first draw of it and not again within the frame, a light map's place in
  its page its own until the map's level goes (`LightmapAtlas`); the frame's draws are all made
  before `Unlock` returns, its submission running beside the next tick, and the engine collects
  garbage and loads maps outside a frame alone; a call that answers waits for every call before it.
  A call that throws on the device's thread is thrown at the engine's next call, the calls
  recorded after it dropped and every call from then on, and each `Lock` after throws, as a
  device lost does: the device draws nothing again. A chunk of calls made larger for one call
  goes back to a chunk's 32 KB once made.
  Each draw's textures, hashed as recorded and again as made, came out the same in 70.7 million
  draws of twelve DXCapture consoles on a desktop build of this branch with the thread switched on
  and in 4 million of Liberty Island's and Hong Kong's on the console. `DXE_DEVICE_THREAD=0` keeps
  the device on the engine's thread. Its
  display has its one mode, the game full screen on it: `TOGGLEFULLSCREEN` and `ENDFULLSCREEN`
  log as the original's and change nothing, vulkan4xenon making a swapchain of the display's
  size alone (`RenderWordsConsole` on the console: both toggles logged, the swapchain kept, its
  shots the run's before). Its sound is SDL3's (`DXE_AUDIO_SDL3`), its two threads, SDL's feeder and
  the engine's mix, on the last hardware thread, where each started on its maker's, the engine's,
  and took turns with the frame there (`SDL_AUDIO_XSDK_HARDWARE_THREAD` in the environment names
  another). The log's lines reach the
  title's log (stderr, beside the `.xex`) and the last run's from a thread of their own, on the
  last hardware thread, handed to it as they are logged (`Logger::WriteBehind`), from the last
  run's start to its save: the console's disk takes up to 0.4 s over a write now and then, which
  held the thread that logged, the game's frame among them (bugs.md ENG.66). What waits for the
  title's log is held to 1 MB, a flood's lines past it left out and counted in a line of their
  own. The title's log
  takes a line in one write, so one datagram on the network log. A collection's
  `Garbage:` line has newlib's heap beside it: its size, the part of it free, the free top a
  trim would give back (the heap gives back its top alone, keeping its high-water mark), and
  the blocks of 256 KB and more, mapped apart from it and given back as they are freed. Its
  light-map pages are 8-bit, B, G, R and A (`LightmapAtlas::PageFormat`), as its device
  uploads them, vulkan4xenon sampling no four floats: each texel clamped, scaled and rounded as
  the device's decoder made it at each upload, a page 4 MiB where four floats take 16; a row's
  casts to the bytes stored eight texels at a time before any is read back (`ToPageRow`,
  `CastsStored`), where each read at once waited on its store. A title
  starts with no command line: the engine's words are the
  launch data the title that started it gave (DXLauncher's, its own RELAUNCH), else
  `DXEngine.args` beside it, one a line, a path's backslashes made slashes, which xsdk takes as
  its own and the C++ library alone splits a path at, but in `--cmdline=`, `--url=` and `-u=`,
  which are no paths; RELAUNCH starts its title again, the new
  words its launch data, the `--env=` words this start took with them. A word `--env=NAME=VALUE`, the console's alone, sets that variable of
  the environment the console has none of, for the development switches: `DXE_DEBUG_PRIORITY`,
  the engine's thread under the debug monitor's priority, so that an engine spinning leaves
  xbdm answering; `DXE_VK_TRACE`, the Vulkan device's trace
  (`DXEngine/RenderDevice/Vulkan/VulkanTrace.h`), each step of its frames in the log as it is
  taken (1: frames, submits and their waits, flushes, clears and uploads; 2: each draw and call
  too, each line given 2 ms to leave), and a heartbeat every 100 ms from the last hardware
  thread, with the trace's line count and the title's free memory: xsdk sends the log over UDP
  to the PC that `net_log.txt` beside the title names, the heartbeat to the port after, so that
  a hang that takes the whole console leaves its last steps on the PC. The released title
  keeps these switches, by choice: each is off unless a word asks for it, and the heartbeat
  goes out only with `DXE_VK_TRACE` and `net_log.txt` both there. A word
  `--return-to=<title>`, DXLauncher's, names the title the engine starts again as it ends,
  which ended itself to start the engine: the launcher's line keeps what it would send (`hello`,
  `ready`, `relaunch <line>`), and those lines and `status <code>` are that title's launch data,
  the hand-back (`MainGame.cpp`, `LauncherLine`). The console's build writes `DXEngine.version`
  beside the title, what `--version` prints (`cmake/xbox360_version.cmake`), which DXLauncher
  reads there in its place: no title runs another and waits for it. Its folder is `game:/`,
  and its home without `--userdir` `game:/DXEngine`. No signals; the computer's name is
  `XBOX360`, `PRIMARYNET`'s address XAM's, and `inet_addr` the engine's own, newlib having none.
  Its keyboard is XAM's (`DXEngine/Xbox360/ScreenKeyboard.cpp`): an editable edit window that
  takes the UI's focus, a save's name or a computer's login, opens it with its text, and the text
  typed replaces the field's and presses Enter, a cancel Escape; a field that keeps the focus
  after is not asked again until the focus has moved. Under DXController's root window
  (`ControllerRootWindow`) the fields its own keyboard types into, opened by the pad's A, are
  left to it: the new game's name, a computer's login, an ATM's account, PIN and withdrawal. A
  dedicated server has a screen on the TV
  (`DXEngine/Xbox360/ServerScreen.cpp`): the map, the console's address and port, the players,
  the uptime and ticks, the title's memory and the log's last lines, a pad's Back stopping it as
  a typed `exit` does. A game has a screen of its own as it starts
  (`DXEngine/Xbox360/StartScreen.cpp`): "DEUS EX" and "Loading", or "Joining <host:port>" for
  a start on a server's address, its dots moving, from `Launching` to the game's window, the
  packages' reads between some 12 s with nothing else on the TV; on a thread of its own, the GPU
  let go of before the render device takes it, and on an error before the window. The title asks XAM for 64 datagram sockets, the game's server pings
  among them, keeping its 32 stream sockets and 16 KB buffers (`MainGame.cpp`,
  `xsdk_network_limits`); `GetLocalIP` answers the console's address, the Save Game screen's
  free space is the drive's by xsdk's `statvfs`, and `MEMSTAT` the title's memory as the kernel
  counts it. The hand-back comes however the engine ended, an exception's end too, made in a
  buffer of the title's own, no memory asked for: where its lines pass the launch data's 1,020
  bytes, or XAM refuses the launch, the status goes alone. An exception no thread caught (the
  C++ library's `terminate`) writes what the log's writer holds, where the log's lock is free,
  and hands back a failing status too (`MainGame.cpp`, `OnTerminate`). A dedicated server alone
  feeds the server's screen its log's lines. A file
  written whole goes first to a temporary whose name, cut with its hash after the cut, stays
  within FATX's 42 characters.
- **A folder removed whole** -- a save's slot by `DELETEGAME`, a save's new and old folders --
  by `Directory::removeTree` (`DXEngine/Utils/File.h`): each folder's entries listed and the
  folder let go before any is removed, a link removed as itself, never what it leads to. The
  Xbox 360's file system will not remove a folder that is held open, as libstdc++'s
  `std::filesystem::remove_all` holds each while it removes what is in it, which left a slot
  that held a folder with part of what it held.
- **A file read from blocks of its own** -- every file opened to be read, but on Windows
  (`ReadFileImpl`, `DXEngine/Utils/File.cpp`): blocks of 8 KB, 256 at most a file, the one
  longest unread taken for the next, a read of a block or more the file's own at once, the
  stream unbuffered so that each block is one read of the system's; each collection closes the
  package streams, their blocks with them. A package is read a few bytes at a time, from here
  and there across its thousands of exports, and the Xbox 360's reads take milliseconds each,
  newlib's stdio reading a 1 KB block at each seek: the console's start, its reads 16 s of 20
  that way, is 12.6 s, 2,444 reads (bugs.md ENG.65). The blocks let go stay in newlib's heap,
  which keeps its high-water mark: the console's title 5.9 MB larger after the menu map's
  collection for them, 2.8 MB after Liberty Island's, the space free for what comes after.
- **Windows**: windows-x86_64's build is llvm-mingw's, Clang on the UCRT, its C++ runtime and
  SDL3 built in and OpenAL Soft beside it as `OpenAL32.dll`, the libraries named to the linker
  where MSVC's `#pragma comment(lib)` named them. It waits as long as it asks
  (`timeBeginPeriod(1)`, where Windows' timer otherwise ticks every 15.6 ms), its log's lines
  end in `\n` alone, as Linux' do, and a dedicated server's `RELAUNCH` starts it again as a new
  process, its standard handles and no others handed on. The crash reporter is MSVC's alone, its
  relaunch to show a report (`--showcrashreport`) too: a crash under MinGW's build leaves its
  exception's code, which the launcher names.
- **The gamepad**: the SDL2 and SDL3 display backends give the pad as polled state
  (`GetGamepadState`), and `GamepadInput` turns it into UE1 joystick keys and axes that
  `User.ini` binds; menus get their own controls. The pad's DXController mode reads every
  attached pad (`GetGamepads`; [the mode](#the-pads-dxcontroller-mode)). DXWidgets builds one
  SDL backend, SDL3's when both are on: linux-x86_64's and windows-x86_64's engines are built
  with SDL3's, linux-aarch64's and the PortMaster package's with SDL2's, the package's SDL2 the
  firmware's own, as PortMaster's rules ask, the Smart Pro's display being its vendor SDL2's
  alone. Each backend also has a virtual pad of its own for the harness's timelines
  ([timelines](DEVELOPMENT.md#timelines)).
- **The launchers' lines**: `--cmdline=` (`OriginalCommandLine`) and `DXL_LAUNCHER_FD`
  (`LauncherLine`) ([running it](#running-it)), with the console's `exec`, and its `open`,
  which takes the rest of its line as the URL, a map's file name among them; `RELAUNCH` passed
  to the launcher, or a dedicated server started
  again by the engine itself (`Engine::Relaunch`, `GameApp::Relaunch`;
  [the menus' settings](NATIVES.md#the-menus-settings)).
- **Fullscreen under SDL** takes the display's mode nearest the size asked for
  (`SDL_SetWindowFullscreenMode` under SDL3, `SDL_SetWindowDisplayMode` and `FULLSCREEN` under
  SDL2), or with none (0x0) the desktop's, borderless (SDL3 with no mode, SDL2's
  `FULLSCREEN_DESKTOP`), on the display the window is on, whose modes and size Screen
  Resolution lists. With `DXE_SDL2_BORDERLESS_FULLSCREEN` (the PortMaster package's build) it
  is always a borderless window covering the display, set up while the window is hidden:
  `SDL_SetWindowFullscreen` deadlocks on a GL window with the Smart Pro's vendor SDL2. The X11,
  Wayland and Win32 windows keep the desktop's mode, the Win32 one a window with no frame over
  the display it is on, whose size alone Screen Resolution lists. In a Wayland session SDL3
  emulates a mode: the frame drawn at its size and scaled to the display by the compositor, by
  choice: Wayland lets no program switch the display's mode.
- **The window's place**: the game's window opens at its size alone, where the system puts a
  new window, as the original's viewport opens at Windows' default place
  ([the window](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/windrv-dll.md#the-window)):
  the Win32 window at `CW_USEDEFAULT`, the X11 one and SDL3's under X11 where the window
  manager puts it, Wayland's where the compositor does. SDL makes a window in the middle of
  its display and keeps its corner as it grows, so SDL3's on Windows and SDL2's are put in the
  middle again for their size, not at Windows' default place. Back from full screen
  (Alt+Enter) it takes its windowed size alone, where the window manager or SDL puts it back,
  the Win32 window where it was, as the original's viewport moves its window back.
- **Maximize** in the game's window toggles full screen, as the original's
  ([Maximize](NATIVES.md#small)); the Fatal Error window maximizes (the host's answer,
  `OnWindowMaximize`). The Win32 window, and SDL3's on Windows by a window procedure over SDL's,
  take Windows' `SC_MAXIMIZE` before the window is maximized; SDL2's, SDL3's elsewhere, the X11
  one (`_NET_WM_STATE`, maximized both ways) and the Wayland one (its toplevel's configure) take
  the window manager's maximize once it is done, outside full screen. Those restore a maximized
  window as it goes full screen and as it comes back: SDL brings a window back from full screen
  maximized as it went, which would be read as Maximize again.
- **The Fatal Error window** is 1500x800 DIPs, or less to fit the work area of the screen it
  opens on, the primary one (its taskbar left out under SDL3, SDL2 and Win32, the whole screen
  elsewhere), centred there. Esc closes it as its close box does; in SDL3's and the Win32
  window on Windows Alt+F4 closes it and Alt+Space opens its window menu. Under the error it
  names the last run's log, which holds the same text: what Copy to clipboard copies lasts, on
  X11 and Wayland, only while the window does, unless a clipboard manager keeps it.
- **The property windows**, the Advanced Options of `PREFERENCES` and `EDITACTOR`'s
  inspectors (`UI/PropertyWindow`), are DXWidgets windows owned by the game's window (a
  dedicated server's on their own, its loop taking their events while one is open),
  344x486 DIPs at the screen's corner or where their `[WindowPositions]` line puts them, the
  X11 window asking its window manager to keep that place (ICCCM's `USPosition`), Wayland's
  compositor placing them as it likes. While one
  has the focus the game lets the pointer go. A colour's "..." opens DXWidgets' colour
  chooser (`ColorPicker`) over the window, which takes its input until OK or Cancel. The
  C++ classes the original's tree shows -- `Core.System`, `Engine.Engine`,
  `Engine.GameEngine`, `Engine.Input`, the client, the render devices, the net driver,
  Galaxy's audio -- are tables of their StaticConstructors' properties
  (`NativeConfigClasses.cpp`), their values the engine's objects' where it keeps one, else
  their ini sections', an array button's change in memory until the class's next save;
  `GET` and `SET` of those classes by name take the same tables. The running game
  engine's `ServerActors` and `ServerPackages` are its class's section's until an Advanced
  Options edit changes them (`Engine::GameEngineList`).
- **The mouse and the keyboard under SDL**: the game's view takes the mouse in relative mode
  (`SDL_SetWindowRelativeMouseMode` under SDL3, `SDL_SetRelativeMouseMode` under SDL2), which
  hides the desktop's pointer, keeps it in the window and gives motion past the screen's edge;
  the UI draws its own. SDL3's relative mode ends as the window loses the focus and is asked
  again as the lock is taken and each time the focus comes back to a locked window. Where SDL3
  refuses it (a Wayland compositor without the relative-pointer or pointer-constraints
  protocols) the view still turns by the pointer's motion, the pointer neither held nor hidden,
  and the log says the first refusal (`Window: SDL refused relative mouse mode`). SDL2
  refuses none: it moves the pointer back to the window's middle instead, where the system
  lets it. Text input is on only
  while the game takes text, its UI holding the keyboard (every modal up grabs it) or the
  console typing (`Engine::TickWindow`, the window's `LockKeyboard`): in play a desktop's
  input method leaves held keys alone, where KDE's press-and-hold accent picker takes a held
  letter in a Wayland window with text input on. On
  Windows, text input off, Alt+Space opens the game window's menu (`SC_KEYMENU`); SDL3's
  mnemonics hint stays off in it, and the Win32 game window keeps every other character typed
  with Alt from `DefWindowProc`, so that none reaches Windows' menu
  ([a key's name](NATIVES.md#small)).
- **The engine's own X11 window** holds the pointer in the window in play while it has the
  focus, as the original clips it to its client area: grabbed and confined, the server's raw
  moves taken through the grab (XInput 2.1), let go as the focus goes and held again as it
  comes back, a lock asked before the window had the focus -- the game's start -- among them
  (on Xvfb, a real X server: the pointer moved 2,000 pixels right stays in the window, and
  leaves it with the focus gone).
- **The engine's own Wayland window** (a dev build's, with waylandpp; no shipped port's, each
  taking SDL3's window) asks the compositor for its frame and draws none of its own, by choice
  (the owner's, 2026-12-12): where the compositor draws none (GNOME's), it has no title bar,
  moved by Super and a drag and closed by Alt+F4. It draws at the compositor's
  scale, its buffers and EGL window made again as the scale changes, a fractional one too, and
  goes full screen on the output it is on. In play the pointer is locked and hidden, its
  relative motion's fractions kept for the next move; a seat with no pointer, a keyboard or a
  touch screen alone, is asked for none. Its text is typed by the locale's compose
  sequences, a dead key's among them, and by the desktop's input method (IBus's, fcitx5's)
  through text-input-v3, on while the game takes text, as SDL3's text input is: what the input
  method commits is typed as typed text is, and what it is composing it shows itself, the game
  drawing none, as the original leaves an IME to Windows
  ([the keys](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/windrv-dll.md#the-keys))
  (`TypeConsole` under `DXCAP_BACKEND=Wayland` with fcitx5 on sway: pinyin's `nihao ` typed as
  20320 22909, where the build before typed 6 characters, bugs.md WIN.35); keys held as it
  gains the keyboard are held, not pressed.
  A GL swap waits for the compositor's frame at most 50 ms, so a window the compositor hides
  plays on at 20 frames a second, where Mesa's own wait held the game; the software device's
  frames go into buffers the compositor has let go. A paste of its text is written as the
  reader takes it, for a second at most, a reader gone ending the write, not the game.
- **The windows' icon** is `DeusEx.exe`'s icon group 128, as the original's windows show it
  ([the frame](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/wizard.md#the-frame)),
  read from the game's `System` folder as a window opens (`DXEngine/Utils/PEIcon.cpp`): its
  32x32 and its 16x16 with the most colours. Windows' `DXEngine.exe` carries DXLauncher's
  drawing as the program's own icon (`Win32Resources/DXEngine.ico`, a copy of the launcher's),
  which Explorer, a taskbar pin and Task Manager show, and SDL3 gives its windows until the
  game's is set: without that file a window there has the launcher's, elsewhere none.

### Settings the launcher exposes

`LauncherSettings` reads the `Gamepad` and `Performance` blocks DXLauncher writes
([the keys](#settings-and-environment)). Render scale is
`RenderDevice::GetRenderScale`: a device whose `SupportsRenderScale()` says so (Vulkan, GL,
software) makes its scene buffers at `GetRenderWidth()` by `GetRenderHeight()` and scales them
to the window as it presents; the viewport, the canvas and the UI see the render size. The scale
is held down so that the larger side is within the device's `MaxRenderSize()`: the software
device's guard band, 8000 pixels, and the GPU's largest image, framebuffer and viewport on the
Vulkan and GL devices. A Vulkan scene the GPU cannot make multisampled is made with one sample
from then on, logged, as the GL device halves a storage its driver refuses. A scene the Vulkan
or GL device cannot make even with its fewest samples, for any error but a lost device or a GPU
reset (its memory short, most often), is made at a lower render scale
(`RenderDevice::LowerRenderScale`), each step half the pixels, down to 0.25, the log naming the
size and scale asked, the error and the scale taken; a new window size or render scale asks the
GPU again. Refused at 0.25, the device fails as at any other error: at its start the software
device takes its place; in play the game ends, the error said.

### The pad's DXController mode

With `Settings.json`'s `Gamepad.DXController` true the pad is read as the scripts of
[DXController](https://github.com/dsgls/DXController), dsgls's mod, take it, in the place of
DXEngine's own pad (`DXEngine/DXControllerPad.cpp`, `DXControllerStick.h`; `GamepadInput` hands
it the ticks); with it false or absent the pad is DXEngine's own, as above. The pad is read only
with `Gamepad.Enabled` and without `-nojoy`; `DeadZone`, `LookSensitivityX`,
`LookSensitivityY`, `InvertY` and `CursorSpeed` are not read. In the mode:

- **Buttons** are a press and a release as each changes: by default A, B, X and Y `Joy1` to
  `Joy4`, the shoulders `Joy5` and `Joy6`, Back and Start `Joy7` and `Joy8`, the stick clicks
  `Joy9` and `Joy10`, the four paddles `Joy11` to `Joy14`, Misc1 `Joy15`, the touchpad's click
  `Joy16`, the d-pad `JoyPovUp`, `JoyPovDown`, `JoyPovLeft` and `JoyPovRight`, Guide and Misc2 to
  Misc6 nothing. The triggers are axes alone.
- **Axes** go from -1000 to 1000, up positive: the left stick `JoyX` and `JoyY`, the right one
  `JoyU` and `JoyV`, the triggers `JoyZ` and `JoyR` (0 to 1000). A stick has a radial dead zone,
  the rest of its travel rescaled from 0 and shaped by its curve (linear; power, u to the power;
  expo, (1 - e)u + eu³; sigmoid, a logistic of its steepness about its midpoint stretched to
  pass through 0 and 1, blended with u by its strength), the right one then scaled. A trigger
  gives nothing up to its threshold, then a straight line to full travel. `InvertLookY` turns
  `JoyV` round. An axis not at 0 is sent every tick; the first tick back at 0 sends one 0,
  never a release.
- **Each event** goes to the console's `KeyEvent` first, then to the root window, then to the
  key's binding, whose `Axis` adds its speed x the value x 0.01 at the event, as a mouse's
  move, the value first multiplied by the tick's time x 120 (the time held to 0.2 s), so that a
  stick turns the view as fast a second at any frame rate as with the mod's own launcher at
  its 120 frames a second; the console and the root window are given the value as it is
  ([where it differs](NATIVES.md#the-pad)). There are no menu controls of the pad's own.
- **One pad** is followed: the first attached, until a button pressed or a stick pushed past a
  quarter of its travel on another makes that one active. Every button held is released and
  every axis not at 0 sent its 0 before a switch, as the active pad goes (the next attached
  taking over), as the window loses the focus and at a `GamepadReload`, a button held through
  a `GamepadReload` pressed again only once it has come up; while the window has no focus no
  pad is read. The log says which pad's family is active (`DXController: the PS5 pad
  active`) and when it goes.
- **The system ini** holds four sections, read as the engine starts, before the mod's
  classes read their config, and at each `GamepadReload`:
  - `[DXController.ControllerSettings]`: `StickDeadzoneLeft` and `StickDeadzoneRight` (SDL's
    units, 0 to 32766, 3500), `StickCurveLeft` and `StickCurveRight` (`Linear`, `Power`, `Expo`,
    `Sigmoid`; `Power` and `Sigmoid`), each side's `StickCurvePower` (0.1 to 10, 2),
    `StickCurveExpo` (0 to 1, 0.5), `StickCurveSigmoidSteepness` (1 to 12, 8),
    `StickCurveSigmoidMidpoint` (0.15 to 0.85, 0.7) and `StickCurveSigmoidStrength` (0 to 1, 0.9),
    the side's name after each (`StickCurvePowerLeft`), `StickScaleRight` (0.1 to 1, 0.4),
    `InvertLookY` (False) and `TriggerThreshold` (0 to 255 of a trigger's travel, 30). A key
    missing is written with its default; a value that does not read keeps the default.
  - `[DXController.GamepadButtonMap]`: a button by SDL's name (`a`, `b`, `x`, `y`, `back`,
    `guide`, `start`, `leftstick`, `rightstick`, `leftshoulder`, `rightshoulder`, `dpup`,
    `dpdown`, `dpleft`, `dpright`, `misc1`, `paddle1` to `paddle4`, `touchpad`, `misc2` to
    `misc6`) = a key's name without `IK_`, its number, or `None`. The defaults stand first, then
    the lines, the later of two for one button winning; a button put on a stick's or a
    trigger's key, or on a key another button has, is refused and logged, the one a line moved
    going back to its default or, that taken, to `None`. Each button missing is written with
    its default.
  - `[DXController.GamepadAxisMap]`: a source (`gyro.pitch`, `gyro.yaw`, `gyro.roll` in
    radians a second; `accel.x`, `accel.y`, `accel.z` in metres a second squared; `touchpad.x`,
    `touchpad.y`, -1 to 1 while it is touched, up positive; `joyaxis.N`, the joystick's own axis
    N from 0, -1 to 1) = a key's name, then `Scale=` (1000) and `Deadzone=` (0, in the source's
    units) if wanted: the source, 0 within its dead zone, times the scale, held within -1000 to
    1000, sent as the sticks are. A key a stick, a trigger, a button or an earlier line has is
    refused and logged. The gyro and the accelerometer are switched on on every pad only while
    a line reads them. The section is never written.
  - `[DXEngine.GamepadShift]`, DXEngine's own, for a pad with fewer controls than the mod's
    layout asks (DXLauncher writes it for a PortMaster device with one stick or none):
    `Shift=` a button by SDL's name, `lefttrigger` or `righttrigger`, or `None`; `DpadWheel=`
    `True` or `False`; and a button = the key it sends while the shift is held, by the key's
    name without `IK_`, its number, or `None`. A key a stick's or a trigger's, or one an
    earlier line has, is refused and logged; a button not named sends its own key under the
    shift. The section is never written. The log says what it set (`DXController:
    DXEngine.GamepadShift: the shift lefttrigger, 11 buttons shifted, the d-pad steering the
    wheels`).
- **The shift and the wheel.** The shift sends nothing of its own: a trigger that is the shift
  sends no axis, a button no key. A button pressed while it is held sends its line's key, and
  its release that same key, the shift let go first or not. With `DpadWheel`, while a button
  whose press sent `Joy5` or `Joy6` is held (the mod's weapon and augmentation wheels, ten
  slots of 36 degrees, the first at the top, clockwise), the d-pad sends no key and steers the
  right stick instead: up the top slot, down the bottom one, right and left a slot round,
  again after 0.4 s held and every 0.15 s after; `JoyU` and `JoyV` are the slot's direction at
  full travel. The shoulder's release goes first, the stick's 0 after it, so the mod's wheel
  takes the slot it was on (`PadShiftConsole` with `tools/dxcap/timelines/pad-shift.txt`).
- **The console's words**, after all of the original's: `GamepadReload` releases everything
  and reads the three sections again; `GamepadSampleCurve Left|Right <n>` answers n values
  (2 to 256) of the stick's output, 0 to 1, at even steps of its travel, `%.4f` each,
  comma-separated; `GamepadGetRawMag` answers `L=<f> R=<f>`, each stick's distance from its
  centre, 0 to 1, as last read; `GamepadGetInfo` answers the active pad's family (`Xbox360`,
  `XboxOne`, `PS3`, `PS4`, `PS5`, `SwitchPro`, `JoyconLeft`, `JoyconRight`, `JoyconPair`,
  `GameCube`, `Standard`, `Unknown`), or `None`.
- **The windows**: the SDL3 and SDL2 backends read every attached pad
  (`DisplayBackend::GetGamepads`), a PortMaster firmware's own SDL2 among them (the Smart Pro's
  has no Misc2 to Misc6 and no GameCube family); the X11, Wayland and Win32 windows read none,
  the words then answering `None` and 0.

### Rendering

The renderer's CPU work is lighter than Surreal Engine's:

- **Light maps** are lit only where a light reaches; a map whose animating or moving lights
  changed is built, converted and uploaded again only where they reach, now or at its last
  build, each light's shadows unpacked only there (`LightmapBuilder::FindAddedLights`,
  `TextureInfo::UpdateWidth`). A light over 256 texels or more adds to the map through a table
  of its own, what each illumination from 0 to 255 adds to each channel, made once a light, its
  texels' casts to whole numbers stored eight at a time before any is read back
  (`CastsStored`), the table's values and a shadow's texels a table's floats of the whole
  numbers (`WholeFloat`): the Xbox 360's core moves a value between its integer and
  floating-point registers through memory, each read waiting on its store, four times a texel
  where the cast was each texel's. The same values; a large light's texels a quarter faster on
  the desktop, and Area 51's bunker's frame some 0.5 ms shorter on the Xbox 360.
  A map's lookup, each frame for each surface drawn, reads what it asks of each light -- whether
  it animates, is LE_OmniBumpMap, bDynamicLight, bSpecialLit or bStatic -- from what the light's
  check takes once a frame (`LightSystem::CheckLight`), where each surface read the actor's
  properties again, each a miss in the cache: none changes while the frame draws. Liberty
  Island's lookups 1.67 ms a frame on the Xbox 360 where 2.05.
- **The light tree** and each surface's lights that can move are kept while no light changes,
  the level's surfaces' apart from each mover's, with the map it last drew.
- **Fog maps** take only the fog lights a line of sight from the eye to them can cross (their
  sphere against the pyramid from the eye to the map's corner texels,
  `FogmapBuilder::Reaches`); a map no fog light reaches stays all clear, its texels neither
  placed nor built, sent once as it clears, and kept on its surface, whose passes go by
  whether it has one (`LightSystem::UpdateFogmapTexture`).
- **The clipper's occlusion grid** is one row per image row and one column per image column
  up to 16384 a side (`BspClipper::MaxWidth` by `MaxHeight`), each row's spans in a cache line
  of its own while 15 fit, then on the heap (`BspClipper::ClipRow`); its non-SSE (ARM) build,
  as its SSE one, skips the clip for a triangle wholly inside the view (Surreal Engine's tested
  a vertex's index there, not a distance's sign, and clipped every triangle); a surface is clipped once
  and filled into the grid as one polygon, a span to a row (`BspClipper::DrawPolygon`); a span
  that closes a gap in a row goes on into the gap after it (`BspClipper::DrawSpan`; Surreal
  Engine's passes that gap over, leaving it open, so what lies behind counts as showing and is
  drawn).
- **One-sided surfaces** seen from behind are skipped before the visibility test, and a
  surface's points are gathered only when a test needs them.
- **The walk's geometry ahead** (`WalkAhead`): what of the visibility walk reads the view
  alone, worked out on the scene's workers as the walk goes -- a node's box projected to its
  rectangle (`BspClipper::ProjectBox`), a level polygon clipped, projected and each row's ends
  found (`BspClipper::ProjectPolygon`) -- for the nodes the last walk of the view visited, in
  its order, a polygon only where its node's box passed then and it faces the eye. The walk
  takes each one that is ready, works any other out itself by the same functions, and makes
  every test and fill of the grid itself (`BspClipper::TestBox`, `CheckSurface`), in its own
  order, so that it decides as it would alone: checked beside the walk working all out itself,
  every box and polygon taken the same, on the desktop and the Xbox 360. The main view's frame
  and a ViewportWindow's, which the renderer keeps, have a last walk, and so does the sky's
  frame of one, made anew each time it is drawn, its walk ahead the kept frame's
  (`VisibleFrame::SkyAhead`); a mirror's or a warp zone's frame works all out itself, as does a
  walk STAT OCCLUSION times, or with `DXE_WALK_AHEAD=0`. A warp zone's `Generate`, a script
  run mid-walk, stops the workers first and the walk works the rest out itself
  (`WalkAhead::Abandon`). As the walk goes, the nodes the last walk visited next are fetched into
  the cache, four visits ahead a node's lines and its entry, two ahead its surface
  (`WalkAhead::Fetch`). A sky surface takes its rows from the workers as well, its spans appended
  to its sky zone's frame's (`BspClipper::CheckPortal` into an array), where each made an array
  of its own, copied into the frame's: 1.8 ms of Liberty Island's frame on the Xbox 360. A
  portal's frame fills its grid but where the portal's spans show from bits each span marks,
  in whatever order they came (`BspClipper::Setup`), where they were sorted by row and x0 each
  frame; its grid's rows made at its first set-up, at the frame's size, where a portal's frame
  made a 4K grid's 2,160 first; a span 8 bytes, its row 32 bits.
- **The actors' places in the BSP**: a static actor, which does not move, is filed when the
  level sorts its actors (static first, as the original's), then a sixteenth of them a frame,
  in turn, should a script change one's look; only those with a render iterator are visited
  each frame (`RenderSubsystem::UpdateStaticActors`). The dynamic ones are filed each frame,
  an actor's mesh box kept while its mesh and the bits of its place, pre-pivot, turn and draw
  scale stay the same (`UActor::BspInfo.MeshBox`), the actors ahead fetched into the cache
  (`DXE_PREFETCH`), the boxes made on the scene's workers and filed in the level's order.
- **The occlusion proxies**: the level's actors that may take one, and a mesh's render box, are
  gone through once a scene, at its first frame, the sky's and the mirrors' frames taking them,
  and again after any script has run since (a scripted texture's, a warp zone's `Generate`;
  `Frame::ScriptRuns`) (`RenderSubsystem::ProxyCandidates`), a hidden actor passed over on that flag first and the
  actors ahead fetched into the cache; the level's actors in runs and each frame's rectangles
  on the scene's workers, what they find taken up in the level's order. A mesh's render box is
  kept with the actor while what it is made from is the same bit for bit -- its mesh, place,
  pre-pivot, turn, draw scale, particles flag, animation and frame of it
  (`BspInfo.ProxyBox`), let go of as its mesh dies in a collection --, where each of a scene's
  frames made every one again: Liberty
  Island's 295 a frame, its rectangles 0.50 ms on the Xbox 360 where 0.78.
- **Movers' mirrors**: each frame looks only at the movers with a mirrored face, found with the
  static actors (`RenderSubsystem::MirrorMovers`).
- **The level's lights** each frame (`LightSystem::BeginFrame`): found among its actors in runs
  on the scene's workers, the actors ahead fetched into the cache, each run's in order, then
  taken in the level's order, a flickering light's draw of the random numbers and an animating
  light's stamp among it, as when the actors were gone through one by one.
- **Light maps in shared pages** of 1024 texels a side (`LightmapAtlas`), each map placed when
  it is first built at its size, with a border of 4 texels repeating its edges: a surface's
  points lie between its map's first and last texel centres, where the bilinear filter takes
  the edge texel, as `D3DDrv`'s does though it wraps, and the border gives the anisotropic
  filter the same past them; a map too large for a page is drawn on its own. The surface is
  given the page at the map's place (its pan moved by it), which the devices draw as any
  texture, and a map's change is sent as a part of its page. A map with a page keeps no texels
  of its own: each build is written into one scratch map, then into its page, and its static
  part is kept as bytes, three a texel, the builder's whole numbers of 0 to 127 exactly. Kept as
  floats, a map's own copy and its static part held some 48 MB of Liberty Island's maps when the
  whole island had been seen, and the Xbox 360's title ran out of memory as it was explored. The
  opaque surfaces are drawn by
  zone, texture and light map ([draw order](NATIVES.md#draw-order-and-movers)), so a run of one
  texture and one page is one batch where descriptor indexing is missing (the Smart Pro's).
- **Meshes**: a LOD mesh's each vertex animated, lit and fogged once a draw, a plain mesh's
  worked at each face's corners; a run of faces with one texture drawn in one device call, set up
  once (the GL device's `DrawGouraudTriangles` too).
- **Meshes worked out on worker threads**: while the BSP's opaque surfaces draw, each mesh
  actor's own LOD mesh but a particles one is worked out on the scene's workers
  (`RenderSubsystem::SceneWorkers`: the CPUs the process may run on, six at most, none on one,
  `DXE_SW_THREADS` as the software device's), its vertices placed at the frame's pose, their
  normals made and each lit, as its draw would, the actor's lights set up before on the frame's
  thread in the actors' order as its first draw sets them up (`VisibleFrame::StartMeshes`,
  `MeshPrep`), and its faces gone through as its draws go through them: those within the budget
  with a texture, each one's corners, texture coordinates and pass, whether it faces away, and
  which corners an unlit face before it has made unlit (`PreparedFace`). Its draws, the opaque
  pass's and the translucent's, take them, the frame's thread left the textures, the batches and
  the device in the faces' order, while the draw's flags and the texture slots it fills are those
  the worker found and STAT MESH is not shown, whose figures the faces count; else, and for what
  the actor holds, the draw works its own out. A script about to run while they are live (`Frame::ScriptRunHook`) waits for the
  workers and drops their work, the lights set up for an actor not yet drawn undone, so each
  draw from there works its own out: a script can move an actor before its draw. The picture is
  the same: 1.4 million draws of five consoles' runs checked against the work done as it was,
  each vertex's place, normal and light the same bits; and every draw that took the faces
  worked out ahead checked against its own way (`DXE_MESH_FACES=check`), its batches the same
  bytes, over a tour of Liberty Island and four maps' AI runs on linux-x86_64 and three maps on
  the Xbox 360.
- **A portal's spans** are put in order by row in linear time, not sorted (`SortPortalSpans`).
- **The water's step** takes a place round a texture's power-of-two sides by its low bits, as
  the original's masks take it, not by remainders, and keeps its copy of the fields from step
  to step (`FireEngine::WaterPass`). A wet texture's texels are shifted eight at a time, their
  shifts read and their texels stored at once (`FireEngine::ApplyWet`): a byte read just after
  the one before it was stored waited on that store on the Xbox 360's in-order core, 1.10 ms a
  step of Liberty Island's 256 by 256 where it takes 0.24; one its own source a texel at a time.

Deus Ex's look, as `Render.dll` and `D3DDrv.dll` make it, is described by feature in
[`NATIVES.md`](NATIVES.md); its code is in `DXEngine/Render/` (`VisibleFrame.cpp`,
`VisibleMesh.cpp`), `DXEngine/Light/` and
`DXEngine/Packages/Engine/Resources/Textures/` (`FireEngine.cpp`, the fractal textures).

Every device draws a 3D frame's polygons half a pixel right of and below where its projection
puts them, as `D3DDrv` draws the original's
([the scene's pixels](NATIVES.md#the-scenes-pixels)):
`PolygonShift` before the frustum in `SetSceneNode`, for a frame with
`SceneNode::PolygonsAtFX15` (`VisibleFrame::SetupSceneFrame`'s, a mirror's, sky's, warp zone's
and viewport window's among them, and `DrawClippedActor`'s). A canvas's frame and the coronas'
take none, and a sprite's quad is moved back by it at its depth (`VisibleFrame::TileOffset`);
the frame's `Projection`, which the clipper and the HUD's projections use, keeps the middle.

**Which device draws** (`Engine::ChooseRenderDevice`): with `-nohard`, the software device, as
the original's; else the `Type` `Settings.json` names; else the device the game's ini names
(`GameRenderDevice`): the software device for `SoftDrv.SoftwareRenderDevice`, the Vulkan device
for any other. A GPU device that does not start -- no driver, none it can use, or one that
cannot make the first frame's scene buffers, pipelines or swapchain, which each GPU device makes
at its start -- gives way to the software device, the window made again for it, full screen as
the settings have it but with
`-noddraw` ([the command line](NATIVES.md#the-command-line)), and the error in the log
(`Engine::CreateGameWindow`), as the original's `WindowedRenderDevice` takes
`GameRenderDevice`'s place ([the software device](NATIVES.md#the-software-device)). A GPU device
that finds only a CPU driver, Mesa's lavapipe, llvmpipe or softpipe or Microsoft's Basic Render
Driver under the D3D11 device, counts as not starting, the
software device being the faster on the CPU
([against Mesa's](#the-software-device-against-mesas)); with `"CPUDriver": true` it is asked
for: the Vulkan device takes lavapipe, the GPUs passed over, and the GL device llvmpipe
(`LIBGL_ALWAYS_SOFTWARE=1`, set before GL loads; on Linux alone: on Windows the GL device draws
through the GPU's driver whatever the key). The log names the driver either draws through.

**The bloom** (`"Bloom"`, the Vulkan, GL and D3D11 devices): what of the world's frame and the
weapon lies over half the scene's range, by a pixel's brightest channel and eased in over a knee
of 0.1 below that, is taken as the world ends (`RenderDevice::TakeBloom`), blurred over four
halvings at `BloomAmount`'s spread and added into the scene there, so the HUD's and the menus'
windows, drawn after it, stay sharp, and the screen flash and the menus' masks, drawn over the
world after it, cover it as they cover the world
([the screen flash](NATIVES.md#the-screen-flash)). The threshold is under 1, as the devices'
ten-bit scene buffers hold no more: Surreal Engine's of 1 blooms only what a float buffer's
blends push over it. The D3D11 device's
passes bind samplers of their own, as the others' do: the bloom, the present and the
gamma-corrected read-back sample the image linearly, held at its edges, and the present the
dither texel for texel, repeated.

**The Vulkan device**: the game tick, and the next frame's work up to its first vertex -- the
scripts' PreRender, the scene's filing and visibility --, run while the GPU draws the previous
frame (`CommandBufferManager` keeps one frame in flight, and `WaitForFrame()` collects it before
anything it uses is touched: at the frame's first vertex (`ReserveVertices`) or texture uploaded
whole, or before a texture cache cleared or the scene's images made again; what a frame lets go
is deleted once that frame has been drawn. On the Xbox 360, its GPU's frame then 33 ms, the
device's Lock had waited for it 18.5 ms of Liberty Island's 105.5 ms frame; the wait at the
first vertex took 0.01 ms, the frame 89.1); the swapchain is made again for a new
size asked, not for an extent the surface clamps, after waiting for the device; one the driver
refuses is logged once with its result and tried again at each frame, its present pass made
only with it). Without every descriptor-indexing feature its bindless set uses (partial
binding, runtime arrays, non-uniform indexing, update-after-bind, a variable count) and room
for that set, it binds a descriptor set per
batch instead of bindless textures. A clamped tile's sampler mirrors once and clamps where the
GPU has `VK_KHR_sampler_mirror_clamp_to_edge`, else clamps to the edge, the same texels, as
the GL device falls back. Its swapchain takes an 8-bit UNORM format in the sRGB colour space,
never one that encodes sRGB itself, the present writing the frame's gamma. With vsync it presents
FIFO, a late frame held to the next refresh, never torn; without, immediate presents, else
mailbox where the compositor offers no immediate ones (GNOME's Wayland), else FIFO.
A mirror's frame alone is clipped at its plane, its `NearClip`, by a clip distance; every frame
at the near and far planes, its depth never clamped, as `D3DDrv`'s is cut there
([the near plane](NATIVES.md#the-near-plane)). Without `shaderClipDistance` the mirror's
frames take scene pipelines of their
own that discard what lies behind the plane, and no other draw has a discard.
It decodes on the CPU what the GPU cannot sample or filter: BC1, RGB8, RGBA32F, and converts
the lightmaps for upload in NEON on ARM. A mip bigger than its 64 MB staging buffer goes up in
bands of rows. Its scene buffer, post-process images and bloom levels are A2B10G10R10, as the GL
device's are RGB10_A2 and the D3D11 device's R10G10B10A2 (`SceneTextures::SceneFormat`): every
blend clamps at 1, as `D3DDrv`'s
8-bit frame clamps it, where Surreal Engine's 16-bit float keeps a modulated blend's 2 x src x
dst for the draws after it; `LightConsole`'s Spotlight0 comes out block for block as on the GL
device, `DrugConsole`'s HUD windows over the drugged view within a level of it. Its shots copy
the ten bits out and make them bytes as the GL device's `ReadPixels` does, where a blit to BGRA8
would round them to the nearest byte, the drugged frame 1% dark. Its draws take no depth bias,
as the GL device's take none, nor do `D3DDrv`'s but its detail passes
([detail textures](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/d3ddrv-dll.md#detail-textures)):
a translucent draw biased by its slope shows through the opaque one in front of it from afar,
an augmentation canister's inner glow through its shell (`CanisterConsole`). A mover's surfaces
take a step and a slope of 1 toward the viewer, and a polygon the brush tracker filed in the
plane of a level surface a step away from it, on Vulkan, GL, D3D11 and the software device
(`SurfaceInfo::DepthBias`; the Vulkan scene pipelines' dynamic depth bias, set as it changes,
GL's `glPolygonOffset`, D3D11's rasterizer states' `DepthBias` and `SlopeScaledDepthBias`, the
software device's own;
[draw order and movers](NATIVES.md#draw-order-and-movers)). A tile is snapped to whole pixels
only where the scene has more than one sample, a GPU held to one drawing it as Off does.
Multisampled, its scene shader
reads a texture at the pixel's centre, as without multisampling: `TileConsole` on RADV, at 2x
and 4x, draws its grey boxes pixel for pixel as without it, the `FontMenuHeaders` text at 1.00
of `D3DDrv`'s brightness block for block. Read at a covered sample (`centroid`), as the GL
device's shader reads it, a pixel two triangles share, along a tile's diagonal, takes skewed
derivatives on RADV, and with them another mip; on Mesa's radeonsi the GL device's tiles stay
within a level of their picture without multisampling. It draws on the GPU fit to draw named
`"Device"`'s text, else the first whose name holds it, without regard to case, the CPU driver
never matched (`"CPUDriver"` alone takes it); with no `"Device"`, or one that matches none, which
is logged with the names of the GPUs that are fit, on the first GPU by type, discrete, then
integrated, virtual, other and the CPU, a layered driver (Dozen) after a native one of its type,
and within those in the loader's order, so the system's choice (Windows' graphics preference,
`DRI_PRIME`, `MESA_VK_DEVICE_SELECT`) counts only between GPUs of one type: a hybrid laptop's
discrete GPU is taken over its integrated one whatever the system prefers. The log names the GPU
taken and why (`[vulkan] GPU taken, <name>: <why>`); a GPU passed over for a missing extension
or queue is logged with what it lacks, and one without `samplerAnisotropy` filters without it.

**The GL device** runs desktop GL 4.2+ and OpenGL ES 3.1+ from one code path: `RenderAPI::GLES`
and `RenderDeviceType::GLES`, an ES 3.1 context from every Linux window backend (SDL2 and SDL3
through `SDL_GL_CONTEXT_PROFILE_ES`, set before the window is made, as SDL chooses a Wayland or
KMSDRM window's EGL config by it as it makes the window, X11 and Wayland through EGL with the ES3
bit; the engine's own X11 window's EGL path needs EGL 1.5, a vendor's EGL 1.4 -- Mali's,
PowerVR's -- given the software device there, by choice, the owner's, 2026-12-12: the launchers
run the engine in an SDL window), and `IsGLES`
read at init from `glGetString(GL_VERSION)`. It draws at the render scale, as the Vulkan device
does ([the setting](#settings-the-launcher-exposes)). The same shader sources compile as GLSL ES
3.10 (`CompileGlsl` prepends the version and highp precision; the sources keep to `u`-suffixed
masks, float literals and `std140` push-constant blocks). No desktop-only calls: `glClearDepthf`
and `glDepthRangef`, `glDrawBuffers` for every `glDrawBuffer`, no `GL_DEPTH_CLAMP` or
`GL_MULTISAMPLE` on ES, the plain blend calls, the null texture as `UNSIGNED_BYTE`. It asks for
GL errors once a frame, not at each flush of its batches and each texture upload: every
`glGetError` makes Mesa's GL thread finish all it has queued. An error in a frame (`Lock`,
`Unlock`, a texture made, a read-back) is logged with its names, each line once, and the game
goes on, the call that erred having done nothing (one naming a lost context ends it, named);
one where a thing is made at the device's start fails it, named, and the software device draws.
A draw sets only the state that
differs from the last draw's (`DrawState`: program, samplers, textures, blend, depth), forgotten
wherever else that state is set.

- **ES 3.1, not 3.0**: the shaders bind their samplers with `layout(binding)` and place their
  stages' variables by `layout(location)`, which GLSL ES 3.00 lacks, and the multisampled scene
  buffers are ES 3.1's (below), attached by `glFramebufferTexture2D`; nothing is ES 3.2's, so an
  ES 3.1 GPU (Mesa's v3d, Panfrost on Mali Midgard) draws (`ProveConsole` with
  `gles-settings.json` under `MESA_GLES_VERSION_OVERRIDE=3.1`: OpenGL ES 3.1, both shots, where
  no context was made and the software device drew). `gl_FragCoord.w` is 1/w on ES as on
  desktop, so the detail bands fall at the same distances on ES as on desktop.
- **Antialiasing on ES**: the multisampled scene buffers are made with ES 3.1's
  `glTexStorage2DMultisample`, as ES lacks desktop GL's `glTexImage2DMultisample`; on either,
  the samples are halved until the colour's format and D32F each take them, by the counts the
  driver lists for each (`glGetInternalformativ`), and a storage or a scene framebuffer the
  driver refuses gets half, from then on, logged. It works on the desktop's ES context;
  DXLauncher keeps antialiasing off on a PowerVR, the Smart Pro's GE8300 among
  them, whose resolve is speckle.
- **The desktop context**: every window backend, Windows' own too, asks for a desktop 4.2 core
  context, as the shaders are GLSL 4.20 (`CompileGlsl` prepends `#version 420`): a driver
  without 4.2 fails at the context, not at a shader, with the window's error: the SDL windows'
  is SDL's own reason for the context it could not make, the Win32 window's names 4.2, the X11
  and Wayland windows' is EGL's error code. Each asks for a context lost on a GPU reset where
  the driver offers it (GLX's or WGL's robustness extension, EGL 1.5's attribute for desktop GL,
  EGL's robustness extension for ES; SDL2 passes none to EGL),
  one without it where the driver refuses that, and the device reads the reset status at each
  `Lock`: a reset ends the game, named ([a lost device](NATIVES.md)). The vertex
  shader writes the texture's coordinate at a covered sample (`centroid`), as the fragment
  shader reads it: before GLSL 4.30 the two stages must agree, or a strict driver refuses the
  link.
- **The vertices** stream through CPU staging arrays, each flush uploading the range written
  since the last one (`glBufferSubData`): mapping the buffers' unused tails on every flush
  costs most of the GE8300's frame. Its persistent mapping (`GL_EXT_buffer_storage`, which
  Port Ex Machina's `tools/probes/probe-gles-sampler.c` finds working) the device does not use.
- **The scene buffers** are RGB10_A2 (by choice; `Hdr` is the
  Vulkan and D3D11 devices', from an scRGB swap chain; no window gives GL a float or HDR
  framebuffer, so the setting is not taken here): darks banded less than in `D3DDrv`'s 8-bit
  frame, as in the Vulkan device's, at 32 bits a pixel
  (`LightConsole` under 02_NYC_Underground's `Light33`, gamma-corrected: 63 levels under 64
  where RGBA8 gives 54, no gap over 2 where it leaves 6). ES's too: the Smart Pro's GE8300
  draws, resolves, samples and reads them, their ten bits kept (Port Ex Machina's
  `tools/probes/probe-gles-scene.c`), at no cost to its frame. A driver whose scene framebuffer
  of RGB10_A2 comes up incomplete gets RGBA8 (logged). The single-sample colour buffer and the
  post-process image are made with immutable storage (`glTexStorage2D`), which takes a format
  alone; a multisampled one by `glTexStorage2DMultisample` on ES, by `glTexImage2DMultisample`,
  mutable, on desktop GL. They hold the frame top row first, so a scene
  drawn in a window (a security camera's view on its computer) lands where the Vulkan device
  puts it: its viewport is placed from the top, where Surreal Engine's places it from the
  bottom.
- **BC1** without `EXT_texture_compression_s3tc` and RGBA32F (the lightmaps) without
  `OES_texture_float_linear` are decoded to RGBA8 on the CPU, and BGRA8 goes up as RGBA8, red
  and blue swapped, ES taking no BGRA upload.
- **A texture's levels** are those of its mip count (`GL_TEXTURE_MAX_LEVEL`), each its own
  size; a level with no mip of its own, a misfit one or one short of its bytes is zeros -- a
  DXT1 texture's levels made by their uploads (`glCompressedTexImage2D`), as ES takes no
  compressed format in `glTexImage2D`, zero blocks there -- so the chain is whole. A texture
  whose top mip is short of its bytes, or larger than the driver's `GL_MAX_TEXTURE_SIZE`, is a
  white texel, as on the Vulkan device.
- **A new window size** changes the scene buffers alone: the textures stay, as the Vulkan
  device keeps them.
- **The samplers** set no `GL_TEXTURE_LOD_BIAS` on ES (no ES sampler has it), the scene shader
  taking `LODBias` in its lookups there instead (`LOD_BIAS`: `texture()`'s bias, the detail
  texture's `textureGrad` gradients scaled by 2 to its power), anisotropy only
  with `EXT_texture_filter_anisotropic` or `ARB_texture_filter_anisotropic`, or GL 4.6, on
  desktop GL as on ES, and `GL_MIRROR_CLAMP_TO_EDGE` only where a probe at init finds the
  driver takes it (else `CLAMP_TO_EDGE`).
- **`ReadPixels`** reads the frame at the size it was drawn (`LastFrameSize`, not the
  window's), the right way up, the gamma-corrected one too (Surreal Engine's is an `#if 0`
  stub of D3D11 code, its shots black), RGB10_A2's to bytes by a 4×4 ordered threshold
  (`RenderDevice::TenBitRowToBytes`, the Vulkan device's shots' too), so that a region's mean
  is the buffer's: the driver's rounding to the nearest byte reads the darks a tenth of a level
  under, 1023 not being four times 255 (`MeshConsole`'s pier 0.7% darker). The gamma-corrected
  frame, which the present has dithered to bytes already, is read back by rounding. `Exit()`
  runs once and tolerates a failed unmap, as the intro can end the game after the window's
  context is gone.
- **The post-process passes bind their own samplers**, as the Vulkan device's do: the present,
  the bloom and the gamma-corrected read-back sample the image linearly, held at its edges, and
  the dither texel for texel (`PresentPass.PPLinearClamp`, `PPNearestRepeat`). A sampler object
  on a unit overrides the texture's own state, and the scene's draws leave theirs bound
  (`DrawEntry`): without its own, the render-scale upscale would take the last draw's,
  point-sampled after the HUD's text.
- **Anisotropy** (8) goes on the smooth scene samplers, as the Vulkan device's, where the driver
  has it (`CreateSceneSamplers`); the NoSmooth ones point-sample with none, as `D3DDrv` does,
  where a driver's anisotropy on a nearest filter averages several texels from a finer mip.
- **Depth is clipped** at the near and far planes, as on the Vulkan device and ES
  ([the near plane](NATIVES.md#the-near-plane)): `DepthClipEnable` is D3D11's, on for the
  scene and off, a clamp, for the passes after it.
- **A mirror's frame is clipped at its plane** by a clip distance, as the Vulkan device's:
  `GL_CLIP_DISTANCE0` is on only in a frame whose `NearClip` is not the default, so the main
  frame draws as it would without it, and off for the passes after the scene. ES has clip
  distances only with `EXT_clip_cull_distance` (its directive the line after the version).
  Without it, as on the Smart Pro's GE8300, a mirror's frame is drawn by twins of the scene's
  two programs that discard what lies behind the plane, and no other draw pays for a discard,
  which costs a tile-based GPU its removal of hidden surfaces before shading. The discard gives
  the clip distance's picture (`MirrorConsole`'s `Straddle` on Mesa with the extension set
  aside, within 0.03 of a level) at no cost to the GE8300's frame.
- **The screen flash** is a quad on the near plane, z -1 and depth 0, where the Vulkan device's
  z 0 is: at z 0, GL's depth 0.5, the depth test would pass it only where the windows draw
  nothing solid, leaving their text, bars and icons out of the flash.

**The software device** (`DXEngine/RenderDevice/Software/`) draws on the CPU, for a machine
whose GPU has no driver: its window is a bitmap's (`RenderAPI::Bitmap`), its frame BGRA8, as
`D3DDrv`'s 8-bit frame, with a float depth buffer, both at the render size. It records a frame's
calls, copying each scene node and vertex, and draws them on a thread for every CPU the process
may run on (its affinity mask, a cgroup's quota), the game's among them (`SoftwareWorkers`,
`DXE_SW_THREADS`): each chunk of about 128 triangles set up and
binned to the frame's tiles of 64 pixels a side, then each tile drawn by one thread, the most
binned first, its clear first, then what was binned to it in order. With three threads or more,
and not with the float reference (`DXE_SW_REFERENCE`), the chunks go to the other threads in
waves as they close, while the game's thread records what follows, the frame's clear with
`Lock`; what is left, or else all of it, is drawn at `Unlock` on all of them, and no frame is
drawn while the next is recorded. What a wave reads stays put: the recording's storage grows
only once the wave is done; a texture changed in place after a draw not yet drawn named it (a
light map's shared page, where its texels are among the draw's) has what is recorded drawn
first, so each draw reads it as it was when the draw was made, as a `Flush` within a frame draws
what is recorded before it lets the textures go; and a quad's lanes outside its primitive sample
where one inside does, so a draw reads no texel but its pixels'.

- **Triangles**, as the Vulkan device's: each in clip space by its scene node's transforms,
  clipped at the near and far planes (z/w from 0 to 1, view z 1 to 32,769, in every frame, as
  every device clips), where a corner lies behind the node's clip plane (a mirror's plane in a
  mirror's frame) or outside a guard band of 8192 pixels (the frame kept within it: a window
  over 8000 pixels a side is drawn smaller and scaled up at the present), and held to the
  viewport; a polygon a fan, (0, i - 1, i). Snapped to 1/256 pixel,
  its pixels by the top-left rule, as RADV and lavapipe cover them; its attributes over w, at
  each pixel's centre. Depth float, tested LEQUAL, clamped to the pipeline's range (the scene's
  0.1 to 1, a line not depth cued 0 to 0.1); a mover's surfaces biased as the Vulkan device
  biases them, constant -1 and slope -1 on a float buffer. A line is a pixel wide.
- **Textures**: a copy of its own of each, by cache ID, its colour 0 cleared or not as the
  draw that made it was masked or not, as every device keeps one
  ([one copy a texture](NATIVES.md#sprites)): BGRA8, each format converted as the Vulkan device's uploads and CPU
  decoders convert it, each mip with a column and a row past its edges repeating its first, for
  the bilinear filter; a realtime change converted again, only the part that changed where it
  says so.
- **Tiles**: one square on the screen is a rectangle, its pixels and attributes those of the GPU
  devices' two triangles.
- **Sampling** as `D3DDrv` samples with the game's ini (`UseMipmapping=True`,
  `UseTrilinear=False`): bilinear, its weights of 8 bits, from the mip whose texels are no
  larger than the screen's pixels, no anisotropy; `PF_NoSmooth` the nearest texel; a texture
  wrapped, a tile held at its edges where its coordinates lie within it
  ([the software device](NATIVES.md#the-software-device)). The mip is the nearest to log2 of a
  quad's scale factor plus `LODBias` (`RenderDevice::LODBias`), whose -0.5 by default, fitted to
  `D3DDrv`'s frames, makes it the floor of log2.
- **Shading**: the scene shader (`Scene.frag`) in fixed point, 2.14 in lanes of 16 bits, a quad
  of 2x2 pixels at a time, through `SoftwareSimd.h`'s SSE2, NEON or plain loops, which give the
  same bits (the whole engine built without fused multiply-adds, `-ffp-contract=off`); the
  alpha test and the blends in float, on the frame's bytes over 255. One template
  (`SoftwareDrawPrimitive`) makes every pipeline: with each of a draw's flags read as it draws,
  the general one; with them fixed as it is compiled, the specialized ones a draw's flags select
  (`SoftwarePipelines::Select`), the same bits by construction. A float transcription of the
  shader and the blends (`SoftwareReference`) is the oracle they are proven against: each draw
  within a level of it, two draws over one pixel at most two (`DXE_SW_REFERENCE=check`).
- **The present**: the frame through the gamma ramp, a table of 256 levels a channel of the
  present shader's contrast and gamma, its offsets with it (XOpenGL's mode by each pixel's
  largest channel too), each pixel first mixed toward its grey below a `Saturation` of 1: each
  tile's last step where the window is the frame's size, else the frame scaled to the window and
  letterboxed below a render scale of 1 as the Vulkan device's present, bilinear and held at the
  edges, the window's rows shared out in bands. Then it is handed to the window
  (`Widget::PresentBitmap`): SDL's renderer, which waits for vsync with `UseVSync`; X11's image
  in memory shared with the server (MIT-SHM) where the server takes it, else `XPutImage`, each
  channel widened to 10 bits on a visual of 10:10:10 (depth 30), and Win32's
  `SetDIBitsToDevice`, outside `WM_PAINT` too, which do not wait.
- **`ReadPixels`** gives the frame before the ramp, but with `GammaCorrectScreenshots`.

### Script VM

DXEngine reworks Surreal Engine's `ExpressionEvaluator` and `Frame::Run` for speed: no
`dynamic_cast` or heap allocation on the call path (parameters from `Properties`, functions and
events found through `UClass::VirtualFunctionCache`, an event's arguments a braced list on its
caller's stack, copied into the call only when the object takes the event (`CallEvent`), where
an `Array` of them was made on the heap at every call, each actor's `Tick` a frame among them:
0.25 ms of the Xbox 360's frame); each expression node classified once
(`ExpressionEvaluator::Classify`, `Expression::TypedKind`), so conditions, `&&` and `||`, the
commonest operators (`UFunction::FastOperator`) and assignments to plain variables evaluate as
plain values, not through an `ExpressionValue`; conditions, jumps, plain assignments, calls,
`return;` and a foreach's next pass run by `Frame::Run` in place, without an
`ExpressionEvalResult` each (`Frame::ClassifyStatement`). A call leaving out an optional struct
or array argument does not copy it, where Surreal Engine crashes. The engine's casts
(`UObject::TryCast`) keep each type's last answers by the object's vtable, so `dynamic_cast`
walks a class's bases once a class, not at each call.

Script runs under the original's guards ([stops the game](NATIVES.md#stops-the-game),
[a singular function](NATIVES.md#small)), on from the engine's start (`Frame::Guards`): the
jumps counted by `Frame::CountJump` from each level tick and each map load but a save's
(`Frame::InitRunaway`), the nesting and each object's singular mark kept by `Frame::GuardedRun`
in `Frame::CallScript`.

### Game tick

- **Deus Ex's level tick is the original's**: the actor list in the original's order, static
  actors first and never ticked, an actor waiting for its owner's tick (`ULevel::SortActors`,
  `ULevel::TickDeusEx`, `UActor::StartTick`;
  [housekeeping](NATIVES.md#housekeeping-not-seen-directly)).
- **`AllActors` and `CycleActors`** find a class's actors from an index of the level's slots
  by the class (`ULevelBase::ActorsByClass`), made again when the list changes, not a scan of
  the level; the other iterators walk the level's list at each step, as the original's do
  ([the traces](NATIVES.md#implemented-not-as-the-original)).
- **The ambient sounds** each frame (`UDXEngineAudioDevice::StartAmbience`): the level's actors
  with one in reach are found in runs of its list on the scene's workers, the actors ahead
  fetched into the cache, each run's in order, then each sound started in the level's order as
  when the actors were gone through one by one; starting a sound changes no actor.
- **Collision**: a ray trace hands each BSP child only its part of the segment and tests a
  polygon's plane before its vertex count and surface; a line tests the actors of only the
  cells it crosses, however long; a box of 100 cells or more on an axis tests every actor in
  the hash instead; each cell's actors sit in an open-addressed table (`CellTable`), where
  Surreal Engine keeps a `std::unordered_map` of `std::list`s.
- **Deus Ex's traces, moves and physics are `Engine.dll`'s**, in
  `DXEngine/Collision/TopLevel/TraceTest.cpp`, `DXEngine/Collision/BottomLevel` (the box check
  and the point check), `UActor_Phys*.cpp` and `UPawn_Tick.cpp`: its backoffs; the multi-hit
  check's times and order; the movers a line meets where the level's BSP last filed them,
  filed by `CollisionSystem::FileMovers` at a map's load, but a dedicated server's, and a
  save, and `RefileMovers` each frame drawn, the level's brushes found in runs of its actors on
  the scene's workers, each run's in order, then each mover refiled in the level's order, in a
  `CellTable` of their own; a mover's move and
  turn as one (`UActor::MoveBrush`); `FindSpot` and encroachment, moves held off what they
  meet as `ULevel::MoveActor` holds them, landing as `processLanded`;
  walking, falling, swimming, flying, rolling, a player's ladders, the speed pawns move at and
  how they turn, as `physWalking`, `physFalling`, `physSwimming`, `physFlying`, `physRolling`,
  `calcVelocity` and `physicsRotation`, a fall ending its frame where it lands
  ([implemented, not as the original](NATIVES.md#implemented-not-as-the-original)).
- **Each physics takes the whole frame**, as the original's `performPhysics` gives it once a
  tick (`UActor::TickPhysics`): a pawn walks, falls, swims, flies, follows a path or climbs, any
  other actor falls, flies as a projectile, rolls, follows a path, moves as a brush or trails
  its owner, each stepping the frame as the original's does (`UPawn::DeusExPhysWalking`,
  `UActor::DeusExTickFalling`, `UActor::TickRolling`, `UActor::TickProjectile`,
  `UActor::TickInterpolating`, `UActor::TickMovingBrush`, `UActor::TickTrailer`), a fall a walk
  or a swim hands over going on with its count of steps; so its speed, its slides, where it
  comes to rest and the move it hands on are the original's at the same frame rate, but for a
  swim out from under the water at some 1,000
  ([implemented, not as the original](NATIVES.md#implemented-not-as-the-original)). Then the
  turn by `RotationRate`, once a frame (`UActor::TickRotating`).

### Objects and memory

`DXEngine/GC`: a mark and sweep from roots, as UE1's collector
([the original's](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/core-dll.md#garbage-collection)).
A collection runs with no script running and no object half loaded (`Engine::CollectGarbage`,
in `EngineGC.cpp`). Every map load's but Entry's runs within the load, after the level is read
and before its game is spawned, its `BeginPlay` run and its player logged in, as the original's
`LoadMap` collects (Engine.dll `0x1038c1f0`), a saved level's before its `PostPostBeginPlay`
(`Engine::CollectForMap`); the rest run at the end of the frame, when asked for: by the
console's `obj garbage`, by 2048 destroyed actors and windows let go since the last one
([destroyed actors](NATIVES.md#housekeeping-not-seen-directly)), and every `DXE_GC_STRESS`
frames, as does a map load's that cannot run within it. A map load's and the console's do
everything; the backlog's and the stress runs' mark
and sweep only, no level having departed since the last map load's. It logs the original's
lines (`Collecting garbage`, `Purging garbage`, `Garbage: objects: ...; refs: ...`, the refs
those followed, not the ones to code) with the milliseconds it took, the resident memory before
and after (on Windows the working set), what it freed by kind and the references it made None
by holder, and with glibc a map load's gives the freed memory back to the system
(`malloc_trim`).

- **Roots** (`Engine::MarkRoots`, in `EngineGC.cpp`): the engine's subsystems, levels and
  objects; the net drivers' players, channels and package maps; the natives; every export of a
  save info. Any export of a package but code stays only while something reaches it, and is
  loaded from its file again when next asked for. A map's or a save's package is not a root:
  what its level reaches stays.
- **Code** (a `UField` in a package) is always kept. A collection looks over the objects made
  since the last one and moves the code among them to a permanent list
  (`GCAllocation::permanent`), which the marker never visits as a target. A reference code
  holds to code -- its class, its chain of fields, the struct, class or enum a property names --
  is not handed over from code at all (`GCMarker::MarkCode`), and a struct's properties, a
  state's functions and a bytecode's constants hand over only the entries that are not
  permanent (a field made at run time in no package, `Object`'s native properties). What code
  refers to beyond itself is walked each collection for a class, whose defaults scripts write
  (`IsGCMutableCode`); the rest of the code refers to what it referred to when it was loaded,
  so it is walked only when code was loaded or found since the last such walk
  (`GC::CodeChanged`, from `UField::Load`), and the collectable objects and names it reached
  then are kept from a list until the next.
- **What an object holds**: its class, package, delay load and state frame, and the references
  its properties hold (`UStruct::RefProps`); a native class marks its own members in its `Mark`.
  An object reached only through its package keeps the package's file and tables, not its other
  objects.
- **Where objects are made**: each in the package of the level it belongs to, as the original's:
  a spawned actor in its level's (the Entry level's own pawn in Entry's), the flag base in the
  player's, and what travels with the player there too, held by the player and named by its
  class's count; the event manager in its `LevelInfo`'s; an object a script makes with `new` in
  its outer's, the calling object's when it names none (`new(Self)` on the player: its goals,
  notes and key infos), and with `new(None)` in the transient package. A conversation's camera
  and flag refs are in package `DeusEx`, which outlives any level, and an actor's ConListItems
  in the conversation list's, each named by its class's count and public, as the original's;
  an actor's old ConListItems are deleted as it binds again, as `CriticalDelete` deletes. A
  package played as a level is tagged so (`Package::IsLevel`).
- **The object table** (`GC/ObjectTable.h`), the original's, which `foreach AllObjects` walks
  by slot, its end read again at each step: each object made takes the slot last freed, else
  a new one at the end (`UObject::AddObject`, Core.dll `0x10157830`); a collection frees its
  objects' slots in their order, as the original's `PurgeGarbage` deletes them
  (`0x101581f0`), so the next object made takes the highest; a destroyed window and an object
  `CriticalDelete` deletes give theirs up at once, as the original's deletion does, though the
  collection frees them; a class's defaults take none.
- **A class's defaults** are its own property block, which scripts read and write as `default.`
  values. The engine reads them through the class's defaults object
  (`UClass::GetDefaultObject`), made once, of the class's nearest native class, its block a view
  of the class's own: the original's default object, a static call's `Self` too. The class keeps
  it, and the walks over every object pass it over, as the original's object table holds none
  (`AllObjects`, `set`, `ResetConfig`, a lookup by name, a level's elimination); a save writes a
  reference to it as None.
- **A texture** keeps its mips once (`UTexture`): the set it draws, `UsedMipmaps`, is moved
  from the package's uncompressed or compressed set as it loads, that set left empty, and
  `Uncompressed()` and `Compressed()` give the package's two wherever they are held, a save
  writing them so; a DXT1 texture keeps its eight-bit set too, which a wet or ice texture's
  source is read from (`P8Mip`). Copied, every texture held its drawn mips twice: Liberty Island
  29 MB more resident on linux-x86_64, DXController's wheel some 16 MB.
- **A sound** is decoded when first played, for the audio device, whose mixer keeps a
  16-bit copy of its own (`GalaxySample`); the sound keeps its file's bytes, its length,
  channels, rate, loop and lip-sync letters. An MP3, the game's speech, is handed over as its
  decoder and decoded on the mixer's thread as it plays, some 2,000 frames ahead of its voice
  and the 1,024 past it a speaker's lip sync reads (`GalaxyMixer::DecodeTo`, `MixVoice`), to the
  frames a whole decode gives: decoded whole as a line
  started, it took the Xbox 360's engine thread some 13 ms a second of speech, 227 ms for an
  18-second line. Past 32 MB of MP3s' copies, those played longest
  ago go (`OpenALAudioDevice::ReleaseOldSounds`), never one playing or played in the last
  frame, and the next play decodes it again; a WAV's copy stays until the sound is freed. Its
  lip-sync shapes decode the bytes again once, into a buffer let go after.
- **Saving a level** writes what the level reaches (`PackageWriter`), never the rest of its
  file: an export the collector freed is not loaded back to be saved. An object of a transient
  class is not written either ([as the original's](NATIVES.md#saving-loading-and-travel)).
- **Elimination**: a reference to an object flagged `EliminateObject` is made None where the
  marker finds it (`GCMarker::Mark`), as the original's. One held where it may not be written
  (`MarkConst`: the subsystems, the net layer, what code names) keeps it, and the log says so. A
  collection flags every object of a level left behind (a package tagged as a level that is
  neither the current one nor Entry's) and, at a map load, the new level's actors that are not
  in its `Actors`, as the original's. `Object.CriticalDelete` flags the object it is given.
- **The weak holders** let go of the dying before anything is freed (`GC::IsDying`): the camera
  actor, the coronas and iterator actors, the lights the light system lists, the audio device's
  sound numbers and reverb zone, the open package files.
- **The sweep** tells each dying object first, all of them still allocated (`OnGCDestroy`): the
  properties with something to destruct are destructed (`UStruct::DestructProps`) and its
  package's export slot emptied, so a later reference loads it from its file again; a sound
  leaves the audio device, a decal its BSP nodes, a package closes its file, a freed texture has
  the render device flushed (it caches textures by address) if anything was drawn since its last
  flush. Then each is freed.
- **The names** go after the objects: a name the engine makes for an object
  (`NameString::Collectable`, through `Package::MakeUniqueObjectName`) is deleted when no live
  object holds it, its slot taken by the next name made. Each object marks its names as the
  collection reaches it (`GCObject::GCMarkNames`: its own name, its properties', its state
  frame's locals), the code as it is walked (above); an object made while the collection ran
  has them marked over every object after. A name looked up by its spelling is kept from
  then on, so no other holder can see its index taken. A cache keyed by name indexes keeps no
  collectable name (`FindScriptFunction`).

### Gameplay

What else Deus Ex needs is described by feature in [`NATIVES.md`](NATIVES.md). Where most of
its code is:

- **The path search and reachability tests**: the script's `FindPathToward`, `FindPathTo` and
  the `pointReachable`, `actorReachable` and `Reachable` they ask are `Engine.dll`'s, walking
  its own moves (`UPawn_Path.cpp`, `UPawn_ReachDeusEx.cpp`), the script's `ActorReachable`
  of a navigation point answered from the path network for a pawn at a node as its exec
  does, the moves' base and landing too; `RouteCache` stays
  empty, as the original never fills it
  ([moving](NATIVES.md#moving-wandering-and-tactical-movement)). `FindRandomDest` answers None
  and `FindBestInventoryPath` searches as the original's ([mods](NATIVES.md#mods)).
- **The audio mixer**: `GalaxyMixer` (`DXEngine/Audio/GalaxyMixer.cpp`) mixes Deus Ex's sounds
  as `Galaxy.dll` does (pan, fall-off, sliders, resampling, its reverb) and streams them through
  one OpenAL source at `OutputRate`, its output limiter off, or, in a build with
  `DXE_AUDIO_SDL3` (where there is no OpenAL), through an SDL3 audio stream fed the same blocks,
  the same number ahead, SDL following a new default device itself and no microphone there for
  `RECORDSOUND`; the thread that mixes them renders
  the song at that rate and adds it, the music saturated at 16 bits at its gain and the sum
  saturated, as Galaxy adds them, before any volume of the system's. A song that fails as it
  plays stops and the game goes on, the main thread logging why (`Music: the song stopped:`),
  and one that fails to load plays none, logged (`glxLoadMusic(&Mem, GLX_LOADFROMMEMORY )
  failed:`). A song is played by libopenmpt (`Thirdparty/openmpt`), with changes of DXEngine's
  own to it: its mixer given Galaxy's pan law and mono mix (`render.panning.galaxy`), its
  player Galaxy's entry into order 0, its 8xx's pans and surrounds, its vibrato, retrigger and
  note cut, and its section change, the section starting as the playing row ends and the
  order count the order before it until then (`play.galaxy`); its resampler's tables, which
  it makes at its first song and copies to each after, made on a thread of their own from the
  engine's start (`AudioSource::PrepareSongs`), and its windowed FIR's table made again only
  for a cutoff or a type of its own, where each song's interpolation made it again: 0.3 s on
  the Xbox 360 at a map's first frame (bugs.md ENG.64); a
  section past a song's last order is refused, logged as Galaxy logs it. With no output that
  starts, a device
  that plays nothing takes OpenAL's place (`Audio initialization failed.`). An output OpenAL
  Soft finds gone during play (`ALC_CONNECTED`) is logged (`Audio: the output device is
  gone`), the mix going on at the clock's pace unheard, and the default device is opened
  again each second until one opens (`Audio: the output opened again on`). On Windows a new
  default output is followed: OpenAL Soft tells of the change (`ALC_SOFT_system_events`), and a
  quarter second after the last such word the output is opened on the new default and started
  as at the start (`Audio: the output follows the system's default device`), unless it is the
  device already played on or will not open. DXEngine's audio
  device adds `SpeechVolume` and `DopplerSpeed` to its ini section,
  and keeps Deus Ex's channel count under Galaxy's name, `EffectsChannels`
  ([sound](NATIVES.md#sound)). DXEngine's render device keeps `DetailTextures` beside Surreal
  Engine's keys; on a first run (no `DXE-DeusEx.ini`, or an `--ini` without the engine's
  sections) it takes them from the section of the device the game's ini names
  (`GameRenderDevice`) ([the menus' settings](NATIVES.md#the-menus-settings)), and the software
  device in the original's `WindowedRenderDevice`'s place, with `-nohard` or for a GPU device
  that did not start, from that class's section, where its `SET` saves them
  ([the software device](NATIVES.md#the-software-device)). Who hears a sound
  an actor plays, a remote player through its client, is `UActor::HearSound` and
  `CheckHearSound` (`UActor.cpp`), from Deus Ex's `PlaySound`, `PlayOwnedSound` and
  `DemoPlaySound` natives (`NActor.cpp`).
- **The network driver**: `DXEngine/Network/` is DXEngine's own, the original's protocol
  over UDP (`NetDriver`, channels, the package map, replication by the original's lists) with a
  client that joins the original's servers, a listen and a dedicated server, downloads, server
  travel, and the demo driver (`NetDemo.cpp`), which writes and plays the original's `.dem`
  files; `IpDrv`'s `InternetLink`, `TcpLink` and `UdpLink` are the original's
  ([multiplayer](NATIVES.md#multiplayer)).

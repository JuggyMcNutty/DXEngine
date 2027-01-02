# The engine

DXEngine is Deus Ex's engine: a hard fork of
[Surreal Engine](https://github.com/dpjudas/SurrealEngine), an open-source reimplementation of
Unreal Engine 1.

- **It plays Deus Ex alone.** It knows the build 1112fm by its `DeusEx.exe` (the
  `DEUS_EX_1112fm` entries of `UE1GameDatabase.h`: SHA1
  `2a933e26aa9cfb33b37f78afe21434caa031f14a`, or Steam's
  `af951ddd35b38e8d9cc8501b8a50a02a3ab6cae7`) or by its packages
  ([the game's folder](#the-games-folder)).
- **It carries** what [Port Ex Machina](https://github.com/JuggyMcNutty/port-ex-machina)'s ports
  need (their launchers, embedded GPUs, pads) and what Deus Ex needs to play as the original
  does.
- **Its default branch** is `main`.

What matches the original and what differs is
[`NATIVES.md`](NATIVES.md); how to work on it, [`DEVELOPMENT.md`](DEVELOPMENT.md).

## How it is kept

Where the engine lives, and the rules that keep it Deus Ex's own.

- **Pinned in the workspace.** Port Ex Machina's `ENGINE-PIN.txt` names the commit of `main` the
  ports build, and its `scripts/engine.sh` fetches, checks, builds and pins the clone
  ([the repositories](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/docs/DEVELOPMENT.md#the-repositories)).
  Builds go to `build/<port>/engine` in the parent folder of the repositories, never into the
  clone.
- **A branch for a port with code of its own.** A port whose engine needs code the other ports
  must not carry has a branch named after it: a console's build, display and GPU, or an app's
  start and its on-screen pad. `xbox360` is the Xbox 360's and `android` Android's, each pinned
  on a line of its own and checked out beside the clone, `DXEngine-<branch>/`. The branch holds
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
- **With the hooks on**, the engine builds with frame pointers (a little slower on the Smart
  Pro) and reads [the hooks' variables](#settings-and-environment).

`DXE_PERF_SAMPLE=<file>` is a sampling profiler for devices without `perf`:

- It samples the main thread's CPU time, recording each sample's program counter and the return
  addresses a frame-pointer walk finds, one block per 60-frame report, with `/proc/self/maps`
  beside it.
- [`tools/perf/sample-report.py`](../tools/perf/sample-report.py) (Python 3, and the port
  toolchain's `nm` for a cross build) turns that into self and inclusive time per function,
  optionally under one caller (`--root ULevel::Tick`: the game tick) or with the callers of one
  (`--callers`).
- A leaf function keeps no frame record, so its samples show its caller's caller as the next
  frame.

Profiling on a device:
[the PortMaster package's README](https://github.com/JuggyMcNutty/dxlauncher/blob/portmaster/ports/portmaster/README.md#measuring).

### Natives from the original

Where DXEngine has a Deus Ex native wrong or as a stub
([how stubs show](NATIVES.md#how-it-is-known)), the original is in the game's DLLs.

- [dx-reverse-info](https://github.com/JuggyMcNutty/dx-reverse-info) is what has been read of
  them.
- [Working on the binaries](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/README.md#working-on-the-binaries)
  says how to read more.
- `tools/natives_audit.py` lists the stubs.

## Running it

How the engine is started, and every option it takes.

Each launcher starts it for every real launch: DXLauncher, every port's, by its words, and
`main`'s through its `run-game.sh`. By hand, from the game's directory:

```sh
DXEngine --no-launcher /path/to/deusex --url=01_NYC_UNATCOIsland.dx
```

### The game's folder

Which folder the engine takes for the game.

- **A game's folder** is one whose `System/DeusEx.exe` is a build the engine knows. `System`
  and `DeusEx.exe` are found in any case, as Windows finds them: a copy recased on a
  case-sensitive file system is the game still.
- **The engine never runs the exe.** One of no hash it knows (another launcher's in the stock
  one's place, a patched or a localized one) is 1112fm, with a warning in the log, when
  `Core.u`, `Engine.u` and `DeusEx.u` in `System` are 1112fm's: each has a GUID of the list in
  `UE1GameDatabase.h` in its header. The choice is the owner's; the original checks no hash at
  all.
- **The GUIDs** are those of GOG's and Steam's copies, the same files. A copy that carries
  others is a row more there, and in DXLauncher's list, which Port Ex Machina's
  `scripts/dx.sh check` holds to it.
- **With no game folder given**, the engine runs the game whose `System` folder (in any case)
  it starts in, or on Windows the Deus Ex the registry names. With neither, it says no game is
  found and exits.
- **A game folder given that is not the game** is an error that says why: no folder, no
  `System` with `DeusEx.exe`, or an exe of a build the engine does not know beside a package
  that is not 1112fm's, named.

### The options

Every option of the command line. The longer ones have a part of their own below.

| Option | What it does |
|---|---|
| `--help` (`-h`) | Lists these options. |
| `--no-launcher` (`-n`) | Puts the log on stderr and opens no error window: an error goes to stderr alone. |
| `--verbose` (`-v`) | Puts the log on stderr. |
| `--url=<map>` (`-u=<map>`, `--url <map>`) | The map to start, or a server's address. |
| `--server` | A dedicated server of the `--url` map ([below](#a-dedicated-server)). |
| `--lanplay` | With `--server`, the LAN tick rate ([multiplayer](NATIVES.md#multiplayer)). |
| `--ini=<file>`, `--userini=<file>` | The inis to read and write back, as the original's `INI=` and `USERINI=`. |
| `--system=<dir>` | A mod's own `System` folder that it runs from ([below](#a-mods-system-folder)). |
| `--userdir=<dir>` | The engine's own folder ([below](#the-engines-own-folder)). |
| `--timeline=<file>` | Keys, typed text, a virtual pad, the pointer and console commands at set times. |
| `--version` | The engine's version and features ([below](#the-version-and-its-features)). |
| `--audit-natives=<dir>` | The natives a folder's packages declare that the engine lacks ([below](#a-mods-natives-audited)). |
| `--cmdline=<line>` | The original's command line, as a launcher passes it ([below](#the-originals-command-line)). |

- **An option that takes a value** (`--url`, `--ini`, `--userini`, `--system`, `--userdir`,
  `--cmdline`, `--timeline`, `--audit-natives`) takes the next word when it has no `=`, unless
  that word starts with `-`.
- **The `shot` console command** writes the next `ShotNNNN.bmp` into the game's System folder
  (with `--userdir`, its `Screenshots` folder).
- [Scripted runs](DEVELOPMENT.md#scripted-runs-of-both-engines) use `--ini`, `--userini`, `shot`
  and `--timeline`.

### A dedicated server

`--server` runs a dedicated server of the `--url` map, as the original's `-SERVER`: no window,
sound or player.

- **Its commands** come as lines on its standard input, each run as the original's log window
  runs a typed line (`say <text>`, `servertravel <map>`, `exit`). Its output and "Unrecognized
  command" go to the log. The input's end is ignored.
- **A `RELAUNCH`** starts it again by the engine itself
  ([the launchers' lines](#the-launchers-lines)).

On Windows the engine is a windowed program:

- A console's prompt hands it no input: a server's input is a pipe or a file given it
  (`DXEngine.exe --server ... < commands.txt`).
- Given no output of its own (a pipe, a file), it writes to the console it is started from:
  `--help`, `--version` and the log, the prompt coming back before the text.
- Started with no console, an error before its error window can open (a missing
  `DXEngine.pk3`) shows in a message box.

### Stopping it

**SIGTERM, SIGINT or SIGHUP quits as a closed window does**: at the next frame, the inis
written back, exit 0, whatever the window (a dedicated server too).

- **A second signal** in the stop's first two seconds is taken for the same stop: a logout's or
  a shutdown's reaches the engine and its launcher, which passes it on. One after them kills at
  once, as a stuck engine needs.
- **The Fatal Error window** closes on a signal within a tenth of a second, the engine exiting
  with 1. Up before the engine installs its handler (an error as it starts), it closes through
  SDL's own handler (an SDL window) or the signal's default (the X11 window).
- **Windows has no such signals**: there a launcher's `Quit`
  ([below](#the-launchers-line-and-mark)) does so, the Fatal Error window's too.
- **A pipe the log goes to** (`-n`, `-v`) that its reader closes stops nothing: the lines after
  are lost, the engine runs on.
- **`Running.ini`** is the launcher's crash sentinel, not the engine's: a run under a launcher
  that is killed leaves it behind like any crash; a run by hand has none.

### A mod's System folder

`--system=<dir>` is the original's `System` folder for a mod that runs from one of its own, its
launcher and `Core.dll` there (Transcended's, Revision's, The Nameless Mod's). Taken from
there, as the original takes them from the folder of its `Core.dll` ([mods](NATIVES.md#mods)):

- its relative paths (`Paths`, `SavePath`, `CachePath`, `INI=`, `USERINI=`);
- its classes' config files and its `.int` files;
- `Default.ini` and `DefUser.ini`, else the game's.

Without the option, the folder is the game's `System`.

### The engine's own folder

`--userdir=<dir>` is the engine's own folder. Without it, the folder is:

- `~/.config/DXEngine`, or `DXEngine` in `XDG_CONFIG_HOME` where that is an absolute path;
- with no `HOME`, in the user's home from the system's user database (with none there either,
  the engine stops and names `--userdir`);
- on Windows, `%LOCALAPPDATA%\DXEngine`.

The engine makes the folder. What it holds:

| File | What it is |
|---|---|
| `Settings.json` | The settings ([the keys](#settings-and-environment)). |
| `Achievements.json` | Revision's achievements and stats ([mods](NATIVES.md#mods)), made at the first one. |
| `DXE-Log-LastRun.txt` | The last run's log (below). |
| The crash reports | MSVC's build alone. |
| `Screenshots` | The shots. |
| A class's own config file (a mod's, as `DXMTL.ini`) | Read from `<dir>` first, else from the System folder (`--system`'s, else the game's), and written to `<dir>`. |

The last run's log:

- It is begun as the engine starts and added to line by line, so that a crash leaves the run's
  log up to it. As the run ends it is written whole, a fatal error's line in it.
- A long run keeps its first 1,000 lines and its last 100,000, the count of those between said.
- Two engines run with one folder write one file: the last to end is the one kept.

### The version and its features

`--version` prints `DXEngine <commit> (<date>)` and a `features:` line, and exits before
anything is loaded. Each word of the line is something a launcher can rely on:

| Word | What it means |
|---|---|
| `userdir` | `--userdir`. |
| `loadgame-url` | A start URL of `?loadgame=N` ([the command line](NATIVES.md#the-command-line)). |
| `int-paths` | A mod's `.int` files read from its own folders ([mods](NATIVES.md#mods)). |
| `system` | `--system`. |
| `game-by-packages` | A game folder of an unknown exe taken by its packages. |
| `open-link` | The launcher's `OpenLink`. |
| `launcher-mark` | `DXL_LAUNCHER_MARK_FD`. |
| `vulkan-device` | `Settings.json`'s `"Device"`. |
| `audit-natives` | `--audit-natives`. |
| `dxcontroller-pad` | The pad's DXController mode ([the mode](#the-pads-dxcontroller-mode)). |
| `join-handback` | A join handed back as `join <url>` ([below](#the-launchers-line-and-mark)). |

### A mod's natives audited

`--audit-natives=<dir>` says which native functions a mod needs that the engine lacks.
DXLauncher asks it of a mod before it makes the mod a profile ([mods](NATIVES.md#mods)).

It reads the packages (`.u`) of a folder, a mod's `System`, with the game's for what they
import. It prints on standard output each native function they declare that the engine has no
native for, as a call of one finds none ("Unknown native function": by its number, else by its
class's and its own name), then exits 0:

```
native-audit: <dir>
damaged: <file>: <why>
lacks: <Package>.<Class>.<Function> (<number>)
apart: <Package>: <n> the engine lacks, ...
natives: <n> declared, <n> the engine has, <n> it lacks
```

| Line | What it says |
|---|---|
| `native-audit: <dir>` | The folder read. |
| `damaged: <file>: <why>` | A package not read (damaged, or an import not found); the others are read on. |
| `lacks: <Package>.<Class>.<Function>` | A native the engine lacks, with ` (<number>)` for a numbered one, each once, in order. |
| `apart: <Package>: <n> the engine lacks, ...` | Natives in a package no script can reach (below), counted in none of the three numbers. |
| `natives: <n> declared, <n> the engine has, <n> it lacks` | The totals, last. |

- **A native it lacks counts where a script can reach it**: in a package that takes a game
  package's place, that another of the folder's packages imports, or that an ini of the folder
  names a class of. One in a package apart from all three, which the mod's own DLLs alone would
  load, stops no game here and is told on a line of its own.
- **The order packages are found in**: the folder's before the paths', those of the `Textures`,
  `Sounds` and `Music` beside it (a mod's) next.
- **`Editor.u` is passed over**: its natives, the brush builders', are the editor's own, which
  no game calls and the engine has none of. The game's own `System` holds the package too.
- **No window, sound or map**: the folder's classes are loaded with the game's they build on,
  and nothing is written, not even the last run's log.
- **No game or no such folder** is an error on standard error, exit 1.

### The original's command line

`--cmdline=<line>` is the original's command line, which the launchers pass on (the recreated
one, dxlauncher's `main`, and DXLauncher). It goes over the options above
([the command line](NATIVES.md#the-command-line)):

- its start URL;
- `-server`, `-lanplay`, `PORT=`, `MULTIHOME=`, `-PRIMARYNET`;
- `INI=`, `USERINI=`, `EXEC=`;
- `-norunaway` and safe mode's flags.

### The launcher's line and mark

Three variables of the environment tie a game to the launcher that started it. Started by hand,
with none set, nothing changes. The lines and their meaning are
[the game and the launcher](https://github.com/JuggyMcNutty/dxlauncher/blob/main/README.md#the-game-and-the-launcher)
(DXLauncher's alike:
[the game and the launcher](https://github.com/JuggyMcNutty/dxlauncher/blob/linux-x86_64/docs/LAUNCHER.md#the-game-and-the-launcher)).

**`DXL_LAUNCHER_FD`** is the line to the engine of the launcher that started it, which stays
for the game's run as the original's process does. It is a socket's descriptor, on Windows an
inherited pipe's handle, taken out of the environment once opened, so that nothing the engine
starts takes its number for a line.

| Line | From | What it does |
|---|---|---|
| `hello` | the engine | Said as it starts. |
| `ready` | the engine | Said once its first map is in. |
| `TakeFocus` | the launcher | The game's window comes to the front. |
| `Open <url>` | the launcher | The game opens the URL, as the console's `open` does. |
| `Quit` | the launcher | The launcher's stop, as a closed window quits. |
| `OpenLink <host:port>` | the launcher | A server's link a second start handed on (below). |
| `relaunch <line>` | the engine | A `RELAUNCH` passed on before the engine exits. |
| `join <host:port>` | the engine | A join handed back (below). |

- **`OpenLink`** is opened only where the game is a network client's, a player going from one
  server to another. Otherwise it is logged, the game staying as it is. This is by choice,
  where the original opens any first word of a handed line: a web page's link never ends a
  single-player game unasked (bugs.md D.96).
- **`join`** needs `DXL_LAUNCHER_JOIN=1`, which DXLauncher sets where it wired DXController
  for the game (DXLauncher's
  [DXController](https://github.com/JuggyMcNutty/dxlauncher/blob/linux-x86_64/docs/LAUNCHER.md#dxcontroller)).
  - A join that a server refuses for the GUID of `DeusEx`, the server's being the stock
    `DeusEx.u`'s, then goes to the launcher as `join <host:port>` (with the URL's `?password=`).
  - The game shows "Joining without DXController" a moment and ends, and the launcher starts it
    again on that server without the mod.
  - A server of any other `DeusEx.u` is refused as without the variable.

**`DXL_LAUNCHER_MARK_FD`** is DXLauncher's mark of a game running, which the engine holds to
its end, as the original's mutex is the game's.

- It is a descriptor. On Windows it is the values of inherited handles of two named mutexes:
  the launcher's mark and, a client's, its mark of a game playing (`<mark>` or
  `<mark>,<playing>`).
- It is taken out of the environment and kept from anything the engine starts in turn, a
  relaunch of its own among them.

## Measuring it

How the engine's speed and its Vulkan use are checked, and the measurements.

### Profiling and validating on the desktop

A device may have no `perf` and no Vulkan validation layer (the Smart Pro has neither), so:

- **Validation** runs against the desktop's build (`scripts/dx.sh build linux-x86_64 engine`),
  and so can a quick CPU profile.
- **What to work on next for a device** is decided by its own samples: the desktop's
  proportions are not a device's (the Smart Pro's Cortex-A53 pays far more for a cache miss).
- **`tools/host-tools.sh`** unpacks copies of Linux `perf` and the Khronos validation layer,
  each pinned by version and SHA256, into the `deps/` beside the repositories without
  installing anything.

From the repositories' parent folder:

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

- `--call-graph dwarf` on `perf record` gives callers: the desktop build has no frame pointers
  unless the hooks are on.
- Against the original, the harness measures both engines' frames the same way
  ([measuring both engines](DEVELOPMENT.md#measuring-both-engines)).

### Against the original

Milliseconds a frame of the main thread, by area (`frame-report.py --mean`), at engine
`53c82f0` on the development machine (Ryzen 9 7940HS, Radeon 780M):

- Liberty Island's level start, the player idle (`PerfConsole`, `DXCAP_PERF=1`), and the same
  with the view turning (`PerfTurnConsole`);
- both engines on the desktop's Xwayland through OpenGL, no vsync, 1280x720;
- three alternating runs of each.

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

What the table shows:

- **DXEngine's frame is the shorter**, held and turning: its main thread takes fewer cycles a
  frame for about as many instructions, and is off the CPU a little less.
- **Its render takes a little longer** than the original's: the visibility walk (`DrawPolygon`
  and `DrawSpan`, `ProcessNodeSurface`, `ProcessNode`, the box tests), meshes
  (`DrawLodMeshFaceDX`), light maps.

The walk skips the nodes of zones not seen and tests a shown node's box one frame in 16 for the
original's results ([out of sight](NATIVES.md#out-of-sight)), not for speed.

Tried in the walk and not kept. The walk waits on memory, not on arithmetic, so each of these
gains nothing here, or loses:

- the original's own savings
  ([a frame](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/render-dll.md#a-frame)):
  each point transformed once a frame into a cache, whose misses cost more than the transforms
  they save; a surface outside one side rejected without a clip;
- asking ahead (prefetch) for a node's surfaces and far child.

### The software device against Mesa's

Frames a second, and in brackets the 99th percentile's frame in milliseconds, at engine
`1f411ca` on the development machine (Ryzen 9 7940HS, 8 cores, 16 threads):

- Liberty Island's level start and Hong Kong's market, the player held (`PerfConsole`) and
  turning on the spot (`PerfTurnConsole`);
- no vsync, at 640x480 and 1280x720 in the harness's X11 window;
- three alternating runs of each;
- Mesa 26.2.4's CPU drivers, lavapipe under the Vulkan device and llvmpipe under the GL device
  ([how](DEVELOPMENT.md#the-software-device)), which use every core too.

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
640x480 and 11 ms at 1280x720 ([which device draws](#which-device-draws)).

### Single changes, measured

What a change described under
[what it changes from Surreal Engine](#what-it-changes-from-surreal-engine) measures, each at
the engine commit that made it. The Xbox 360's frame and its start are in
[the port's README](https://github.com/JuggyMcNutty/dxlauncher/blob/xbox360/ports/xbox360/README.md#performance).

| Change | Measured | Engine commit |
|---|---|---|
| A large light added to its map through a table of its own | a large light's texels a quarter faster on the desktop; Area 51's bunker's frame some 0.5 ms shorter on the Xbox 360 | `f5a6ff38` |
| A light map's lookup reading what the light's check takes | Liberty Island's lookups 1.67 ms a frame on the Xbox 360 | `50de2372` |
| A sky surface's spans appended to its sky zone's frame's | 1.8 ms less of Liberty Island's frame on the Xbox 360 | `50a10a7a` |
| A mesh's render box kept with its actor | Liberty Island's 295 a frame, their rectangles 0.50 ms on the Xbox 360 | `cfaeeed8` |
| A light map kept as its page's texels, its static part as bytes | some 48 MB less of Liberty Island's maps held, the whole island seen | `26cb1e38` |
| A wet texture's texels shifted eight at a time | 0.24 ms a step of Liberty Island's 256 by 256 on the Xbox 360 | `eeed0082` |
| An event's arguments on its caller's stack | 0.25 ms less of the Xbox 360's frame | `319f3ddc` |
| A texture's mips kept once | Liberty Island 29 MB less resident on linux-x86_64, DXController's wheel some 16 MB | `98180361` |
| An MP3 decoded on the mixer's thread | the Xbox 360's engine thread spared some 13 ms a second of speech, 227 ms for an 18-second line | `de5d68e6` |
| The song player's windowed FIR table made once | 0.3 s less of a map's first frame on the Xbox 360 (bugs.md ENG.64) | `c4c57797` |
| A file's blocks let go at a collection | the Xbox 360's title 5.9 MB larger after the menu map's collection, 2.8 MB after Liberty Island's | `ebca5f20` |
| The Vulkan device's frame in flight collected at the next frame's first vertex, not at its Lock | Liberty Island's frame 16.4 ms shorter on the Xbox 360; the wait at the first vertex 0.01 ms a frame, where a wait at the Lock takes 18.5 | `40116f32` |
| The Xbox 360's scene workers on the two cores the engine's thread is not on | Area 51's bunker's frame 1.8 ms shorter | `0ab985e4` |
| The Xbox 360's scene fragment shader a variant for each set of flags a draw takes | Liberty Island's GPU frame 12.3 ms, 20.5 ms shorter | `67bccd9a` |
| The Xbox 360's staging buffer in vulkan4xenon's cached memory | a map's first frame 1.3 s shorter (bugs.md ENG.64) | `f7869edc` |

## Settings and environment

What the engine reads besides its command line: a settings file, and variables of the
environment.

### The settings file

The engine reads `Settings.json` from its own folder ([running it](#the-engines-own-folder)),
and never writes it.

- **Who writes it**: DXLauncher, every port's, writes one in each profile's folder of its own
  (`--userdir`). `main`'s launcher, the original recreated, writes none and leaves `HOME` as it
  is.
- **A key left out** keeps its default, and so does a key of another type than its own (a
  string where true or false or a number goes, `"UseVSync": "true"`), the log naming it.
- **A UTF-8 byte order mark** at its start is passed over, as DXLauncher's reader passes it
  (editors on Windows add one).

The device that draws, in `RenderDevice` ([which device draws](#which-device-draws)):

| Key | What it does |
|---|---|
| `"Type": "Vulkan"`, `"OpenGL"` or `"D3D11"` | The Vulkan device, the GL device on a desktop GL context, or the D3D11 device, Windows' own, which no launcher offers ([for advanced users](https://github.com/JuggyMcNutty/DXEngine/blob/main/README.md#for-advanced-users)). |
| `"Type": "GLES"` | The GL device on an OpenGL ES 3.1 context or later (DXLauncher's `[GLES]` renderer, `data/renderers.ini`). |
| `"Type": "Software"` | The software device, which draws on the CPU (DXLauncher's `[Software]` renderer; [the device](#the-software-device)). |
| `"Device"` | The GPU the Vulkan device takes, by its name or a part of it (`"Radeon"`, `"RTX 4060"`), without regard to case. Empty or left out: the first by type (DXLauncher's Graphics page, its GPU row; [the Vulkan device](#the-vulkan-device)). |
| `"CPUDriver": true` | The Vulkan device on Mesa's lavapipe, or the GL device on llvmpipe, a GPU passed over (DXLauncher's `[VulkanCPU]` and `[OpenGLCPU]` renderers). |

The picture, in `RenderDevice` too ([rendering](#rendering)):

| Key | Values | What it does |
|---|---|---|
| `"Antialias"` | `Off`, `MSAA2x`, `MSAA4x` (the default) | Multisampling. |
| `"Light"` | `Normal` (the default), `OneX`, `BrighterActors` | The scene's light mode. |
| `"Gamma"` | `D3D9` (the default), `XOpenGL` | The present's gamma mode. |
| `"UseVSync"` | true (the default), false | Vsync. |
| `"Hdr"`, `"HdrScale"` | off by default; 0 to 255, 128 | HDR and its scale: the Vulkan and D3D11 devices'. |
| `"Bloom"`, `"BloomAmount"` | off by default; 0 to 255, 128 | Bloom and its amount: the Vulkan, GL and D3D11 devices' ([the bloom](#the-bloom)). |
| `"GammaCorrectScreenshots"` | true (the default), false | Screenshots written gamma-corrected: a shot as the screen shows it, as `D3DDrv`'s `ReadPixels` takes it through the ramp. |
| `"UseDebugLayer"` | false (the default), true | The Vulkan validation layer, or D3D11's debug layer, where the machine has it. |
| `"Contrast"` | 0.1 to 4, 1 | On every device: the present's contrast, about the middle grey. The picture is unchanged at 1. |
| `"Saturation"` | 0 to 1, 1 | On every device: the present's saturation, toward the pixel's grey. The picture is unchanged at 1. |
| `"GammaOffset"`, `"GammaOffsetRed"`, `"GammaOffsetGreen"`, `"GammaOffsetBlue"` | -1 to 1, 0 each | On every device: the gamma's offsets, every channel's and each one's, added to the gamma. |
| `"LODBias"` | -2 to 2, -0.5 | On every device: the textures' mip bias (below). |

- **`"LODBias"`'s default** is `D3DDrv`'s as Wine draws it: each draw's mip the floor of log2 of
  its texels to a pixel. The console's `LODBIAS` changes it until the device's mode is set
  again ([small](NATIVES.md#small)). GL ES takes it in its scene shader, as no ES sampler takes
  one.

The other blocks:

| Key | What it does |
|---|---|
| `Performance.RenderScale` | The scene drawn at this fraction of the window's size (0.25 to 1; default 1) and scaled up to it, by the Vulkan, GL and software devices ([how](#settings-the-launcher-exposes)). |
| `Performance.Stats` | The STAT panels shown from the start: `Off` (default); `FPS`, STAT FPS's line; `Frame`, STAT GLOBAL's too; `Full`, STAT HARDWARE's as well. The console's `stat` toggles each after. |
| `Gamepad` | The pad: `Enabled`, `DeadZone`, `LookSensitivityX` and `LookSensitivityY`, `InvertY`, `CursorSpeed`, and `DXController` ([the controller](https://github.com/JuggyMcNutty/dxlauncher/blob/linux-x86_64/docs/LAUNCHER.md#the-controller)). |

- **`Gamepad.DXController`** is the pad as the DXController mod's scripts take it. Of the other
  keys of the block, `Enabled` alone is read then ([the mode](#the-pads-dxcontroller-mode)).
- **In a rootless container** (podman's: distrobox, toolbox), where the host's root is unmapped
  and libudev drops its messages, SDL watches `/dev/input` itself
  (`SDL_JOYSTICK_DISABLE_UDEV`), so a pad plugged in after the start is found.

### The environment

The variables the engine reads.

| Variable | What it does |
|---|---|
| `DXE_DISPLAY_BACKEND` | The window backend: `SDL2`, `SDL3`, `X11` or `Win32` (below). |
| `DXE_VK_NO_BINDLESS=1` | Forces the Vulkan device's per-batch descriptor-set path, the one a GPU without descriptor indexing (the Smart Pro's, for one) takes. |
| `DXE_SW_THREADS=<n>` | The software device's threads, the game's among them: n in place of one for every CPU the process may run on (1, the game's alone). |
| `DXE_SW_REFERENCE=1`, `check` | The software device shades with its float reference in its pipelines' place. With `check`, with both, each from the same frame: it logs every 60 frames how far apart they came out ([the software device](#the-software-device)). |
| `DXE_SW_GENERAL=1` | The software device draws with its general pipeline alone, which its specialized ones match to the bit. |
| `DXE_MESH_FACES=0`, `check` | A mesh's draws go through its faces themselves, none taking those worked out ahead on the scene's workers ([rendering](#the-renderers-cpu-work)). With `check`: below. |
| `DXE_WALK_AHEAD=0` | The visibility walk works all of its geometry out itself, none of it ahead on the scene's workers ([rendering](#the-renderers-cpu-work)). |
| `DXE_GC_DRYRUN=1` | Each collection marks and frees nothing: the log has what would go, by where it lives and by class, and the first holder outside them of each object of a level left behind ([objects and memory](#objects-and-memory)). |
| `DXE_GC_STRESS=<frames>` | A collection every that many frames, besides the map loads'. |
| `DXE_GC_VERIFY=1` | Each collection checks its pointers and walks all of the code (below). |
| `DXE_PROPERTY_DUMP=1` | Each property window's rows to the log as it opens, every row opened in turn (`PROPDUMP:` lines: name, value, editor, a combo's choices, its buttons): the harness's comparison with the original's window. |
| `DXE_FONT`, `DXE_MONOSPACE_FONT` | The font files DXWidgets' default loader takes for its UI and monospace fonts in a build without GLib and fontconfig, before the usual DejaVu and Noto files. Unused by the engine, whose UI's fonts are `DXEngine.pk3`'s. |
| `DXL_LAUNCHER_FD`, `DXL_LAUNCHER_MARK_FD`, `DXL_LAUNCHER_JOIN` | The launcher's line, its mark and its join ([running it](#the-launchers-line-and-mark)). |
| `DXE_PERF_LOG=1`, `DXE_PERF_DETAIL=1`, `DXE_PERF_TURN=<aBaseX>`, `DXE_PERF_SAMPLE=<file>` | Only with [the profiling hooks](#the-profiling-hooks) on (below). |

**`DXE_DISPLAY_BACKEND`**:

- Unset, or naming a backend the build lacks, it gives the first that starts of Wayland, X11,
  SDL3 and SDL2; on Windows, of SDL3, Win32 and SDL2.
- The launchers set it to the SDL backend their port's engine is built with, the one with the
  pad ([which](#the-gamepad)).
- The log's `Window:` line names the backend that started. Before it come a
  `Window: no <name> window:` line for each one tried that did not start, with its reason, and a
  `Window: the <name> window reads no pad` line for one with no pad (the X11, Wayland and Win32
  windows).

**`DXE_MESH_FACES=check`**: each draw that could take the faces worked out ahead goes through
both ways, the batches compared byte for byte. Each draw that differs is logged with a
`MESHFACES:` line, and a count every 2,000 draws.

**`DXE_GC_VERIFY=1`**: each collection checks that every pointer it is handed is a live object
before reading it, and walks all of the code. It logs the holders of pointers that are not, of
code's references to code that reach an object not permanent, and of what the list kept from
the code's last walk would have missed ([objects and memory](#objects-and-memory)).

**The hooks' variables**:

| Variable | What it gives |
|---|---|
| `DXE_PERF_LOG=1` | Where the frame goes, every 60 frames on stderr. |
| `DXE_PERF_DETAIL=1` | The tick by actor class and script functions by self time (which inflates what it measures). |
| `DXE_PERF_TURN=<aBaseX>` | The player turning on the spot. |
| `DXE_PERF_SAMPLE=<file>` | The sampling profiler ([the profiling hooks](#the-profiling-hooks)). |

## What it changes from Surreal Engine

By area, as the code stands. Each device's numbers are its port's, such as the Smart Pro's in
[the PortMaster package's Performance](https://github.com/JuggyMcNutty/dxlauncher/blob/portmaster/ports/portmaster/README.md#performance).

### Running on our devices

What the engine does to run on each platform, its windows and its launchers.

#### The version

Which commit a build is of, and where it shows.

- Every build stamps DXEngine's commit and its date into `dxe_version.h`. `cmake/version.cmake`
  is a step of every build that rewrites the header only when the text changes, so only what
  reads it recompiles.
- `GetDeusExVersion` shows it under the main menu, as `1.112fm DXEngine <commit> (<date>)`, and
  `--version` prints it.
- A tree with uncommitted changes to tracked files reads `-dirty`; one without git, `unknown`.

#### Headless and embedded

What a run with no desktop, and a build for a device, take.

- **Headless**: `--no-launcher` ([running it](#running-it)), and a non-zero exit after a caught
  exception, which the launcher's crash sentinel reads.
- **The cross build for an embedded aarch64 device** is SDL2 only (no X11, Wayland or desktop
  GL), and takes SDL from pkg-config and a host-built `zipdir`.
- **Every Linux build** is at glibc 2.28, by a Buildroot SDK.
- **The desktop's**, linux-x86_64's, has its SDL3 built in (the launcher's), and
  linux-aarch64's, cross-built too, its SDL2. Both are without the Wayland window of the
  engine's own, which needs waylandpp.
- **OpenAL Soft** in both is built from `Thirdparty/openal-soft` and shipped beside the engine
  as `libopenal.so.1` (`DXE_BUNDLE_OPENAL`), which the engine finds by its run path, the folder
  it is in. The desktop's PipeWire, PulseAudio or ALSA is opened at run time, so a system with
  no OpenAL Soft of its own plays
  ([what it is made of](https://github.com/JuggyMcNutty/dxlauncher/blob/linux-x86_64/ports/linux-x86_64/README.md#what-it-is-made-of)).
- **The UI's fonts** are `DXEngine.pk3`'s.

#### Big-endian machines

The Xbox 360's PowerPC is big endian, and the game's files are little endian. Every value read
from or written to one goes through `LittleEndian` (`DXEngine/Utils/ByteOrder.h`), which does
nothing on a little-endian machine:

- the typed reads and writes of a file, a package and an object's stream;
- the places that take a struct whole: a mesh's packed vertices, a WAV's 16-bit samples for Low
  Sound Quality, a demo's packet headers, a 565 texture's words for the GPU, the software
  device's texels and shots;
- a palette's colours, R, G, B and A in memory, read or made as words by shifts (a light's
  palette colour, the nearest colour of one, a snapshot's grey ramp), as the canvas's RGBA
  images made BGRA are, and the low-quality fog map's texels.

What is left as it is, or made for the machine:

- **A WAV's samples** of one byte (8-bit PCM, A-law, µ-law) and of three (24-bit PCM) are read
  as the file holds them, dr_wav's big-endian swap kept to its 16- and 32-bit words
  (`Thirdparty/dr_wav.h`, its `DXEngine:` notes).
- **The script's bytecode** is the engine's own copy, written in the machine's order as it
  loads.
- **A script struct's bool that native code reads** (a particle's and a laser beam's `bActive`,
  an alliance's `bPermanent`) is the first bit of its word by its mask, as a `UBoolProperty`
  sets it. It is never a C bitfield, whose bit a big-endian compiler takes from the word's top.

#### The Xbox 360

This branch's, `xbox360`: a title, `DXEngine.xex`, built by xsdk's toolchain (CMake's `XSDK`)
and packed by its `elf2xex` under a title ID of its own (the port's `engine.cmake` on
DXLauncher's `xbox360` branch).

**The build and its threads.**

- **`-mstrict-align`**: everything in the title is built with it. GCC otherwise merges two
  32-bit stores into one 64-bit `std` wherever it knows a word's alignment alone, and one into
  the GPU's write-combined memory at an address not 8-byte aligned raises an alignment
  exception that hangs the whole console, as the canvas's tiles' zeros would, stored so into
  the vertex buffer at the first HUD drawn.
- **Stacks**: the title's stack size is every thread's there, each stack committed whole. The
  title keeps xsdk's 1 MB, and the engine runs on a thread of its own with the scripts' 16 MB,
  the main thread waiting on it.
- **Hardware threads**: a thread starts on its maker's hardware thread there. The scene's
  workers and the software device's move to one each, the scene's four on the other two cores,
  so that the engine's thread has its core to itself: a worker on that core's second hardware
  thread takes about half of it ([measured](#single-changes-measured)).
- **Memory**: the title's 480 MB hold its GPU's memory too. The Vulkan device's vertex, index
  and staging buffers take 30 MiB where the desktop's take 148, and the collector's resident
  figure is the title's pages as the kernel counts them (`MmQueryStatistics`).

**The Vulkan device on vulkan4xenon.** Its Vulkan is vulkan4xenon's, linked in: the port's
build renames its entry points `v4x_vk*`, so volk's pointers keep the API's names, and volk
starts from `v4x_vkGetInstanceProcAddr`.

- **The scene's format** is ten bits a channel, as the desktop's, with a D24S8 depth buffer,
  vulkan4xenon's one (`SceneTextures.h`). At eight, the present's brightness curve parts the
  darkest levels into steps, the near-blacks black and the darks' hues off.
- **The present and the bloom**: vulkan4xenon samples ten bits by nearest alone and draws a
  blit into 8_8_8_8 alone, any other blit or copy made on the CPU a row at a time, the frame's
  whole time. So the scene reaches the present's image by a draw, the present and the bloom's
  first step read it by nearest at its own size, the render scale is held at 1
  (`SupportsRenderScale`), and the bloom's own images, which its steps filter, are B8G8R8A8
  (`BloomFormat`).
- **Textures** are bound a batch at a time. A texture's changed rectangle goes as whole rows,
  which vulkan4xenon copies straight in, where a part of each row it reads back from the GPU's
  write-combined memory first, slowly.
- **The staging buffer** is in vulkan4xenon's cached memory, the CPU's own
  (`BufferManager::CreateUploadBuffer`), which each copy from it into an image, made on the
  CPU, reads at the cache's speed. Write-combined memory the CPU reads at some 40 MB/s, a
  map's first frame waiting on its textures and light maps (bugs.md ENG.64); and the copies
  vulkan4xenon draws on the GPU from there leave the light maps of some surfaces wrong, which
  ones changing from build to build: wall tops lit, a plaque and a bench dark, where the
  desktop's are not (bugs.md REN.97).
- **Shaders** are compiled on the console by vulkan4xenon's xost, whose GLSL they keep to
  (`XENOS`):
  - a vertex's flags are a float, its bits read by float maths after rounding, as xost
    interpolates every varying, `flat` or not;
  - the pixel's depth is the vertex's, not `gl_FragCoord.w`;
  - the dither's size is given, not queried;
  - the blur's texel step is a push constant, not an offset;
  - a mirror's clip plane is in clip space, `dot(gl_Position, plane)` being the one clip
    distance xost takes.
- **The scene's fragment shader** is a variant for each set of flags a draw takes
  (`SPECIALIZED_FLAGS`), what the draw does not use left out, compiled the first time a draw
  takes it (`ShaderManager::SceneVariant`, `RenderPassManager::GetPipeline`). xost runs both
  arms of every branch whose arm samples a texture, so one shader for all the flags fetches
  every texture and works out every path for every pixel: 117 instructions and 11 fetches,
  where a wall with a light map alone takes 8 and 2 ([measured](#single-changes-measured)).
- **A detail texture's bands** are those the surface's nearest corner reaches, the view's depth
  across a polygon being least at a corner.
- **A light-map page's row** has its casts to bytes stored eight texels at a time before any is
  read back (`ToPageRow`, `CastsStored`), where each read at once waits on its store.
- **The display** has its one mode, the game full screen on it. `TOGGLEFULLSCREEN` and
  `ENDFULLSCREEN` log as the original's and change nothing, vulkan4xenon making a swapchain of
  the display's size alone (`RenderWordsConsole` on the console: both toggles logged, the
  swapchain kept, its shots the run's before).

**The device's thread.** The Vulkan device runs on a thread of its own, on the second core's
first hardware thread at a priority over the scene's worker there
(`DXEngine/Xbox360/DeviceThread.cpp`). `DXE_DEVICE_THREAD=0` keeps the device on the engine's
thread.

- **Each call the engine makes is recorded** with copies of what it was given, and made there
  in its order, so that the device's vertices, batches and uploads and the frame's submission
  to the GPU run beside the engine's work. The device is called from that thread alone once
  made, as xsdk's GPU layer is called from one thread at a time.
- **What it reads through the copies is what it would have read at the call**:
  - a texture new to its cache is uploaded at the call itself, the engine waiting;
  - a texture's changed texels are written before the frame's first draw of it and not again
    within the frame;
  - a light map's place in its page is its own until the map's level goes (`LightmapAtlas`);
  - the frame's draws are all made before `Unlock` returns, its submission running beside the
    next tick;
  - the engine collects garbage and loads maps outside a frame alone;
  - a call that answers waits for every call before it.
- **A call that throws** on the device's thread is thrown at the engine's next call, the calls
  recorded after it dropped and every call from then on, and each `Lock` after throws, as a
  device lost does: the device draws nothing again.
- **A chunk of calls** made larger for one call goes back to a chunk's 32 KB once made.
- **Proven**: each draw's textures, hashed as recorded and again as made, are the same in 70.7
  million draws of twelve DXCapture consoles on a desktop build of this branch with the thread
  switched on, and in 4 million of Liberty Island's and Hong Kong's on the console.

**Sound and the log.**

- **Sound** is SDL3's (`DXE_AUDIO_SDL3`). Its two threads, SDL's feeder and the engine's mix,
  run on the last hardware thread (`SDL_AUDIO_XSDK_HARDWARE_THREAD` in the environment names
  another). Each starts on its maker's, the engine's, where it would take turns with the
  frame.
- **The log's lines** reach the title's log (stderr, beside the `.xex`) and the last run's from
  a thread of their own, on the last hardware thread, handed to it as they are logged
  (`Logger::WriteBehind`), from the last run's start to its save. The console's disk takes up
  to 0.4 s over a write now and then, which would hold the thread that logs, the game's frame
  among them (bugs.md ENG.66).
- **What waits for the title's log** is held to 1 MB, a flood's lines past it left out and
  counted in a line of their own.
- **A line** goes to the title's log in one write, so in one datagram on the network log.
- **A collection's `Garbage:` line** has newlib's heap beside it: its size, the part of it
  free, the free top a trim would give back (the heap gives back its top alone, keeping its
  high-water mark), and the blocks of 256 KB and more, mapped apart from it and given back as
  they are freed.

**The title's words.** A title starts with no command line.

- **Where its words come from**: the launch data the title that started it gave (DXLauncher's,
  or its own RELAUNCH), else `DXEngine.args` beside it, one a line.
- **Backslashes**: a path's backslashes are made slashes, which xsdk takes as its own and the
  C++ library alone splits a path at, but in `--cmdline=`, `--url=` and `-u=`, which are no
  paths.
- **RELAUNCH** starts its title again, the new words its launch data, the `--env=` words this
  start took with them.
- **`--env=NAME=VALUE`**, the console's alone, sets that variable of the environment the
  console has none of, for the development switches:
  - `DXE_DEBUG_PRIORITY`: the engine's thread under the debug monitor's priority, so that an
    engine spinning leaves xbdm answering;
  - `DXE_VK_TRACE`: the Vulkan device's trace
    (`DXEngine/RenderDevice/Vulkan/VulkanTrace.h`), each step of its frames in the log as it
    is taken (1: frames, submits and their waits, flushes, clears and uploads; 2: each draw
    and call too, each line given 2 ms to leave), and a heartbeat every 100 ms from the last
    hardware thread, with the trace's line count and the title's free memory.

  xsdk sends the log over UDP to the PC that `net_log.txt` beside the title names, the
  heartbeat to the port after, so that a hang that takes the whole console leaves its last
  steps on the PC. The released title keeps these switches, by choice: each is off unless a
  word asks for it, and the heartbeat goes out only with `DXE_VK_TRACE` and `net_log.txt`
  both there.
- **`--return-to=<title>`**, DXLauncher's, names the title the engine starts again as it ends,
  which ended itself to start the engine. The launcher's line keeps what it would send
  (`hello`, `ready`, `relaunch <line>`), and those lines and `status <code>` are that title's
  launch data, the hand-back (`MainGame.cpp`, `LauncherLine`).
- **The hand-back** comes however the engine ended, an exception's end too, made in a buffer
  of the title's own, no memory asked for. Where its lines pass the launch data's 1,020 bytes,
  or XAM refuses the launch, the status goes alone.
- **An exception no thread caught** (the C++ library's `terminate`) writes what the log's
  writer holds, where the log's lock is free, and hands back a failing status too
  (`MainGame.cpp`, `OnTerminate`).
- **`DXEngine.version`**: the console's build writes it beside the title, what `--version`
  prints (`cmake/xbox360_version.cmake`), which DXLauncher reads there in its place: no title
  runs another and waits for it.

**The console's own.**

- **Folders**: its folder is `game:/`, and its home without `--userdir` is `game:/DXEngine`.
- **No signals.** The computer's name is `XBOX360`, `PRIMARYNET`'s address XAM's, and
  `inet_addr` the engine's own, newlib having none.
- **Sockets**: the title asks XAM for 64 datagram sockets, the game's server pings among them,
  keeping its 32 stream sockets and 16 KB buffers (`MainGame.cpp`, `xsdk_network_limits`).
- **What the game asks the system**: `GetLocalIP` answers the console's address, the Save Game
  screen's free space is the drive's by xsdk's `statvfs`, and `MEMSTAT` the title's memory as
  the kernel counts it.
- **A file written whole** goes first to a temporary whose name, cut with its hash after the
  cut, stays within FATX's 42 characters.
- **The keyboard** is XAM's (`DXEngine/Xbox360/ScreenKeyboard.cpp`). An editable edit window
  that takes the UI's focus, a save's name or a computer's login, opens it with its text; the
  text typed replaces the field's and presses Enter, a cancel Escape. A field that keeps the
  focus after is not asked again until the focus has moved. Under DXController's root window
  (`ControllerRootWindow`) the fields its own keyboard types into, opened by the pad's A, are
  left to it: the new game's name, a computer's login, an ATM's account, PIN and withdrawal.
- **A game's start** has a screen of its own (`DXEngine/Xbox360/StartScreen.cpp`): "DEUS EX"
  and "Loading", or "Joining <host:port>" for a start on a server's address, its dots moving,
  from `Launching` to the game's window, the packages' reads between some 12 s with nothing
  else on the TV. It is on a thread of its own, the GPU let go of before the render device
  takes it, and on an error before the window.
- **A dedicated server** has a screen on the TV (`DXEngine/Xbox360/ServerScreen.cpp`): the map,
  the console's address and port, the players, the uptime and ticks, the title's memory and
  the log's last lines, a pad's Back stopping it as a typed `exit` does. A dedicated server
  alone feeds that screen its log's lines.

#### Files

**A folder removed whole** (a save's slot by `DELETEGAME`, a save's new and old folders) goes
by `Directory::removeTree` (`DXEngine/Utils/File.h`):

- Each folder's entries are listed and the folder let go before any is removed. A link is
  removed as itself, never what it leads to.
- Not `std::filesystem::remove_all`: libstdc++'s holds each folder open while it removes what
  is in it, and the Xbox 360's file system will not remove a folder that is held open, so a
  slot that holds a folder is left with part of what it held.

**A file read from blocks of its own**: every file opened to be read, but on Windows
(`ReadFileImpl`, `DXEngine/Utils/File.cpp`).

- The blocks are 8 KB, 256 at most a file, the one longest unread taken for the next. A read of
  a block or more is the file's own, at once.
- The stream is unbuffered, so that each block is one read of the system's.
- Each collection closes the package streams, their blocks with them.
- Why: a package is read a few bytes at a time, from here and there across its thousands of
  exports, and the Xbox 360's reads take milliseconds each, newlib's stdio reading a 1 KB block
  at each seek (bugs.md ENG.65;
  [the console's start](https://github.com/JuggyMcNutty/dxlauncher/blob/xbox360/ports/xbox360/README.md#the-start)).
- The blocks let go stay in newlib's heap, which keeps its high-water mark: the space is free
  for what comes after ([measured](#single-changes-measured)).

#### Windows

What windows-x86_64's engine does of its own.

- **The build**: windows-x86_64's is llvm-mingw's, Clang on the UCRT, its C++ runtime and SDL3
  built in and OpenAL Soft beside it as `OpenAL32.dll`. The libraries are named to the linker
  where MSVC's `#pragma comment(lib)` named them.
- **It waits as long as it asks**: `timeBeginPeriod(1)`, where Windows' timer otherwise ticks
  every 15.6 ms.
- **Its log's lines** end in `\n` alone, as Linux' do.
- **A dedicated server's `RELAUNCH`** starts it again as a new process, its standard handles
  and no others handed on.
- **The crash reporter** is MSVC's alone, its relaunch to show a report (`--showcrashreport`)
  too: a crash under MinGW's build leaves its exception's code, which the launcher names.

#### The gamepad

Where the pad comes from in each build.

- **DXEngine's own pad**: the SDL2 and SDL3 display backends give the pad as polled state
  (`GetGamepadState`), and `GamepadInput` turns it into UE1 joystick keys and axes that
  `User.ini` binds. Menus get their own controls.
- **The pad's DXController mode** reads every attached pad (`GetGamepads`;
  [the mode](#the-pads-dxcontroller-mode)).
- **One SDL backend a build**: DXWidgets builds SDL3's when both are on.

  | Engine | SDL backend |
  |---|---|
  | linux-x86_64's, windows-x86_64's | SDL3's |
  | linux-aarch64's | SDL2's |
  | The PortMaster package's | SDL2's, the firmware's own, as PortMaster's rules ask: the Smart Pro's display is its vendor SDL2's alone |

- **A virtual pad**: each backend also has one of its own for the harness's timelines
  ([timelines](DEVELOPMENT.md#timelines)).

#### The launchers' lines

What the engine takes from the launcher that starts it, and hands back.

- `--cmdline=` (`OriginalCommandLine`) and `DXL_LAUNCHER_FD` (`LauncherLine`)
  ([running it](#running-it)).
- The console's `exec`, and its `open`, which takes the rest of its line as the URL, a map's
  file name among them.
- `RELAUNCH`: passed to the launcher, or a dedicated server started again by the engine itself
  (`Engine::Relaunch`, `GameApp::Relaunch`;
  [the menus' settings](NATIVES.md#the-menus-settings)).

#### Fullscreen under SDL

Which mode a window takes as it goes full screen.

- **With a size asked for**, it takes the display's mode nearest that size
  (`SDL_SetWindowFullscreenMode` under SDL3, `SDL_SetWindowDisplayMode` and `FULLSCREEN` under
  SDL2).
- **With none (0x0)**, it takes the desktop's mode, borderless (SDL3 with no mode, SDL2's
  `FULLSCREEN_DESKTOP`).
- **Which display**: the one the window is on, whose modes and size Screen Resolution lists.
- **With `DXE_SDL2_BORDERLESS_FULLSCREEN`** (the PortMaster package's build) it is always a
  borderless window covering the display, set up while the window is hidden:
  `SDL_SetWindowFullscreen` deadlocks on a GL window with the Smart Pro's vendor SDL2.
- **The X11, Wayland and Win32 windows** keep the desktop's mode. The Win32 one is a window
  with no frame over the display it is on, whose size alone Screen Resolution lists.
- **In a Wayland session SDL3 emulates a mode**: the frame is drawn at its size and scaled to
  the display by the compositor. This is by choice: Wayland lets no program switch the
  display's mode.

#### The window's place

The game's window opens at its size alone, where the system puts a new window, as the
original's viewport opens at Windows' default place
([the window](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/windrv-dll.md#the-window)):

| Window | Where it opens |
|---|---|
| Win32 | at `CW_USEDEFAULT` |
| X11, and SDL3's under X11 | where the window manager puts it |
| Wayland's | where the compositor puts it |
| SDL3's on Windows, and SDL2's | in the middle of the display |

- SDL makes a window in the middle of its display and keeps its corner as it grows, so SDL3's
  on Windows and SDL2's are put in the middle again for their size, not at Windows' default
  place.
- Back from full screen (Alt+Enter) the window takes its windowed size alone, where the window
  manager or SDL puts it back. The Win32 window goes where it was, as the original's viewport
  moves its window back.

#### Maximize

Maximize in the game's window toggles full screen, as the original's
([Maximize](NATIVES.md#small)); the Fatal Error window maximizes (the host's answer,
`OnWindowMaximize`).

- **Before the window is maximized**: the Win32 window, and SDL3's on Windows by a window
  procedure over SDL's, take Windows' `SC_MAXIMIZE`.
- **Once it is done**, outside full screen: SDL2's, SDL3's elsewhere, the X11 one
  (`_NET_WM_STATE`, maximized both ways) and the Wayland one (its toplevel's configure) take the
  window manager's maximize.
- **Those restore a maximized window** as it goes full screen and as it comes back: SDL brings
  a window back from full screen maximized as it went, which would be read as Maximize again.

#### The Fatal Error window

The window an error that ends the engine shows.

- **Its size** is 1500x800 DIPs, or less to fit the work area of the screen it opens on, the
  primary one, centred there. The taskbar is left out under SDL3, SDL2 and Win32; elsewhere
  the area is the whole screen.
- **Its keys**: Esc closes it as its close box does. In SDL3's and the Win32 window on Windows,
  Alt+F4 closes it and Alt+Space opens its window menu.
- **Under the error** it names the last run's log, which holds the same text: what Copy to
  clipboard copies lasts, on X11 and Wayland, only while the window does, unless a clipboard
  manager keeps it.

#### The property windows

The Advanced Options of `PREFERENCES` and the inspectors of `EDITACTOR` (`UI/PropertyWindow`)
are DXWidgets windows owned by the game's window. A dedicated server's are on their own, its
loop taking their events while one is open.

- **Size and place**: 344x486 DIPs at the screen's corner, or where their `[WindowPositions]`
  line puts them. The X11 window asks its window manager to keep that place (ICCCM's
  `USPosition`); Wayland's compositor places them as it likes.
- **The pointer**: while one has the focus the game lets the pointer go.
- **A colour's "..."** opens DXWidgets' colour chooser (`ColorPicker`) over the window, which
  takes its input until OK or Cancel.
- **The C++ classes the original's tree shows** (`Core.System`, `Engine.Engine`,
  `Engine.GameEngine`, `Engine.Input`, the client, the render devices, the net driver, Galaxy's
  audio) are tables of their StaticConstructors' properties (`NativeConfigClasses.cpp`). Their
  values are the engine's objects' where it keeps one, else their ini sections'. An array
  button's change stays in memory until the class's next save. `GET` and `SET` of those classes
  by name take the same tables.
- **The running game engine's `ServerActors` and `ServerPackages`** are its class's section's
  until an Advanced Options edit changes them (`Engine::GameEngineList`).

#### The mouse and the keyboard under SDL

**The mouse.** The game's view takes it in relative mode (`SDL_SetWindowRelativeMouseMode`
under SDL3, `SDL_SetRelativeMouseMode` under SDL2), which hides the desktop's pointer, keeps it
in the window and gives motion past the screen's edge; the UI draws its own.

- SDL3's relative mode ends as the window loses the focus. It is asked again as the lock is
  taken, and each time the focus comes back to a locked window.
- Where SDL3 refuses it (a Wayland compositor without the relative-pointer or
  pointer-constraints protocols), the view still turns by the pointer's motion, the pointer
  neither held nor hidden, and the log says the first refusal
  (`Window: SDL refused relative mouse mode`).
- SDL2 refuses none: it moves the pointer back to the window's middle instead, where the
  system lets it.

**The keyboard.** Text input is on only while the game takes text: its UI holding the keyboard
(every modal up grabs it) or the console typing (`Engine::TickWindow`, the window's
`LockKeyboard`).

- In play a desktop's input method so leaves held keys alone: KDE's press-and-hold accent
  picker takes a held letter in a Wayland window with text input on.
- On Windows, text input off, Alt+Space opens the game window's menu (`SC_KEYMENU`). SDL3's
  mnemonics hint stays off in it, and the Win32 game window keeps every other character typed
  with Alt from `DefWindowProc`, so that none reaches Windows' menu
  ([a key's name](NATIVES.md#small)).

#### The engine's own X11 window

It holds the pointer in the window in play while it has the focus, as the original clips it to
its client area:

- grabbed and confined, the server's raw moves taken through the grab (XInput 2.1);
- let go as the focus goes and held again as it comes back, a lock asked before the window had
  the focus (the game's start) among them.

#### The engine's own Wayland window

A dev build's, with waylandpp; no shipped port's, each taking an SDL window.

- **Its frame**: it asks the compositor for one and draws none of its own, by choice (the
  owner's, 2026-12-12). Where the compositor draws none (GNOME's), it has no title bar: it is
  moved by Super and a drag and closed by Alt+F4.
- **Its scale**: it draws at the compositor's, its buffers and EGL window made again as the
  scale changes, a fractional one too. It goes full screen on the output it is on.
- **The pointer**: in play it is locked and hidden, its relative motion's fractions kept for
  the next move. A seat with no pointer, a keyboard or a touch screen alone, is asked for none.
- **Its text** is typed by the locale's compose sequences, a dead key's among them, and by the
  desktop's input method (IBus's, fcitx5's) through text-input-v3, on while the game takes
  text, as SDL3's text input is. What the input method commits is typed as typed text is; what
  it is composing it shows itself, the game drawing none, as the original leaves an IME to
  Windows
  ([the keys](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/windrv-dll.md#the-keys);
  checked by `TypeConsole` under `DXCAP_BACKEND=Wayland`: [the UI](NATIVES.md#the-ui)).
- **Keys held** as it gains the keyboard are held, not pressed.
- **A GL swap** waits for the compositor's frame at most 50 ms, so a window the compositor
  hides plays on at 20 frames a second; Mesa's own wait would hold the game.
- **The software device's frames** go into buffers the compositor has let go.
- **A paste of its text** is written as the reader takes it, for a second at most. A reader
  gone ends the write, not the game.

#### The windows' icon

The icon the engine's windows show.

- **The game's windows** show `DeusEx.exe`'s icon group 128, as the original's windows show it
  ([the frame](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/wizard.md#the-frame)).
  It is read from the game's `System` folder as a window opens (`DXEngine/Utils/PEIcon.cpp`):
  its 32x32 and its 16x16 with the most colours.
- **Windows' `DXEngine.exe`** carries DXLauncher's drawing as the program's own icon
  (`Win32Resources/DXEngine.ico`, a copy of the launcher's), which Explorer, a taskbar pin and
  Task Manager show, and SDL3 gives its windows until the game's is set.
- **Without the game's exe** a window on Windows has the launcher's drawing; elsewhere it has
  none.

### Settings the launcher exposes

`LauncherSettings` reads the `Gamepad` and `Performance` blocks DXLauncher writes
([the keys](#settings-and-environment)).

**Render scale** is `RenderDevice::GetRenderScale`:

- A device whose `SupportsRenderScale()` says so (Vulkan, GL, software) makes its scene buffers
  at `GetRenderWidth()` by `GetRenderHeight()` and scales them to the window as it presents.
  The viewport, the canvas and the UI see the render size.
- The scale is held down so that the larger side is within the device's `MaxRenderSize()`: the
  software device's guard band, 8000 pixels, and the GPU's largest image, framebuffer and
  viewport on the Vulkan and GL devices.

**A scene the GPU cannot make**:

- **Multisampled**: a Vulkan scene the GPU cannot make multisampled is made with one sample
  from then on, logged, as the GL device halves a storage its driver refuses.
- **Even with its fewest samples**, for any error but a lost device or a GPU reset (its memory
  short, most often): the Vulkan or GL device makes it at a lower render scale
  (`RenderDevice::LowerRenderScale`), each step half the pixels, down to 0.25. The log names
  the size and scale asked, the error and the scale taken. A new window size or render scale
  asks the GPU again.
- **Refused at 0.25**, the device fails as at any other error: at its start the next device of
  its chain takes its place ([which device draws](#which-device-draws)); in play the game ends,
  the error said.

### The pad's DXController mode

With `Settings.json`'s `Gamepad.DXController` true the pad is read as the scripts of
[DXController](https://github.com/dsgls/DXController), dsgls's mod, take it, in the place of
DXEngine's own pad (`DXEngine/DXControllerPad.cpp`, `DXControllerStick.h`; `GamepadInput` hands
it the ticks). With it false or absent the pad is DXEngine's own
([the gamepad](#the-gamepad)).

- The pad is read only with `Gamepad.Enabled` and without `-nojoy`.
- `DeadZone`, `LookSensitivityX`, `LookSensitivityY`, `InvertY` and `CursorSpeed` are not read.
- There are no menu controls of the pad's own.

#### Buttons

A button is a press and a release as each changes. By default:

| Buttons | Keys |
|---|---|
| A, B, X and Y | `Joy1` to `Joy4` |
| The shoulders | `Joy5` and `Joy6` |
| Back and Start | `Joy7` and `Joy8` |
| The stick clicks | `Joy9` and `Joy10` |
| The four paddles | `Joy11` to `Joy14` |
| Misc1 | `Joy15` |
| The touchpad's click | `Joy16` |
| The d-pad | `JoyPovUp`, `JoyPovDown`, `JoyPovLeft` and `JoyPovRight` |
| Guide, and Misc2 to Misc6 | nothing |

The triggers are axes alone.

#### Axes

Axes go from -1000 to 1000, up positive:

| Control | Axes |
|---|---|
| The left stick | `JoyX` and `JoyY` |
| The right stick | `JoyU` and `JoyV` |
| The triggers | `JoyZ` and `JoyR` (0 to 1000) |

- **A stick** has a radial dead zone, the rest of its travel rescaled from 0 and shaped by its
  curve; the right one is then scaled. `InvertLookY` turns `JoyV` round.
- **The curves**, of the travel u:

  | Curve | Its shape |
  |---|---|
  | linear | u |
  | power | u to the power |
  | expo | (1 - e)u + eu³ |
  | sigmoid | a logistic of its steepness about its midpoint, stretched to pass through 0 and 1, blended with u by its strength |

- **A trigger** gives nothing up to its threshold, then a straight line to full travel.
- **An axis not at 0** is sent every tick; the first tick back at 0 sends one 0, never a
  release.

#### Events

Each event goes to the console's `KeyEvent` first, then to the root window, then to the key's
binding.

- **The binding's `Axis`** adds its speed x the value x 0.01 at the event, as a mouse's move.
  The value is first multiplied by the tick's time x 120 (the time held to 0.2 s), so that a
  stick turns the view as fast a second at any frame rate as with the mod's own launcher at its
  120 frames a second.
- **The console and the root window** are given the value as it is
  ([where it differs](NATIVES.md#the-pad)).

#### Which pad

One pad is followed: the first attached, until a button pressed or a stick pushed past a
quarter of its travel on another makes that one active.

- **Every button held is released and every axis not at 0 sent its 0** before a switch, as the
  active pad goes (the next attached taking over), as the window loses the focus and at a
  `GamepadReload`.
- **A button held through a `GamepadReload`** is pressed again only once it has come up.
- **While the window has no focus** no pad is read.
- **The log** says which pad's family is active (`DXController: the PS5 pad active`) and when
  it goes.
- **The windows**: the SDL3 and SDL2 backends read every attached pad
  (`DisplayBackend::GetGamepads`), a PortMaster firmware's own SDL2 among them (the Smart
  Pro's has no Misc2 to Misc6 and no GameCube family). The X11, Wayland and Win32 windows read
  none: the console's words then answer `None` and 0.

#### The system ini's sections

The system ini holds four sections, read as the engine starts, before the mod's classes read
their config, and at each `GamepadReload`.

**`[DXController.ControllerSettings]`.** A key missing is written with its default; a value
that does not read keeps the default.

| Key | Range | Default |
|---|---|---|
| `StickDeadzoneLeft`, `StickDeadzoneRight` | SDL's units, 0 to 32766 | 3500 |
| `StickCurveLeft`, `StickCurveRight` | `Linear`, `Power`, `Expo`, `Sigmoid` | `Power` and `Sigmoid` |
| `StickCurvePower` | 0.1 to 10 | 2 |
| `StickCurveExpo` | 0 to 1 | 0.5 |
| `StickCurveSigmoidSteepness` | 1 to 12 | 8 |
| `StickCurveSigmoidMidpoint` | 0.15 to 0.85 | 0.7 |
| `StickCurveSigmoidStrength` | 0 to 1 | 0.9 |
| `StickScaleRight` | 0.1 to 1 | 0.4 |
| `InvertLookY` | | False |
| `TriggerThreshold` | 0 to 255 of a trigger's travel | 30 |

Each `StickCurve` key from `StickCurvePower` to `StickCurveSigmoidStrength` is each side's,
the side's name after it (`StickCurvePowerLeft`).

**`[DXController.GamepadButtonMap]`.** A line is a button by SDL's name = a key's name without
`IK_`, its number, or `None`.

- The buttons: `a`, `b`, `x`, `y`, `back`, `guide`, `start`, `leftstick`, `rightstick`,
  `leftshoulder`, `rightshoulder`, `dpup`, `dpdown`, `dpleft`, `dpright`, `misc1`, `paddle1` to
  `paddle4`, `touchpad`, `misc2` to `misc6`.
- The defaults stand first, then the lines, the later of two for one button winning.
- A button put on a stick's or a trigger's key, or on a key another button has, is refused and
  logged. The one a line moved goes back to its default or, that taken, to `None`.
- Each button missing is written with its default.

**`[DXController.GamepadAxisMap]`.** A line is a source = a key's name, then `Scale=` (1000)
and `Deadzone=` (0, in the source's units) if wanted. The section is never written.

| Source | What it gives |
|---|---|
| `gyro.pitch`, `gyro.yaw`, `gyro.roll` | radians a second |
| `accel.x`, `accel.y`, `accel.z` | metres a second squared |
| `touchpad.x`, `touchpad.y` | -1 to 1 while it is touched, up positive |
| `joyaxis.N` | the joystick's own axis N from 0, -1 to 1 |

- The source, 0 within its dead zone, times the scale, held within -1000 to 1000, is sent as
  the sticks are.
- A key a stick, a trigger, a button or an earlier line has is refused and logged.
- The gyro and the accelerometer are switched on on every pad only while a line reads them.

**`[DXEngine.GamepadShift]`** is DXEngine's own, for a pad with fewer controls than the mod's
layout asks. DXLauncher writes it for a PortMaster device with one stick or none. The section
is never written by the engine.

| Line | What it sets |
|---|---|
| `Shift=` | A button by SDL's name, `lefttrigger` or `righttrigger`, or `None`. |
| `DpadWheel=` | `True` or `False`. |
| a button = | The key it sends while the shift is held, by the key's name without `IK_`, its number, or `None`. |

- A key a stick's or a trigger's, or one an earlier line has, is refused and logged.
- A button not named sends its own key under the shift.
- The log says what it set:

  ```
  DXController: DXEngine.GamepadShift: the shift lefttrigger, 11 buttons shifted, the d-pad steering the wheels
  ```

#### The shift and the wheel

- **The shift sends nothing of its own**: a trigger that is the shift sends no axis, a button
  no key.
- **A button pressed while the shift is held** sends its line's key, and its release that same
  key, the shift let go first or not.
- **With `DpadWheel`**, while a button whose press sent `Joy5` or `Joy6` is held, the d-pad
  sends no key and steers the right stick instead. Those are the mod's weapon and augmentation
  wheels: ten slots of 36 degrees, the first at the top, clockwise.
  - Up is the top slot, down the bottom one, right and left a slot round, again after 0.4 s
    held and every 0.15 s after.
  - `JoyU` and `JoyV` are the slot's direction at full travel.
  - The shoulder's release goes first, the stick's 0 after it, so the mod's wheel takes the
    slot it was on (`PadShiftConsole` with `tools/dxcap/timelines/pad-shift.txt`).

#### The console's words

The mode's console commands, tried after all of the original's:

- `GamepadReload` releases everything and reads the four sections again.
- `GamepadSampleCurve Left|Right <n>` answers n values (2 to 256) of the stick's output, 0 to
  1, at even steps of its travel, `%.4f` each, comma-separated.
- `GamepadGetRawMag` answers `L=<f> R=<f>`, each stick's distance from its centre, 0 to 1, as
  last read.
- `GamepadGetInfo` answers the active pad's family, or `None`. The families: `Xbox360`,
  `XboxOne`, `PS3`, `PS4`, `PS5`, `SwitchPro`, `JoyconLeft`, `JoyconRight`, `JoyconPair`,
  `GameCube`, `Standard`, `Unknown`.

### Rendering

Which device draws the game, what the renderer does on the CPU, and what each device does.
Deus Ex's look, as `Render.dll` and `D3DDrv.dll` make it, is described by feature in
[`NATIVES.md`](NATIVES.md). Its code is in `DXEngine/Render/` (`VisibleFrame.cpp`,
`VisibleMesh.cpp`), `DXEngine/Light/` and `DXEngine/Packages/Engine/Resources/Textures/`
(`FireEngine.cpp`, the fractal textures).

#### Which device draws

The engine starts the device chosen and, where that one does not start, the next in its chain
(`Engine::ChooseRenderDevice`, `RenderDeviceChain.h`, `Engine::CreateGameWindow`; the owner's,
2026-12-26).

**The device chosen** is the first of these that applies:

1. With `-nohard`, the software device, as the original's.
2. The `Type` `Settings.json` names.
3. The device the game's ini names (`GameRenderDevice`): the software device for
   `SoftDrv.SoftwareRenderDevice`, the Vulkan device for any other.

**The chain** after it:

| Device chosen | Tried in its place, in order |
|---|---|
| Vulkan | the platform's GL device, then the software device |
| A GL device, or D3D11 | the software device alone |
| The software device | nothing: it starts anywhere |

| Platform | Its GL device |
|---|---|
| A PC, Linux's or Windows' | the GL device, on desktop OpenGL |
| Android and ARM Linux | the GL ES device, on OpenGL ES: a handheld's driver has no desktop GL |
| The Xbox 360 | none |

- **A GPU device that does not start** has no driver, none it can use, or one that cannot make
  the first frame's scene buffers, pipelines or swapchain, which each GPU device makes at its
  start. The window is made again for each device tried.
- **Why a GL device after Vulkan**: so that a GPU with no Vulkan driver, or none the engine can
  use, draws the game still.
- **The software device in a GPU device's place** draws full screen as the settings have it
  but with `-noddraw` ([the command line](NATIVES.md#the-command-line)), as the original's
  `WindowedRenderDevice` takes `GameRenderDevice`'s place
  ([the software device](NATIVES.md#the-software-device)).
- **The settings keep the device they name**, tried again at the next start. On an R36H, whose
  Vulkan makes no surface under KMSDRM, the try takes under a tenth of a second
  ([verified](https://github.com/JuggyMcNutty/dxlauncher/blob/portmaster/ports/portmaster/README.md#verified)).

**The log** has:

- each device that did not start, with its error and what is tried in its place;
- `The GL device draws in the Vulkan device's place` where it starts there (on ARM,
  `The GL ES device draws in the Vulkan device's place`);
- where none does, one line with every device and its error that ends
  `the software device draws in its place`, the line the launchers show
  ([the check](DEVELOPMENT.md#the-device-chain)).

**A CPU driver counts as not starting.** A GPU device that finds only a CPU driver (Mesa's
lavapipe, llvmpipe or softpipe, or Microsoft's Basic Render Driver under the D3D11 device)
gives way too, the software device being the faster on the CPU
([against Mesa's](#the-software-device-against-mesas)). With `"CPUDriver": true` it is asked
for:

- the Vulkan device takes lavapipe, the GPUs passed over;
- the GL device takes llvmpipe (`LIBGL_ALWAYS_SOFTWARE=1`, set before GL loads), on Linux
  alone: on Windows the GL device draws through the GPU's driver whatever the key;
- the log names the driver either draws through.

#### The renderer's CPU work

The renderer's CPU work is lighter than Surreal Engine's. What single changes measure:
[measured](#single-changes-measured).

**Light maps**:

- They are lit only where a light reaches. A map whose animating or moving lights changed is
  built, converted and uploaded again only where they reach, now or at its last build, each
  light's shadows unpacked only there (`LightmapBuilder::FindAddedLights`,
  `TextureInfo::UpdateWidth`).
- A light over 256 texels or more adds to the map through a table of its own: what each
  illumination from 0 to 255 adds to each channel, made once a light. Its texels' casts to
  whole numbers are stored eight at a time before any is read back (`CastsStored`). The table's
  values and a shadow's texels are a table's floats of the whole numbers (`WholeFloat`). The
  values are the same. Why: the Xbox 360's core moves a value between its integer and
  floating-point registers through memory, each read waiting on its store, four times a texel
  with a cast at each texel.
- A map's lookup, each frame for each surface drawn, reads what it asks of each light from
  what the light's check takes once a frame (`LightSystem::CheckLight`): whether it animates,
  is LE_OmniBumpMap, bDynamicLight, bSpecialLit or bStatic. None changes while the frame draws,
  and a read of the actor's properties at each surface is each a miss in the cache.

**The light tree** and each surface's lights that can move are kept while no light changes,
the level's surfaces' apart from each mover's, with the map it last drew.

**Fog maps**:

- They take only the fog lights a line of sight from the eye to them can cross: their sphere
  against the pyramid from the eye to the map's corner texels (`FogmapBuilder::Reaches`).
- A map no fog light reaches stays all clear, its texels neither placed nor built, sent once as
  it clears, and kept on its surface, whose passes go by whether it has one
  (`LightSystem::UpdateFogmapTexture`).

**The clipper's occlusion grid**:

- It is one row per image row and one column per image column, up to 16384 a side
  (`BspClipper::MaxWidth` by `MaxHeight`). Each row's spans are in a cache line of its own
  while 15 fit, then on the heap (`BspClipper::ClipRow`).
- Its non-SSE (ARM) build, as its SSE one, skips the clip for a triangle wholly inside the
  view. Surreal Engine's tested a vertex's index there, not a distance's sign, and clipped
  every triangle.
- A surface is clipped once and filled into the grid as one polygon, a span to a row
  (`BspClipper::DrawPolygon`).
- A span that closes a gap in a row goes on into the gap after it (`BspClipper::DrawSpan`).
  Surreal Engine's passes that gap over, leaving it open, so what lies behind counts as showing
  and is drawn.

**One-sided surfaces** seen from behind are skipped before the visibility test, and a
surface's points are gathered only when a test needs them.

**The walk's geometry ahead** (`WalkAhead`):

- **What**: the part of the visibility walk that reads the view alone is worked out on the
  scene's workers as the walk goes. That is a node's box projected to its rectangle
  (`BspClipper::ProjectBox`), and a level polygon clipped, projected and each row's ends found
  (`BspClipper::ProjectPolygon`).
- **For which nodes**: those the last walk of the view visited, in its order; a polygon only
  where its node's box passed then and it faces the eye.
- **The walk decides as it would alone**: it takes each one that is ready, works any other out
  itself by the same functions, and makes every test and fill of the grid itself
  (`BspClipper::TestBox`, `CheckSurface`), in its own order.
- **Which frames have a last walk**: the main view's frame and a ViewportWindow's, which the
  renderer keeps. So does the sky's frame of one, made anew each time it is drawn: its walk
  ahead is the kept frame's (`VisibleFrame::SkyAhead`).
- **What works all out itself**: a mirror's or a warp zone's frame, a walk STAT OCCLUSION
  times, and any walk with `DXE_WALK_AHEAD=0`.
- **A warp zone's `Generate`**, a script run mid-walk, stops the workers first, and the walk
  works the rest out itself (`WalkAhead::Abandon`).
- **Fetched into the cache**: as the walk goes, the nodes the last walk visited next, four
  visits ahead a node's lines and its entry, two ahead its surface (`WalkAhead::Fetch`).
- **A sky surface** takes its rows from the workers as well. Its spans are appended to its sky
  zone's frame's (`BspClipper::CheckPortal` into an array), not made an array of their own and
  copied.
- **A portal's frame** fills its grid but where the portal's spans show, from bits each span
  marks, in whatever order they came, with no sort (`BspClipper::Setup`). Its grid's rows are
  made at its first set-up, at the frame's size. A span is 8 bytes, its row 32 bits.

**The actors' places in the BSP**:

- A static actor, which does not move, is filed when the level sorts its actors (static first,
  as the original's), then a sixteenth of them a frame, in turn, should a script change one's
  look. Only those with a render iterator are visited each frame
  (`RenderSubsystem::UpdateStaticActors`).
- The dynamic ones are filed each frame. An actor's mesh box is kept while its mesh and the
  bits of its place, pre-pivot, turn and draw scale stay the same (`UActor::BspInfo.MeshBox`).
  The actors ahead are fetched into the cache (`DXE_PREFETCH`), the boxes made on the scene's
  workers and filed in the level's order.

**The occlusion proxies**:

- The level's actors that may take one, and a mesh's render box, are gone through once a
  scene, at its first frame, the sky's and the mirrors' frames taking them
  (`RenderSubsystem::ProxyCandidates`). They are gone through again after any script has run
  since (a scripted texture's, a warp zone's `Generate`; `Frame::ScriptRuns`).
- A hidden actor is passed over on that flag first, and the actors ahead are fetched into the
  cache.
- The level's actors in runs and each frame's rectangles are worked on the scene's workers,
  what they find taken up in the level's order.
- A mesh's render box is kept with the actor while what it is made from is the same bit for
  bit: its mesh, place, pre-pivot, turn, draw scale, particles flag, animation and frame of it
  (`BspInfo.ProxyBox`). It is let go of as its mesh dies in a collection.

**Movers' mirrors**: each frame looks only at the movers with a mirrored face, found with the
static actors (`RenderSubsystem::MirrorMovers`).

**The level's lights** each frame (`LightSystem::BeginFrame`) are found among its actors in
runs on the scene's workers, the actors ahead fetched into the cache, each run's in order.
They are then taken in the level's order, a flickering light's draw of the random numbers and
an animating light's stamp among it, as a pass through the actors one by one takes them.

**Light maps in shared pages** of 1024 texels a side (`LightmapAtlas`):

- Each map is placed when it is first built at its size, with a border of 4 texels repeating
  its edges. A surface's points lie between its map's first and last texel centres, where the
  bilinear filter takes the edge texel, as `D3DDrv`'s does though it wraps; the border gives the
  anisotropic filter the same past them.
- A page's texels are 8-bit BGRA, 4 MiB a page, or four floats, 16, as the device asks
  (`RenderDevice::LightPagesAsBytes`). Either is exact: a map's channels are whole numbers of 0
  to 127, a 255th each.

  | Device | A page's texels |
  |---|---|
  | OpenGL ES | bytes: Mali's and PowerVR's filter no floats, and the Air X's Adreno draws a fifth more frames by them |
  | Vulkan | bytes where the GPU filters no floats (PowerVR's, the Air X's Adreno, the Xbox 360's), else floats. They go up as RGBA8, red and blue swapped: as a BGRA8 image a page that changes costs that Adreno 6 ms a frame |
  | software | bytes, its own texels' form |
  | desktop GL, D3D11 | floats |

- A map too large for a page is drawn on its own, in four floats a texel, as the fog maps are.
- The surface is given the page at the map's place (its pan moved by it), which the devices
  draw as any texture. A map's change is sent as a part of its page.
- A map with a page keeps no texels of its own: each build is written into one scratch map,
  then into its page. Its static part is kept as bytes, three a texel, the builder's whole
  numbers of 0 to 127 exactly. Not as floats: a map's own copy and its static part as floats
  take the Xbox 360's title out of memory as Liberty Island is explored.
- The opaque surfaces are drawn by zone, texture and light map
  ([draw order](NATIVES.md#draw-order-and-movers)), so a run of one texture and one page is one
  batch where descriptor indexing is missing (the Smart Pro's).

**Meshes**: a LOD mesh's each vertex is animated, lit and fogged once a draw, a plain mesh's
worked at each face's corners. A run of faces with one texture is drawn in one device call, set
up once (the GL device's `DrawGouraudTriangles` too).

**Meshes worked out on worker threads**:

- **What**: while the BSP's opaque surfaces draw, each mesh actor's own LOD mesh but a
  particles one is worked out on the scene's workers (`RenderSubsystem::SceneWorkers`: the CPUs
  the process may run on, six at most, none on one, `DXE_SW_THREADS` as the software device's).
- **Its vertices** are placed at the frame's pose, their normals made and each lit, as its draw
  would. The actor's lights are set up before, on the frame's thread, in the actors' order, as
  its first draw sets them up (`VisibleFrame::StartMeshes`, `MeshPrep`).
- **Its faces** are gone through as its draws go through them: those within the budget with a
  texture, each one's corners, texture coordinates and pass, whether it faces away, and which
  corners an unlit face before it has made unlit (`PreparedFace`).
- **Its draws**, the opaque pass's and the translucent's, take them. The frame's thread is left
  the textures, the batches and the device, in the faces' order. They are taken while the
  draw's flags and the texture slots it fills are those the worker found, and STAT MESH is not
  shown, whose figures the faces count. Else, and for what the actor holds, the draw works its
  own out.
- **A script about to run while they are live** (`Frame::ScriptRunHook`) waits for the workers
  and drops their work, the lights set up for an actor not yet drawn undone. Each draw from
  there works its own out: a script can move an actor before its draw.
- **The picture is the same**: `DXE_MESH_FACES=check` holds each draw that takes the faces
  worked out ahead to its own way, its batches the same bytes
  ([the variables](#the-environment)).

**The water's step** takes a place round a texture's power-of-two sides by its low bits, as
the original's masks take it, not by remainders, and keeps its copy of the fields from step to
step (`FireEngine::WaterPass`).

**A wet texture's texels** are shifted eight at a time, their shifts read and their texels
stored at once (`FireEngine::ApplyWet`): a byte read just after the one before it is stored
waits on that store on the Xbox 360's in-order core. One that is its own source is shifted a
texel at a time.

#### What the devices share

- **Half a pixel**: every device draws a 3D frame's polygons half a pixel right of and below
  where its projection puts them, as `D3DDrv` draws the original's
  ([the scene's pixels](NATIVES.md#the-scenes-pixels)).
  - It is `PolygonShift` before the frustum in `SetSceneNode`, for a frame with
    `SceneNode::PolygonsAtFX15`: `VisibleFrame::SetupSceneFrame`'s, a mirror's, sky's, warp
    zone's and viewport window's among them, and `DrawClippedActor`'s.
  - A canvas's frame and the coronas' take none, and a sprite's quad is moved back by it at its
    depth (`VisibleFrame::TileOffset`).
  - The frame's `Projection`, which the clipper and the HUD's projections use, keeps the middle.
- **Ten bits a channel on the GPU devices**: the Vulkan device's scene buffer, post-process
  images and bloom levels are A2B10G10R10, the GL device's RGB10_A2 and the D3D11 device's
  R10G10B10A2 (`SceneTextures::SceneFormat`). Every blend clamps at 1, as `D3DDrv`'s 8-bit frame
  clamps it,
  where Surreal Engine's 16-bit float keeps a modulated blend's 2 x src x dst for the draws
  after it. On the Vulkan device `LightConsole`'s Spotlight0 comes out block for block as on
  the GL device, and `DrugConsole`'s HUD windows over the drugged view within a level of it.
- **A mover's depth**: a mover's surfaces take a step and a slope of 1 toward the viewer, and a
  polygon the brush tracker filed in the plane of a level surface a step away from it, on
  Vulkan, GL, D3D11 and the software device (`SurfaceInfo::DepthBias`;
  [draw order and movers](NATIVES.md#draw-order-and-movers)). Each device's way: the Vulkan
  scene pipelines' dynamic depth bias, set as it changes; GL's `glPolygonOffset`; D3D11's
  rasterizer states' `DepthBias` and `SlopeScaledDepthBias`; the software device's own.

#### The bloom

`"Bloom"` is the Vulkan, GL and D3D11 devices'.

- **What blooms**: what of the world's frame and the weapon lies over half the scene's range,
  by a pixel's brightest channel, eased in over a knee of 0.1 below that. It is taken as the
  world ends (`RenderDevice::TakeBloom`), blurred over four halvings at the spread of
  `BloomAmount`, and added into the scene there.
- **What stays sharp**: the HUD's and the menus' windows, drawn after it. The screen flash and
  the menus' masks, drawn over the world after it, cover it as they cover the world
  ([the screen flash](NATIVES.md#the-screen-flash)).
- **The threshold is under 1**, as the devices' ten-bit scene buffers hold no more: Surreal
  Engine's of 1 blooms only what a float buffer's blends push over it.
- **The D3D11 device's passes** bind samplers of their own, as the others' do: the bloom, the
  present and the gamma-corrected read-back sample the image linearly, held at its edges, and
  the present the dither texel for texel, repeated.

#### The Vulkan device

What the Vulkan device does of its own.

- **A frame in flight**: the game tick, and the next frame's work up to its first vertex (the
  scripts' PreRender, the scene's filing and visibility), run while the GPU draws the previous
  frame.
  - `CommandBufferManager` keeps one frame in flight, and `WaitForFrame()` collects it before
    anything it uses is touched: at the frame's first vertex (`ReserveVertices`) or texture
    uploaded whole, or before a texture cache cleared or the scene's images made again.
  - What a frame lets go is deleted once that frame has been drawn.
  - Not at the device's Lock: a wait there holds the engine's thread while the GPU draws
    ([the Xbox 360's frame](https://github.com/JuggyMcNutty/dxlauncher/blob/xbox360/ports/xbox360/README.md#performance)).
- **The swapchain** is made again for a new size asked, not for an extent the surface clamps,
  after waiting for the device. One the driver refuses is logged once with its result and tried
  again at each frame, its present pass made only with it. It takes an 8-bit UNORM format in
  the sRGB colour space, never one that encodes sRGB itself, the present writing the frame's
  gamma.
- **Presenting**: with vsync it presents FIFO, a late frame held to the next refresh, never
  torn. Without, it takes immediate presents, else mailbox where the compositor offers no
  immediate ones (GNOME's Wayland), else FIFO.
- **Without descriptor indexing**: without every descriptor-indexing feature its bindless set
  uses (partial binding, runtime arrays, non-uniform indexing, update-after-bind, a variable
  count) and room for that set, it binds a descriptor set per batch instead of bindless
  textures.
- **A clamped tile's sampler** mirrors once and clamps where the GPU has
  `VK_KHR_sampler_mirror_clamp_to_edge`, else clamps to the edge, the same texels, as the GL
  device falls back.
- **Clipping**: a mirror's frame alone is clipped at its plane, its `NearClip`, by a clip
  distance. Every frame is clipped at the near and far planes, its depth never clamped, as
  `D3DDrv`'s is cut there ([the near plane](NATIVES.md#the-near-plane)). Without
  `shaderClipDistance` the mirror's frames take scene pipelines of their own that discard what
  lies behind the plane, and no other draw has a discard.
- **Textures**: it decodes on the CPU what the GPU cannot sample or filter (BC1, RGB8,
  RGBA32F), and converts the fog maps for upload in NEON on ARM. A mip bigger than its 64 MB
  staging buffer goes up in bands of rows.
- **Its shots** copy the ten bits out and make them bytes as the GL device's `ReadPixels`
  does. A blit to BGRA8 would round them to the nearest byte, the drugged frame 1% dark.
- **No depth bias**: its draws take none, as the GL device's take none, nor do `D3DDrv`'s but
  its detail passes
  ([detail textures](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/d3ddrv-dll.md#detail-textures)).
  A translucent draw biased by its slope shows through the opaque one in front of it from afar:
  an augmentation canister's inner glow through its shell (`CanisterConsole`).
- **A tile** is snapped to whole pixels only where the scene has more than one sample, a GPU
  held to one drawing it as Off does.
- **Multisampled**, its scene shader reads a texture at the pixel's centre, as without
  multisampling. `TileConsole` on RADV, at 2x and 4x, draws its grey boxes pixel for pixel as
  without it, the `FontMenuHeaders` text at 1.00 of `D3DDrv`'s brightness block for block.
  Not at a covered sample (`centroid`), as the GL device's shader reads it: a pixel two
  triangles share, along a tile's diagonal, then takes skewed derivatives on RADV, and with
  them another mip. On Mesa's radeonsi the GL device's tiles stay within a level of their
  picture without multisampling.

**Which GPU it draws on**:

- **With `"Device"`**: the GPU fit to draw whose name is that text, else the first whose name
  holds it, without regard to case. The CPU driver is never matched: `"CPUDriver"` alone takes
  it.
- **With no `"Device"`, or one that matches none** (which is logged with the names of the GPUs
  that are fit): the first GPU by type, discrete, then integrated, virtual, other and the CPU,
  a layered driver (Dozen) after a native one of its type, and within those in the loader's
  order.
- **The system's choice** (Windows' graphics preference, `DRI_PRIME`,
  `MESA_VK_DEVICE_SELECT`) so counts only between GPUs of one type: a hybrid laptop's discrete
  GPU is taken over its integrated one whatever the system prefers.
- **The log** names the GPU taken and why (`[vulkan] GPU taken, <name>: <why>`). A GPU passed
  over for a missing extension or queue is logged with what it lacks, and one without
  `samplerAnisotropy` filters without it.

#### The GL device

It runs desktop GL 4.2+ and OpenGL ES 3.1+ from one code path: `RenderAPI::GLES` and
`RenderDeviceType::GLES`, with `IsGLES` read at init from `glGetString(GL_VERSION)`.

- **An ES 3.1 context** comes from every Linux window backend: SDL2 and SDL3 through
  `SDL_GL_CONTEXT_PROFILE_ES`, set before the window is made, as SDL chooses a Wayland or
  KMSDRM window's EGL config by it as it makes the window; X11 and Wayland through EGL with the
  ES3 bit.
- **The engine's own X11 window's EGL path needs EGL 1.5.** A vendor's EGL 1.4 (Mali's,
  PowerVR's) is given the software device there, by choice (the owner's, 2026-12-12): the
  launchers run the engine in an SDL window.
- **The render scale**: it draws at it, as the Vulkan device does
  ([the setting](#settings-the-launcher-exposes)).
- **One set of shader sources** compiles as GLSL ES 3.10 too: `CompileGlsl` prepends the
  version and highp precision, and the sources keep to `u`-suffixed masks, float literals and
  `std140` push-constant blocks.
- **No desktop-only calls**: `glClearDepthf` and `glDepthRangef`, `glDrawBuffers` for every
  `glDrawBuffer`, no `GL_DEPTH_CLAMP` or `GL_MULTISAMPLE` on ES, the plain blend calls, the
  null texture as `UNSIGNED_BYTE`.
- **GL errors** are asked for once a frame, not at each flush of its batches and each texture
  upload: every `glGetError` makes Mesa's GL thread finish all it has queued.
  - An error in a frame (`Lock`, `Unlock`, a texture made, a read-back) is logged with its
    names, each line once, and the game goes on, the call that erred having done nothing. One
    naming a lost context ends the game, named.
  - An error where a thing is made at the device's start fails it, named, and the software
    device draws.
- **A draw sets only the state that differs** from the last draw's (`DrawState`: program,
  samplers, textures, blend, depth), forgotten wherever else that state is set.

Its parts:

- **ES 3.1, not 3.0**: the shaders bind their samplers with `layout(binding)` and place their
  stages' variables by `layout(location)`, which GLSL ES 3.00 lacks, and the multisampled scene
  buffers are ES 3.1's (below), attached by `glFramebufferTexture2D`. Nothing is ES 3.2's, so
  an ES 3.1 GPU (Mesa's v3d, Panfrost on Mali Midgard) draws: `ProveConsole` with
  `gles-settings.json` under `MESA_GLES_VERSION_OVERRIDE=3.1` gives OpenGL ES 3.1 and both
  shots. `gl_FragCoord.w` is 1/w on ES as on desktop, so the detail bands fall at the same
  distances on ES as on desktop.
- **Antialiasing on ES**: the multisampled scene buffers are made with ES 3.1's
  `glTexStorage2DMultisample`, as ES lacks desktop GL's `glTexImage2DMultisample`. On either,
  the samples are halved until the colour's format and D32F each take them, by the counts the
  driver lists for each (`glGetInternalformativ`), and a storage or a scene framebuffer the
  driver refuses gets half, from then on, logged. It works on the desktop's ES context.
  DXLauncher keeps antialiasing off on a PowerVR, the Smart Pro's GE8300 among them, whose
  resolve is speckle.
- **The desktop context**: every window backend, Windows' own too, asks for a desktop 4.2 core
  context, as the shaders are GLSL 4.20 (`CompileGlsl` prepends `#version 420`). A driver
  without 4.2 fails at the context, not at a shader, with the window's error: the SDL windows'
  is SDL's own reason for the context it could not make, the Win32 window's names 4.2, the X11
  and Wayland windows' is EGL's error code.
- **A lost context**: each backend asks for a context lost on a GPU reset where the driver
  offers it (GLX's or WGL's robustness extension, EGL 1.5's attribute for desktop GL, EGL's
  robustness extension for ES; SDL2 passes none to EGL), and for one without it where the
  driver refuses that. The device reads the reset status at each `Lock`: a reset ends the game,
  named ([a lost device](NATIVES.md)).
- **`centroid` in both stages**: the vertex shader writes the texture's coordinate at a covered
  sample (`centroid`), as the fragment shader reads it. Before GLSL 4.30 the two stages must
  agree, or a strict driver refuses the link.
- **A frame's draws wait in a queue**, their vertices and indices in CPU staging arrays, each
  draw with its scene node: the node's constants, viewport and a mirror's clip. The queue is
  drawn, the vertices, the indices and every node's constants uploaded once
  (`glBufferData`, a node's constants bound as a range of the one buffer), at the frame's
  end, a depth clear, the bloom, a read-back, the texture cache's flush, full arrays, and
  before a texture changes that a queued draw uses. A light map's change at its first draw of
  the frame goes up with the queue waiting: no queued draw shows that part of the page, and
  a driver copies a page whole that changes once drawn with. A scene node comes
  hundreds of times a frame, and an upload and a draw at each is slow on a handheld's driver.
  Mapping the buffers' unused tails on every flush costs most of the GE8300's frame. Its
  persistent mapping (`GL_EXT_buffer_storage`, which
  Port Ex Machina's `tools/probes/probe-gles-sampler.c` finds working) the device does not use.
- **On OpenGL ES a light maps' page that changes goes round three images where the driver copies**
  (`GLUploadManager::SendPageRect`, `TakeIdleImage`): the GPU may still draw the last frames with
  the page, and some drivers keep those right by copying it whole before a write, 4 to 10 ms for a
  few texels on the H700's Mali and 2 ms on the A133's PowerVR. The first write after a draw is
  timed: 8 in a row over 1 ms, and from then on a change goes into the image drawn longest ago,
  once that has been sent the parts it missed. The two more images, 4 MiB each, are made at a
  page's first changes. Elsewhere, as on the RK3566's Mali, a page stays one image.
- **BC1** without `EXT_texture_compression_s3tc` and RGBA32F (the fog maps) without
  `OES_texture_float_linear` are decoded to RGBA8 on the CPU, and BGRA8 goes up as RGBA8, red
  and blue swapped, ES taking no BGRA upload.
- **A texture's levels** are those of its mip count (`GL_TEXTURE_MAX_LEVEL`), each its own
  size. A level with no mip of its own, a misfit one or one short of its bytes is zeros, so the
  chain is whole. A DXT1 texture's levels are made by their uploads
  (`glCompressedTexImage2D`), as ES takes no compressed format in `glTexImage2D`, zero blocks
  there. A texture whose top mip is short of its bytes, or larger than the driver's
  `GL_MAX_TEXTURE_SIZE`, is a white texel, as on the Vulkan device.
- **A new window size** changes the scene buffers alone: the textures stay, as the Vulkan
  device keeps them.
- **The samplers** set no `GL_TEXTURE_LOD_BIAS` on ES (no ES sampler has it): the scene shader
  takes `LODBias` in its lookups there instead (`LOD_BIAS`: `texture()`'s bias, the detail
  texture's `textureGrad` gradients scaled by 2 to its power). They set anisotropy only with
  `EXT_texture_filter_anisotropic` or `ARB_texture_filter_anisotropic`, or GL 4.6, on desktop
  GL as on ES, and `GL_MIRROR_CLAMP_TO_EDGE` only where a probe at init finds the driver takes
  it (else `CLAMP_TO_EDGE`).
- **Anisotropy** (8) goes on the smooth scene samplers, as the Vulkan device's, where the driver
  has it (`CreateSceneSamplers`). The NoSmooth ones point-sample with none, as `D3DDrv` does: a
  driver's anisotropy on a nearest filter averages several texels from a finer mip.
- **The post-process passes bind their own samplers**, as the Vulkan device's do: the present,
  the bloom and the gamma-corrected read-back sample the image linearly, held at its edges, and
  the dither texel for texel (`PresentPass.PPLinearClamp`, `PPNearestRepeat`). A sampler object
  on a unit overrides the texture's own state, and the scene's draws leave theirs bound
  (`DrawEntry`): without its own, the render-scale upscale would take the last draw's,
  point-sampled after the HUD's text.
- **Depth is clipped** at the near and far planes, as on the Vulkan device and ES
  ([the near plane](NATIVES.md#the-near-plane)): `DepthClipEnable` is D3D11's, on for the
  scene and off, a clamp, for the passes after it.
- **The screen flash** is a quad on the near plane, z -1 and depth 0, where the Vulkan device's
  z 0 is: at z 0, GL's depth 0.5, the depth test would pass it only where the windows draw
  nothing solid, leaving their text, bars and icons out of the flash.

**Its scene buffers**:

- They are RGB10_A2, by choice: darks banded less than in `D3DDrv`'s 8-bit frame, as in the
  Vulkan device's, at 32 bits a pixel. `LightConsole` under 02_NYC_Underground's `Light33`,
  gamma-corrected, has 63 levels under 64 where RGBA8 gives 54, no gap over 2 where it leaves
  6.
- `Hdr` is the Vulkan and D3D11 devices', from an scRGB swap chain: no window gives GL a float
  or HDR framebuffer, so the setting is not taken here.
- ES's too: the Smart Pro's GE8300 draws, resolves, samples and reads them, their ten bits
  kept (Port Ex Machina's `tools/probes/probe-gles-scene.c`), at no cost to its frame.
- A driver whose scene framebuffer of RGB10_A2 comes up incomplete gets RGBA8 (logged).
- The single-sample colour buffer and the post-process image are made with immutable storage
  (`glTexStorage2D`), which takes a format alone; a multisampled one by
  `glTexStorage2DMultisample` on ES, by `glTexImage2DMultisample`, mutable, on desktop GL.
- They hold the frame top row first, so a scene drawn in a window (a security camera's view on
  its computer) lands where the Vulkan device puts it: its viewport is placed from the top,
  where Surreal Engine's places it from the bottom.

**`ReadPixels`**:

- It reads the frame at the size it was drawn (`LastFrameSize`, not the window's), the right
  way up, the gamma-corrected one too. Surreal Engine's is an `#if 0` stub of D3D11 code, its
  shots black.
- RGB10_A2's go to bytes by a 4×4 ordered threshold (`RenderDevice::TenBitRowToBytes`, the
  Vulkan device's shots' too), so that a region's mean is the buffer's. The driver's rounding
  to the nearest byte reads the darks a tenth of a level under, 1023 not being four times 255
  (`MeshConsole`'s pier 0.7% darker).
- The gamma-corrected frame, which the present has dithered to bytes already, is read back by
  rounding.
- `Exit()` runs once and tolerates a failed unmap, as the intro can end the game after the
  window's context is gone.

**A mirror's frame is clipped at its plane** by a clip distance, as the Vulkan device's:

- `GL_CLIP_DISTANCE0` is on only in a frame whose `NearClip` is not the default, so the main
  frame draws as it would without it, and off for the passes after the scene.
- ES has clip distances only with `EXT_clip_cull_distance` (its directive the line after the
  version).
- Without it, as on the Smart Pro's GE8300, a mirror's frame is drawn by twins of the scene's
  two programs that discard what lies behind the plane. No other draw pays for a discard, which
  costs a tile-based GPU its removal of hidden surfaces before shading.
- The discard gives the clip distance's picture (`MirrorConsole`'s `Straddle` on Mesa with the
  extension set aside, within 0.03 of a level) at no cost to the GE8300's frame.

#### The software device

`DXEngine/RenderDevice/Software/` draws on the CPU, for a machine whose GPU has no driver.

- **Its frame**: its window is a bitmap's (`RenderAPI::Bitmap`), its frame BGRA8, as `D3DDrv`'s
  8-bit frame, with a float depth buffer, both at the render size.
- **Its threads**: it records a frame's calls, copying each scene node and vertex, and draws
  them on a thread for every CPU the process may run on (its affinity mask, a cgroup's quota),
  the game's among them (`SoftwareWorkers`, `DXE_SW_THREADS`).
- **Chunks and tiles**: each chunk of about 128 triangles is set up and binned to the frame's
  tiles of 64 pixels a side. Then each tile is drawn by one thread, the most binned first: its
  clear first, then what was binned to it in order.
- **Waves**: with three threads or more, and not with the float reference
  (`DXE_SW_REFERENCE`), the chunks go to the other threads in waves as they close, while the
  game's thread records what follows, the frame's clear with `Lock`. What is left, or else all
  of it, is drawn at `Unlock` on all of them. No frame is drawn while the next is recorded.

What a wave reads stays put:

- the recording's storage grows only once the wave is done;
- a texture changed in place after a draw not yet drawn named it (a light map's shared page,
  where its texels are among the draw's) has what is recorded drawn first, so each draw reads
  it as it was when the draw was made, as a `Flush` within a frame draws what is recorded
  before it lets the textures go;
- a quad's lanes outside its primitive sample where one inside does, so a draw reads no texel
  but its pixels'.

What it draws:

- **Triangles**, as the Vulkan device's. Each is in clip space by its scene node's transforms
  and held to the viewport. It is clipped at the near and far planes (z/w from 0 to 1, view z 1
  to 32,769, in every frame, as every device clips), and where a corner lies behind the node's
  clip plane (a mirror's plane in a mirror's frame) or outside a guard band of 8192 pixels. The
  frame is kept within the band: a window over 8000 pixels a side is drawn smaller and scaled
  up at the present. A polygon is a fan, (0, i - 1, i).
- **Its pixels**: a triangle is snapped to 1/256 pixel, its pixels by the top-left rule, as
  RADV and lavapipe cover them; its attributes are over w, at each pixel's centre. A line is a
  pixel wide.
- **Depth** is float, tested LEQUAL, clamped to the pipeline's range (the scene's 0.1 to 1, a
  line not depth cued 0 to 0.1). A mover's surfaces are biased as the Vulkan device biases
  them, constant -1 and slope -1 on a float buffer.
- **Textures**: a copy of its own of each, by cache ID, its colour 0 cleared or not as the
  draw that made it was masked or not, as every device keeps one
  ([one copy a texture](NATIVES.md#sprites)). It is BGRA8, each format converted as the Vulkan
  device's uploads and CPU decoders convert it, each mip with a column and a row past its edges
  repeating its first, for the bilinear filter. A realtime change is converted again, only the
  part that changed where it says so.
- **Tiles**: one square on the screen is a rectangle, its pixels and attributes those of the GPU
  devices' two triangles.
- **Sampling** as `D3DDrv` samples with the game's ini (`UseMipmapping=True`,
  `UseTrilinear=False`): bilinear, its weights of 8 bits, from the mip whose texels are no
  larger than the screen's pixels, no anisotropy; `PF_NoSmooth` the nearest texel; a texture
  wrapped, a tile held at its edges where its coordinates lie within it
  ([the software device](NATIVES.md#the-software-device)). The mip is the nearest to log2 of a
  quad's scale factor plus `LODBias` (`RenderDevice::LODBias`), whose -0.5 by default, fitted to
  `D3DDrv`'s frames, makes it the floor of log2.
- **`ReadPixels`** gives the frame before the ramp, but with `GammaCorrectScreenshots`.

**Shading**:

- The scene shader (`Scene.frag`) runs in fixed point, 2.14 in lanes of 16 bits, a quad of 2x2
  pixels at a time, through `SoftwareSimd.h`'s SSE2, NEON or plain loops, which give the same
  bits (the whole engine is built without fused multiply-adds, `-ffp-contract=off`). The alpha
  test and the blends are in float, on the frame's bytes over 255.
- One template (`SoftwareDrawPrimitive`) makes every pipeline: with each of a draw's flags
  read as it draws, the general one; with them fixed as it is compiled, the specialized ones a
  draw's flags select (`SoftwarePipelines::Select`), the same bits by construction.
- A float transcription of the shader and the blends (`SoftwareReference`) is the oracle they
  are proven against: each draw within a level of it, two draws over one pixel at most two
  (`DXE_SW_REFERENCE=check`).

**The present**:

- The frame goes through the gamma ramp, a table of 256 levels a channel of the present
  shader's contrast and gamma, its offsets with it (XOpenGL's mode by each pixel's largest
  channel too). Each pixel is first mixed toward its grey below a `Saturation` of 1.
- Where the window is the frame's size, that is each tile's last step. Else the frame is
  scaled to the window and letterboxed below a render scale of 1 as the Vulkan device's
  present, bilinear and held at the edges, the window's rows shared out in bands.
- Then it is handed to the window (`Widget::PresentBitmap`):

  | Window | How |
  |---|---|
  | SDL's | its renderer, which waits for vsync with `UseVSync` |
  | X11's | an image in memory shared with the server (MIT-SHM) where the server takes it, else `XPutImage`, each channel widened to 10 bits on a visual of 10:10:10 (depth 30); it does not wait |
  | Win32's | `SetDIBitsToDevice`, outside `WM_PAINT` too; it does not wait |

### Script VM

DXEngine reworks Surreal Engine's `ExpressionEvaluator` and `Frame::Run` for speed:

- **No `dynamic_cast` or heap allocation on the call path**: parameters come from
  `Properties`, and functions and events are found through `UClass::VirtualFunctionCache`. An
  event's arguments are a braced list on its caller's stack, copied into the call only when the
  object takes the event (`CallEvent`), not an `Array` made on the heap at every call, each
  actor's `Tick` a frame among them.
- **Each expression node is classified once** (`ExpressionEvaluator::Classify`,
  `Expression::TypedKind`), so conditions, `&&` and `||`, the commonest operators
  (`UFunction::FastOperator`) and assignments to plain variables evaluate as plain values, not
  through an `ExpressionValue`.
- **Statements run in place**: conditions, jumps, plain assignments, calls, `return;` and a
  foreach's next pass are run by `Frame::Run`, without an `ExpressionEvalResult` each
  (`Frame::ClassifyStatement`).
- **A call leaving out an optional struct or array argument** does not copy it, where Surreal
  Engine crashes.
- **The engine's casts** (`UObject::TryCast`) keep each type's last answers by the object's
  vtable, so `dynamic_cast` walks a class's bases once a class, not at each call.

Script runs under the original's guards ([stops the game](NATIVES.md#stops-the-game),
[a singular function](NATIVES.md#small)), on from the engine's start (`Frame::Guards`):

- the jumps are counted by `Frame::CountJump` from each level tick and each map load but a
  save's (`Frame::InitRunaway`);
- the nesting and each object's singular mark are kept by `Frame::GuardedRun` in
  `Frame::CallScript`.

### Game tick

How a level's actors are ticked, moved and collided.

- **Deus Ex's level tick is the original's**: the actor list in the original's order, static
  actors first and never ticked, an actor waiting for its owner's tick (`ULevel::SortActors`,
  `ULevel::TickDeusEx`, `UActor::StartTick`;
  [housekeeping](NATIVES.md#housekeeping-not-seen-directly)).
- **`AllActors` and `CycleActors`** find a class's actors from an index of the level's slots
  by the class (`ULevelBase::ActorsByClass`), made again when the list changes, not a scan of
  the level. The other iterators walk the level's list at each step, as the original's do
  ([the traces](NATIVES.md#implemented-not-as-the-original)).
- **The ambient sounds** each frame (`UDXEngineAudioDevice::StartAmbience`): the level's actors
  with one in reach are found in runs of its list on the scene's workers, the actors ahead
  fetched into the cache, each run's in order. Each sound is then started in the level's order,
  as a pass through the actors one by one starts them; starting a sound changes no actor.
- **Collision**:
  - a ray trace hands each BSP child only its part of the segment and tests a polygon's plane
    before its vertex count and surface;
  - a line tests the actors of only the cells it crosses, however long;
  - a box of 100 cells or more on an axis tests every actor in the hash instead;
  - each cell's actors sit in an open-addressed table (`CellTable`), where Surreal Engine keeps
    a `std::unordered_map` of `std::list`s.

**Deus Ex's traces, moves and physics are `Engine.dll`'s**
([implemented, not as the original](NATIVES.md#implemented-not-as-the-original)), in
`DXEngine/Collision/TopLevel/TraceTest.cpp`, `DXEngine/Collision/BottomLevel` (the box check
and the point check), `UActor_Phys*.cpp` and `UPawn_Tick.cpp`:

- its backoffs, and the multi-hit check's times and order;
- the movers a line meets where the level's BSP last filed them, in a `CellTable` of their
  own. They are filed by `CollisionSystem::FileMovers` at a map's load, but a dedicated
  server's, and a save, and by `RefileMovers` each frame drawn: the level's brushes found in
  runs of its actors on the scene's workers, each run's in order, then each mover refiled in
  the level's order;
- a mover's move and turn as one (`UActor::MoveBrush`);
- `FindSpot` and encroachment, moves held off what they meet as `ULevel::MoveActor` holds
  them, landing as `processLanded`;
- walking, falling, swimming, flying, rolling, a player's ladders, the speed pawns move at and
  how they turn, as `physWalking`, `physFalling`, `physSwimming`, `physFlying`, `physRolling`,
  `calcVelocity` and `physicsRotation`, a fall ending its frame where it lands.

**Each physics takes the whole frame**, as the original's `performPhysics` gives it once a
tick (`UActor::TickPhysics`):

- a pawn walks, falls, swims, flies, follows a path or climbs;
- any other actor falls, flies as a projectile, rolls, follows a path, moves as a brush or
  trails its owner;
- each steps the frame as the original's does (`UPawn::DeusExPhysWalking`,
  `UActor::DeusExTickFalling`, `UActor::TickRolling`, `UActor::TickProjectile`,
  `UActor::TickInterpolating`, `UActor::TickMovingBrush`, `UActor::TickTrailer`), a fall a walk
  or a swim hands over going on with its count of steps;
- so its speed, its slides, where it comes to rest and the move it hands on are the original's
  at the same frame rate, but for a swim out from under the water at some 1,000
  ([implemented, not as the original](NATIVES.md#implemented-not-as-the-original));
- then comes the turn by `RotationRate`, once a frame (`UActor::TickRotating`).

### Objects and memory

`DXEngine/GC` is a mark and sweep from roots, as UE1's collector
([the original's](https://github.com/JuggyMcNutty/dx-reverse-info/blob/main/core-dll.md#garbage-collection)).
A collection runs with no script running and no object half loaded
(`Engine::CollectGarbage`, in `EngineGC.cpp`).

**When a collection runs**:

- **Within a map load**: every map load's but Entry's, after the level is read and before its
  game is spawned, its `BeginPlay` run and its player logged in, as the original's `LoadMap`
  collects (Engine.dll `0x1038c1f0`); a saved level's before its `PostPostBeginPlay`
  (`Engine::CollectForMap`).
- **At the end of the frame**, when asked for: by the console's `obj garbage`, by 2048
  destroyed actors and windows let go since the last one
  ([destroyed actors](NATIVES.md#housekeeping-not-seen-directly)), and every `DXE_GC_STRESS`
  frames, as does a map load's that cannot run within it.
- **How much**: a map load's and the console's do everything. The backlog's and the stress
  runs' mark and sweep only, no level having departed since the last map load's.

**What it logs**: the original's lines (`Collecting garbage`, `Purging garbage`,
`Garbage: objects: ...; refs: ...`, the refs those followed, not the ones to code) with the
milliseconds it took, the resident memory before and after (on Windows the working set), what
it freed by kind and the references it made None by holder. With glibc a map load's gives the
freed memory back to the system (`malloc_trim`).

**What is kept**:

- **Roots** (`Engine::MarkRoots`, in `EngineGC.cpp`): the engine's subsystems, levels and
  objects; the net drivers' players, channels and package maps; the natives; every export of a
  save info. Any export of a package but code stays only while something reaches it, and is
  loaded from its file again when next asked for. A map's or a save's package is not a root:
  what its level reaches stays.
- **What an object holds**: its class, package, delay load and state frame, and the references
  its properties hold (`UStruct::RefProps`); a native class marks its own members in its `Mark`.
  An object reached only through its package keeps the package's file and tables, not its other
  objects.

**Code** (a `UField` in a package) is always kept:

- A collection looks over the objects made since the last one and moves the code among them to
  a permanent list (`GCAllocation::permanent`), which the marker never visits as a target.
- A reference code holds to code (its class, its chain of fields, the struct, class or enum a
  property names) is not handed over from code at all (`GCMarker::MarkCode`). A struct's
  properties, a state's functions and a bytecode's constants hand over only the entries that
  are not permanent (a field made at run time in no package, `Object`'s native properties).
- What code refers to beyond itself is walked each collection for a class, whose defaults
  scripts write (`IsGCMutableCode`).
- The rest of the code refers to what it referred to when it was loaded, so it is walked only
  when code was loaded or found since the last such walk (`GC::CodeChanged`, from
  `UField::Load`). The collectable objects and names it reached then are kept from a list until
  the next.

**Where objects are made**: each in the package of the level it belongs to, as the original's.

| Object | Its package |
|---|---|
| A spawned actor | its level's (the Entry level's own pawn in Entry's) |
| The flag base, and what travels with the player | the player's, held by the player and named by its class's count |
| The event manager | its `LevelInfo`'s |
| An object a script makes with `new` | its outer's, the calling object's when it names none (`new(Self)` on the player: its goals, notes and key infos) |
| One made with `new(None)` | the transient package |
| A conversation's camera and flag refs | package `DeusEx`, which outlives any level |
| An actor's ConListItems | the conversation list's, each named by its class's count and public, as the original's |

- An actor's old ConListItems are deleted as it binds again, as `CriticalDelete` deletes.
- A package played as a level is tagged so (`Package::IsLevel`).

**The object table** (`GC/ObjectTable.h`) is the original's, which `foreach AllObjects` walks
by slot, its end read again at each step:

- each object made takes the slot last freed, else a new one at the end (`UObject::AddObject`,
  Core.dll `0x10157830`);
- a collection frees its objects' slots in their order, as the original's `PurgeGarbage`
  deletes them (`0x101581f0`), so the next object made takes the highest;
- a destroyed window and an object `CriticalDelete` deletes give theirs up at once, as the
  original's deletion does, though the collection frees them;
- a class's defaults take none.

**A class's defaults** are its own property block, which scripts read and write as `default.`
values:

- The engine reads them through the class's defaults object (`UClass::GetDefaultObject`), made
  once, of the class's nearest native class, its block a view of the class's own: the
  original's default object, a static call's `Self` too.
- The class keeps it, and the walks over every object pass it over, as the original's object
  table holds none (`AllObjects`, `set`, `ResetConfig`, a lookup by name, a level's
  elimination). A save writes a reference to it as None.

**A texture** keeps its mips once (`UTexture`):

- The set it draws, `UsedMipmaps`, is moved from the package's uncompressed or compressed set
  as it loads, that set left empty. `Uncompressed()` and `Compressed()` give the package's two
  wherever they are held, a save writing them so.
- A DXT1 texture keeps its eight-bit set too, which a wet or ice texture's source is read from
  (`P8Mip`).
- Not copied: a copy holds every texture's drawn mips twice.

**A sound** is decoded when first played, for the audio device, whose mixer keeps a 16-bit
copy of its own (`GalaxySample`). The sound keeps its file's bytes, its length, channels, rate,
loop and lip-sync letters.

- **An MP3**, the game's speech, is handed over as its decoder and decoded on the mixer's
  thread as it plays, some 2,000 frames ahead of its voice and the 1,024 past it a speaker's lip
  sync reads (`GalaxyMixer::DecodeTo`, `MixVoice`), to the frames a whole decode gives. Not
  decoded whole as a line starts: that stops the Xbox 360's engine thread as the line begins.
- **Past 32 MB of MP3s' copies**, those played longest ago go
  (`OpenALAudioDevice::ReleaseOldSounds`), never one playing or played in the last frame, and
  the next play decodes it again. A WAV's copy stays until the sound is freed.
- **Its lip-sync shapes** decode the bytes again once, into a buffer let go after.

**Saving a level** writes what the level reaches (`PackageWriter`), never the rest of its
file: an export the collector freed is not loaded back to be saved. An object of a transient
class is not written either ([as the original's](NATIVES.md#saving-loading-and-travel)).

**What is let go**:

- **Elimination**: a reference to an object flagged `EliminateObject` is made None where the
  marker finds it (`GCMarker::Mark`), as the original's. One held where it may not be written
  (`MarkConst`: the subsystems, the net layer, what code names) keeps it, and the log says so.
  A collection flags every object of a level left behind (a package tagged as a level that is
  neither the current one nor Entry's) and, at a map load, the new level's actors that are not
  in its `Actors`, as the original's. `Object.CriticalDelete` flags the object it is given.
- **The weak holders** let go of the dying before anything is freed (`GC::IsDying`): the
  camera actor, the coronas and iterator actors, the lights the light system lists, the audio
  device's sound numbers and reverb zone, the open package files.
- **The sweep** tells each dying object first, all of them still allocated (`OnGCDestroy`).
  The properties with something to destruct are destructed (`UStruct::DestructProps`) and its
  package's export slot emptied, so a later reference loads it from its file again. A sound
  leaves the audio device, a decal its BSP nodes, a package closes its file, and a freed
  texture has the render device flushed (it caches textures by address) if anything was drawn
  since its last flush. Then each is freed.

**The names** go after the objects:

- A name the engine makes for an object (`NameString::Collectable`, through
  `Package::MakeUniqueObjectName`) is deleted when no live object holds it, its slot taken by
  the next name made.
- Each object marks its names as the collection reaches it (`GCObject::GCMarkNames`: its own
  name, its properties', its state frame's locals), the code as it is walked (above). An object
  made while the collection ran has them marked over every object after.
- A name looked up by its spelling is kept from then on, so no other holder can see its index
  taken.
- A cache keyed by name indexes keeps no collectable name (`FindScriptFunction`).

### Gameplay

What else Deus Ex needs is described by feature in [`NATIVES.md`](NATIVES.md). Where most of
its code is:

**The path search and reachability tests**:

- The script's `FindPathToward`, `FindPathTo` and the `pointReachable`, `actorReachable` and
  `Reachable` they ask are `Engine.dll`'s, walking its own moves (`UPawn_Path.cpp`,
  `UPawn_ReachDeusEx.cpp`).
- The script's `ActorReachable` of a navigation point is answered from the path network for a
  pawn at a node as its exec does, the moves' base and landing too.
- `RouteCache` stays empty, as the original never fills it
  ([moving](NATIVES.md#moving-wandering-and-tactical-movement)).
- `FindRandomDest` answers None and `FindBestInventoryPath` searches as the original's
  ([mods](NATIVES.md#mods)).

**The audio mixer**: `GalaxyMixer` (`DXEngine/Audio/GalaxyMixer.cpp`) mixes Deus Ex's sounds
as `Galaxy.dll` does (pan, fall-off, sliders, resampling, its reverb).

- **The output**: it streams them through one OpenAL source at `OutputRate`, its output
  limiter off. In a build with `DXE_AUDIO_SDL3` (where there is no OpenAL) it streams through
  an SDL3 audio stream fed the same blocks, the same number ahead, SDL following a new default
  device itself and no microphone there for `RECORDSOUND`.
- **The music**: the thread that mixes them renders the song at that rate and adds it, the
  music saturated at 16 bits at its gain and the sum saturated, as Galaxy adds them, before any
  volume of the system's.
- **A song that fails** as it plays stops and the game goes on, the main thread logging why
  (`Music: the song stopped:`). One that fails to load plays none, logged
  (`glxLoadMusic(&Mem, GLX_LOADFROMMEMORY ) failed:`). A section past a song's last order is
  refused, logged as Galaxy logs it.
- **With no output that starts**, a device that plays nothing takes OpenAL's place
  (`Audio initialization failed.`).
- **An output OpenAL Soft finds gone during play** (`ALC_CONNECTED`) is logged
  (`Audio: the output device is gone`), the mix going on at the clock's pace unheard, and the
  default device is opened again each second until one opens
  (`Audio: the output opened again on`).
- **On Windows a new default output is followed**: OpenAL Soft tells of the change
  (`ALC_SOFT_system_events`), and a quarter second after the last such word the output is
  opened on the new default and started as at the start
  (`Audio: the output follows the system's default device`), unless it is the device already
  played on or will not open.

**The song player**: a song is played by libopenmpt (`Thirdparty/openmpt`), with changes of
DXEngine's own to it:

- its mixer given Galaxy's pan law and mono mix (`render.panning.galaxy`);
- its player given Galaxy's entry into order 0, its 8xx's pans and surrounds, its vibrato,
  retrigger and note cut, and its section change, the section starting as the playing row ends
  and the order count the order before it until then (`play.galaxy`);
- its resampler's tables, which it makes at its first song and copies to each after, made on a
  thread of their own from the engine's start (`AudioSource::PrepareSongs`);
- its windowed FIR's table made again only for a cutoff or a type of its own, not at each
  song's interpolation (bugs.md ENG.64).

**The ini's sections**:

- DXEngine's audio device adds `SpeechVolume` and `DopplerSpeed` to its ini section, and keeps
  Deus Ex's channel count under Galaxy's name, `EffectsChannels` ([sound](NATIVES.md#sound)).
- DXEngine's render device keeps `DetailTextures` beside Surreal Engine's keys. On a first run
  (no `DXE-DeusEx.ini`, or an `--ini` without the engine's sections) it takes them from the
  section of the device the game's ini names (`GameRenderDevice`)
  ([the menus' settings](NATIVES.md#the-menus-settings)).
- The software device in the original's `WindowedRenderDevice`'s place, with `-nohard` or for
  a GPU device that did not start, takes them from that class's section, where its `SET` saves
  them ([the software device](NATIVES.md#the-software-device)).

**Who hears a sound** an actor plays, a remote player through its client, is
`UActor::HearSound` and `CheckHearSound` (`UActor.cpp`), from Deus Ex's `PlaySound`,
`PlayOwnedSound` and `DemoPlaySound` natives (`NActor.cpp`).

**The network driver**: `DXEngine/Network/` is DXEngine's own.

- It is the original's protocol over UDP (`NetDriver`, channels, the package map, replication
  by the original's lists), with a client that joins the original's servers, a listen and a
  dedicated server, downloads, server travel, and the demo driver (`NetDemo.cpp`), which writes
  and plays the original's `.dem` files.
- `IpDrv`'s `InternetLink`, `TcpLink` and `UdpLink` are the original's
  ([multiplayer](NATIVES.md#multiplayer)).

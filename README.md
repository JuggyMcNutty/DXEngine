# DXEngine for the Xbox 360

Deus Ex's engine on the Xbox 360: the branch `xbox360` of
[DXEngine](https://github.com/JuggyMcNutty/DXEngine), a hard fork of
[Surreal Engine](https://github.com/dpjudas/SurrealEngine), with the console's own code.

It is a title of its own, `DXEngine.xex`, for an RGH or JTAG console on its retail kernel,
cross-built from a PC by the toolchain of [xsdk](https://github.com/xenosworks/xsdk). It draws
with Vulkan at 720p, on [vulkan4xenon](https://github.com/xenosworks/vulkan4xenon).

<p align="center">
  <img src="docs/screenshots/xbox360-liberty-island.jpg" width="100%"
       alt="Liberty Island at night on the console: the statue and the city across the water,
            from the pier, the HUD on">
</p>

**You need your own copy of Deus Ex, version 1112fm.** A 1112fm copy whose `DeusEx.exe` another
launcher or a patch replaced plays too, with a warning. None of the game's files are included.
DXEngine is part of [Port Ex Machina](https://github.com/JuggyMcNutty/port-ex-machina). Made
with AI assistance.

**Status**: the intro and Liberty Island play on the TV, a new game from the game's menu within
the title's memory by scripted runs. Its frame rate, what is verified against the desktop and
what is not:
[the port](https://github.com/JuggyMcNutty/dxlauncher/blob/xbox360/ports/xbox360/README.md#status).
[Where to report a bug](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/README.md#reporting-bugs).

## Features

- **Deus Ex as the original plays it**, the desktop's engine: the game's own scripts, its
  conversations, AI, saving, loading, travel and multiplayer. Where it differs from the
  original: [`docs/NATIVES.md`](docs/NATIVES.md).
- **A title of its own**, started from the dashboard or by
  [DXLauncher's title](https://github.com/JuggyMcNutty/dxlauncher/blob/xbox360/README.md),
  which hands it the game and takes it back as the game ends, with how it ended.
- **The Vulkan device on the console's GPU**, at 1280x720, the scene at ten bits a channel as
  the desktop's; or the software device, on the CPU.
- **The console's six hardware threads**: the Vulkan device on a thread of its own, the meshes
  and some of the passes over the actors on workers, the engine's thread with a core to itself;
  each giving the picture the desktop's engine gives.
- **The pad**, through SDL3, in DXController's mode when the game has it; XAM's keyboard, the
  console's own, for a save's name, and for a login or a new game's name where DXController's
  own keyboard does not take them.
- **The sound** through SDL3.
- **Saves that cross**: a save made on the console loads on a PC, and a PC's on the console.
- **A dedicated server**, with a screen of its own on the TV: the map, the console's address,
  the players and the log's last lines.
- **A log that survives a hang**: each line sent over UDP to the PC that `net_log.txt` beside
  the title names, as it is written.

## Screenshots

<table>
  <tr>
    <td width="50%"><img src="docs/screenshots/xbox360-new-game.jpg" width="100%"
        alt="Start New Game over Liberty Island's pier: JC Denton's skills, the pad's
             hints beneath"></td>
    <td width="50%"><img src="docs/screenshots/xbox360-conversation.jpg" width="100%"
        alt="A conversation: a man in sunglasses, the choices of weapon below"></td>
  </tr>
  <tr>
    <td align="center">A new game, the pad in DXController's mode</td>
    <td align="center">A conversation and its choices</td>
  </tr>
</table>

Each is the engine's own shot on the console, at 1280x720 on the Vulkan device, from a scripted
run (the port's `tools/consolecap.sh`).

## Download

To play, take
[`DX-xbox360.zip`](https://github.com/JuggyMcNutty/port-ex-machina/releases/latest/download/DX-xbox360.zip),
DXLauncher and the engine together, and install it as
[its README](https://github.com/JuggyMcNutty/dxlauncher/blob/xbox360/README.md#download)
says.

The engine alone, `DXEngine-xbox360.zip`, is in
[this repository's releases](https://github.com/JuggyMcNutty/DXEngine/releases), tagged
`xbox360-<date>-<sha8>`:

1. copy its `DXEngine` folder to the console, as `Hdd:\Apps\DXEngine`;
2. make a `Game` folder in it and put the game there;
3. start `DXEngine.xex` from the dashboard.

GitHub's CI builds it on a pull request into this branch and when Port Ex Machina's pins take a
commit of it
([CI](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/docs/DEVELOPMENT.md#ci)).

## Building and running

Port Ex Machina fetches this branch beside the engine's `main`, as `DXEngine-xbox360/`, then
builds, sends and runs it
([its quick start](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/README.md#quick-start)):

```sh
scripts/dx.sh deps   xbox360          # xsdk, its toolchain, SDL-xenon and vulkan4xenon
scripts/dx.sh build  xbox360          # DXEngine.xex, and DXLauncher.xex
scripts/dx.sh deploy xbox360 --game   # build, stage, send over xbdm, and the game once
scripts/dx.sh run    xbox360          # start the engine there, its log here
```

The build is CMake's with the port's initial cache,
[`ports/xbox360/engine.cmake`](https://github.com/JuggyMcNutty/dxlauncher/blob/xbox360/ports/xbox360/engine.cmake)
on DXLauncher's `xbox360` branch: xsdk's toolchain file, SDL3 alone (SDL-xenon), the sound
through it (`DXE_AUDIO_SDL3`), no X11, Wayland or SDL2. It leaves three files side by side:

| File | What it is |
|---|---|
| `DXEngine.xex` | the title, packed by xsdk's `elf2xex` under a title ID of its own |
| `DXEngine.pk3` | its resources |
| `DXEngine.version` | what `--version` prints |

What it needs, how the console is reached over xbdm and the scripted runs on it:
[the port](https://github.com/JuggyMcNutty/dxlauncher/blob/xbox360/ports/xbox360/README.md#build-and-run).

A title starts with no command line. The engine takes its words from the title that started
it, else from `DXEngine.args` beside it, one a line, as the desktop's command line
([running it](docs/ENGINE.md#running-it)):

- the engine alone ships a `DXEngine.args` with `--no-launcher` and the game's folder,
  `game:\Game`;
- `--server` and `--url=<map>` there make it a dedicated server;
- a word `--env=NAME=VALUE`, the console's alone, sets a variable of the environment, for the
  development switches ([the Xbox 360](docs/ENGINE.md#the-xbox-360)).

## The branch

`xbox360` holds the console's code alone and merges `main` at each pin of it; a change that
serves every port goes on `main` first
([an engine branch](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/docs/PORTING.md#an-engine-branch)).
Its code:

- `DXEngine/Xbox360/`: the device's thread, XAM's keyboard, the server's screen, the start's
  screen and the Vulkan device's trace;
- the build's `XSDK` arm in `CMakeLists.txt` (`-mstrict-align`, the title packed) and
  `cmake/xbox360_version.cmake`;
- the console's parts elsewhere, each under `__XSDK__`: the engine's thread and the hand-back
  (`MainGame.cpp`), the log written from a thread of its own, the Vulkan device's formats,
  shaders and buffers for vulkan4xenon, the light maps' 8-bit pages, the sockets' limits.

A change for speed that gives other results than the original's goes on
`experimental-performance`, branched from this one, never offered.

## Documentation

| Doc | Read it for |
|---|---|
| [`docs/ENGINE.md`](docs/ENGINE.md) | how the engine is kept, run and profiled; [the Xbox 360's code](docs/ENGINE.md#the-xbox-360) among the devices |
| [`docs/NATIVES.md`](docs/NATIVES.md) | where it differs from the original, feature by feature |
| [`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md) | working on it: scripted runs of both engines, debugging a crash, proving a change |
| [`docs/PackageFormat.md`](docs/PackageFormat.md) | the package files' format, as the engine reads and writes them |
| [the port's README](https://github.com/JuggyMcNutty/dxlauncher/blob/xbox360/ports/xbox360/README.md) | the console: building and sending, what is verified, its performance, its gotchas |
| [DXEngine's `main`](https://github.com/JuggyMcNutty/DXEngine/blob/main/README.md) | the engine on Linux and Windows |

## DXEngine and Surreal Engine

DXEngine began as Surreal Engine, by Magnus Norddahl, Lupert Everett and its contributors. It
is a hard fork: not in Surreal Engine's fork network, nothing is merged from it or sent to it,
the two different at the core ([how it is kept](docs/ENGINE.md#how-it-is-kept)). It plays Deus Ex
alone; other Unreal Engine 1 games do not start.

## License

zlib, as Surreal Engine is: DXEngine's licence, Surreal Engine's and those of the third-party
code it carries are in [`LICENSE.md`](LICENSE.md). The title links in xsdk, vulkan4xenon,
SDL-xenon and newlib, whose notices ship in its `licenses/`. Deus Ex belongs to its owners; this
project is not affiliated with or endorsed by them. Xbox and Xbox 360 are trademarks of
Microsoft; this project is not affiliated with or endorsed by it.

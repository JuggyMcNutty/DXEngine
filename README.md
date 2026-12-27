# DXEngine

Deus Ex's engine for modern systems: a hard fork of
[Surreal Engine](https://github.com/dpjudas/SurrealEngine), the open-source reimplementation of
Unreal Engine 1, made to play Deus Ex as the original does, on Linux and Windows, from the
desktop to a handheld, on Android, and on the Xbox 360.

<p align="center">
  <img src="docs/screenshots/liberty-island.jpg" width="100%"
       alt="Liberty Island at night: the statue and the city across the water, from the pier">
</p>

**You need your own copy of Deus Ex, version 1112fm.** A 1112fm copy whose `DeusEx.exe` another
launcher or a patch replaced plays too, with a warning. None of the game's files are included.
Made with AI assistance.

## Features

- **Deus Ex as the original plays it.** The game's own scripts run on the engine: its
  conversations and cinematics, its characters' AI, saving, loading and travel between maps,
  multiplayer. Each feature is checked against the original by scripted runs of both engines,
  and [`docs/NATIVES.md`](docs/NATIVES.md) says what differs.
- **Modern renderers.** Vulkan by default, OpenGL, and OpenGL ES 3.1 for handhelds, with
  multisampling and a render scale for slower GPUs; on the CPU alone, on every core, where the GPU
  has no driver.
- **Gamepads.** Through SDL3 or SDL2: mapped to the game's own joystick bindings in `User.ini`,
  its menus included, or read as dsgls's DXController mod takes a pad
  ([the mode](docs/ENGINE.md#the-pads-dxcontroller-mode)).
- **Linux and Windows.** Linux on x86_64 and aarch64, glibc 2.28 or newer, so any current
  distribution; Windows 10 (1903) or newer on x86_64.
- **From the desktop to the handheld.** The game plays on a PC and, through one PortMaster
  package for its aarch64 handhelds, on the TrimUI Smart Pro, with a PowerVR GPU, and the R36H,
  with a Mali.
- **Android.** An arm64 device of Android 11 or newer plays it: a handheld with its pad, or a
  phone by an on-screen pad. The app's own code is the branch
  [`android`](https://github.com/JuggyMcNutty/DXEngine/tree/android/DXEngine/Android)
  ([running on our devices](https://github.com/JuggyMcNutty/DXEngine/blob/android/docs/ENGINE.md#running-on-our-devices)).
- **The Xbox 360.** An RGH or JTAG console plays it at 720p on Vulkan. The console's own code is
  the branch
  [`xbox360`](https://github.com/JuggyMcNutty/DXEngine/tree/xbox360/DXEngine/Xbox360).
  Each of the two branches merges `main` ([a port's branch](docs/ENGINE.md#how-it-is-kept)).
- **Made for a launcher.**
  [DXLauncher](https://github.com/JuggyMcNutty/dxlauncher/blob/linux-x86_64/README.md)
  keeps the player's settings and saves in profiles and starts the engine; the engine runs on
  its own too, or as a dedicated server.

## Screenshots

<table>
  <tr>
    <td width="50%"><img src="docs/screenshots/tonnochi-road.jpg" width="100%"
        alt="Hong Kong's Tonnochi Road at night under neon signs, the game's HUD on screen"></td>
    <td width="50%"><img src="docs/screenshots/intro.jpg" width="100%"
        alt="The intro: two men talk in a red-walled room, a subtitle beneath them"></td>
  </tr>
  <tr>
    <td align="center">Hong Kong's Tonnochi Road, the HUD on</td>
    <td align="center">The intro's cinematic</td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/screenshots/conversation.jpg" width="100%"
        alt="A conversation in Paris: two men face each other, the choices below"></td>
    <td width="50%"><img src="docs/screenshots/market.jpg" width="100%"
        alt="Hong Kong's market: cloth banners under a green roof, a sign to Canal Road"></td>
  </tr>
  <tr>
    <td align="center">A conversation and its choices</td>
    <td align="center">Hong Kong's market</td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/screenshots/helibase.jpg" width="100%"
        alt="A helicopter on its pad in a hangar lit red and white"></td>
    <td width="50%"><img src="docs/screenshots/ocean-lab.jpg" width="100%"
        alt="A yellow mini-submarine in a flooded bay under a steel roof"></td>
  </tr>
  <tr>
    <td align="center">The MJ12 helibase</td>
    <td align="center">The Ocean Lab's submarine bay</td>
  </tr>
</table>

Each is the engine's own shot of the game, on Vulkan with 4× multisampling.

## Download

To play, take your platform's app from
[Port Ex Machina's releases](https://github.com/JuggyMcNutty/port-ex-machina/releases):
DXLauncher and the engine together.

This repository's [releases](https://github.com/JuggyMcNutty/DXEngine/releases) have the engine
alone:

- for Linux, Windows and the Xbox 360;
- not for Android or PortMaster's handhelds, whose engines ship only in their apps
  (`DX-android.apk`, `DX-portmaster.zip`).

GitHub's CI builds both kinds of release, on a pull request here and when Port Ex Machina's pins
take a commit
([CI](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/docs/DEVELOPMENT.md#ci)).

## Building and running

Where each build is made and run:

| Build | Made | Run |
|---|---|---|
| Linux | on Linux | tested on Linux |
| Windows | cross-built by llvm-mingw | tested under Proton's wine |
| Android | cross-built by the NDK, from the `android` branch | on the device |
| The Xbox 360 | cross-built by xsdk's toolchain, from the `xbox360` branch | on the console |

### The easy way: Port Ex Machina

[Port Ex Machina](https://github.com/JuggyMcNutty/port-ex-machina) fetches the engine, builds it
with the launcher for each of its ports, and stages, runs or deploys the result: follow
[its quick start](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/README.md#quick-start).

### Building it on its own

You need:

- a C++20 compiler (GCC 10 or later), CMake 3.15 or later and pkg-config;
- the development files of OpenAL, SDL3 or SDL2, and X11 (with Xi and Xext); with
  `-DDXE_BUNDLE_OPENAL=ON`, PipeWire's, PulseAudio's and ALSA's in OpenAL's place: OpenAL Soft
  is then built from `Thirdparty/openal-soft` and put beside the engine as `libopenal.so.1`,
  as linux-x86_64 and linux-aarch64 ship it;
- optionally Wayland's (waylandpp, xkbcommon), EGL, dbus, GLib and fontconfig, used when found.

On Arch these are among the packages
[Port Ex Machina's dependencies](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/docs/DEVELOPMENT.md#dependencies)
list. Then:

```sh
git clone https://github.com/JuggyMcNutty/DXEngine.git
cd DXEngine
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target DXEngine -j"$(nproc)"
```

The build leaves two files in `build/` that go together:

- `DXEngine`, the engine;
- `DXEngine.pk3`, its resources (the UI's fonts among them), found beside the executable.

Its SDL window is SDL3's when SDL3 is found, else SDL2's. Either has the engine's gamepad
support, which its X11 and Wayland windows lack, and is the window when `DXE_DISPLAY_BACKEND`
names it ([the gamepad](docs/ENGINE.md#running-on-our-devices)).

### Running it

Give it the game's folder, or start it from the game's `System` folder:

```sh
build/DXEngine /path/to/deusex
```

Which device draws ([in full](docs/ENGINE.md#which-device-draws)):

1. Vulkan, unless its settings name another device or the game's ini names `SoftDrv`.
2. OpenGL, or OpenGL ES on an ARM device, where Vulkan does not start.
3. The software device, on the CPU, where no GPU device starts.

Where to go next:

- [Running it](docs/ENGINE.md#running-it): the rest of the command line -- the log on
  stderr, a map to start on, a dedicated server, the inis.
- [Settings and environment](docs/ENGINE.md#settings-and-environment): the settings file
  and the variables the engine reads, the window backend a pad needs among them.

### For advanced users

The build's own switches:

| Switch | Default | What it does |
|---|---|---|
| `ENABLE_SDL2` | `ON`; on Windows `OFF` | The SDL2 window backend, built when SDL3's is not. |
| `ENABLE_SDL3` | `ON`; on Windows `OFF` | The SDL3 backend: when SDL3 is found, it is built in place of SDL2's. |
| `ENABLE_X11`, `ENABLE_WAYLAND` | `ON` | The desktop's window backends; off for a device with neither. |
| `DXE_SDL2_BORDERLESS_FULLSCREEN` | `OFF` | SDL2's fullscreen as a borderless window, for a vendor SDL2 that deadlocks in `SDL_SetWindowFullscreen`. |
| `DXE_BUNDLE_OPENAL` | `OFF` | OpenAL Soft built from `Thirdparty/openal-soft` and shipped beside the engine (above). A Windows build does so whatever the switch. |
| `DXE_AUDIO_SDL3` | `OFF` | The sound out through SDL3's audio, not OpenAL Soft: for a build with no OpenAL, as Android's and the Xbox 360's. |
| `ZIPDIR_EXECUTABLE` | unset | A host-built `zipdir` to pack `DXEngine.pk3` with when cross-compiling. |

- **A port's build** is an initial cache (`cmake -C`), `ports/<id>/engine.cmake` on the port's
  launcher branch: the desktop's toolchain and switches
  ([linux-x86_64's](https://github.com/JuggyMcNutty/dxlauncher/blob/linux-x86_64/ports/linux-x86_64/engine.cmake)),
  or a cross build's
  ([portmaster's](https://github.com/JuggyMcNutty/dxlauncher/blob/portmaster/ports/portmaster/engine.cmake)).
  Port Ex Machina's `scripts/engine.sh build <port>` builds with it
  ([a port's files](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/docs/PORTING.md#what-a-port-is)).
- **Debugging**: a build with symbols, or with AddressSanitizer
  ([crashes](docs/DEVELOPMENT.md#crashes)).
- **Profiling and validation**: [measuring it](docs/ENGINE.md#measuring-it).
- **Kept, but neither built nor tested here**: MSVC's own, the natvis and the crash reporter's
  Windows part ([Windows](docs/ENGINE.md#running-on-our-devices)).
- **The D3D11 device** is built for Windows alone, drawing in its SDL3 or Win32 window, and
  offered by no launcher.
- **The software device** (`Settings.json`'s `"Type": "Software"`) is built on every platform,
  drawing on the CPU into its window's bitmap on every core: DXLauncher's Software renderer, and
  the device that draws where no GPU device starts
  ([the software device](docs/ENGINE.md#the-software-device)).

## Status

The engine plays the game, which is played through end to end by hand, one playthrough;
[`docs/NATIVES.md`](docs/NATIVES.md) lists where it differs from the original. Where each
platform stands:
[the ports](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/README.md#engine-ports).
A bug in the game goes to
[this repository's issues](https://github.com/JuggyMcNutty/DXEngine/issues)
([what to say](https://github.com/JuggyMcNutty/port-ex-machina/blob/main/README.md#reporting-bugs)).

## Documentation

| Doc | Read it for |
|---|---|
| [`docs/ENGINE.md`](docs/ENGINE.md) | how the engine is kept, run and profiled, and [what it changes from Surreal Engine](docs/ENGINE.md#what-it-changes-from-surreal-engine) |
| [`docs/NATIVES.md`](docs/NATIVES.md) | where it differs from the original, feature by feature |
| [`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md) | working on it: scripted runs of both engines, debugging a crash, proving a change |
| [`docs/PackageFormat.md`](docs/PackageFormat.md) | the package files' format, as the engine reads and writes them |

## DXEngine and Surreal Engine

DXEngine began as Surreal Engine, by Magnus Norddahl, Lupert Everett and its contributors. It
is a hard fork: not in Surreal Engine's fork network, nothing is merged from it or sent to it,
the two different at the core ([how it is kept](docs/ENGINE.md#how-it-is-kept)). It plays Deus Ex
alone; other Unreal Engine 1 games do not start.

## License

zlib, as Surreal Engine is: DXEngine's licence, Surreal Engine's and those of the third-party
code it carries are in [`LICENSE.md`](LICENSE.md). Deus Ex belongs to its owners; this project is
not affiliated with or endorsed by them.

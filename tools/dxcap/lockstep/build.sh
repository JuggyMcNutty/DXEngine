#!/usr/bin/env bash
# lockstep.dll and lockrun.exe, the original's side of the harness's lockstep
# (docs/DEVELOPMENT.md), built into build/dxcap/lockstep by llvm-mingw, the
# Windows port's toolchain.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
R="${DX_ROOT:-$(cd "$HERE/../../../.." && pwd)}"
CC="$(ls -d "$R"/deps/toolchains/llvm-mingw-*/bin/i686-w64-mingw32-clang | tail -1)"
mkdir -p "$R/build/dxcap/lockstep"
"$CC" -O1 -Wall -shared -static -o "$R/build/dxcap/lockstep/lockstep.dll" "$HERE/lockstep.c"
"$CC" -O1 -Wall -static -o "$R/build/dxcap/lockstep/lockrun.exe" "$HERE/lockrun.c"
echo "built: $R/build/dxcap/lockstep"

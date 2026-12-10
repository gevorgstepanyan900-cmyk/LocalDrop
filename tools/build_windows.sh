#!/usr/bin/env bash
# Builds LocalDrop.exe (32-bit, Windows 7 ... 11) and the installer on Linux / WSL with MinGW-w64 and NSIS.
#   sudo apt install g++-mingw-w64-i686 mingw-w64 nsis cmake
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION="$(cat "$ROOT/VERSION")"
cmake -S "$ROOT/windows" -B "$ROOT/build/win32" -DCMAKE_TOOLCHAIN_FILE="$ROOT/windows/cmake/mingw-i686.cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build "$ROOT/build/win32" --target LocalDrop -j"$(nproc)"
(cd "$ROOT/windows/installer" && makensis -V2 -DVERSION="$VERSION" -DEXE_PATH="$ROOT/build/win32/LocalDrop.exe" localdrop.nsi)
mkdir -p "$ROOT/dist"
cp "$ROOT/windows/installer/LocalDrop-Setup-$VERSION.exe" "$ROOT/dist/"
cp "$ROOT/build/win32/LocalDrop.exe" "$ROOT/dist/LocalDrop-portable.exe"
echo "Ready: $ROOT/dist/"

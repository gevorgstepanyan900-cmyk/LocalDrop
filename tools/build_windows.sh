#!/usr/bin/env bash
# Builds LocalDeskHost.exe (32-bit, Windows 7 ... 11) and the installer on Linux / WSL with MinGW-w64, CMake and NSIS.
#   sudo apt install g++-mingw-w64-i686 mingw-w64 nsis cmake
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION="$(cat "$ROOT/VERSION")"
cmake -S "$ROOT/host" -B "$ROOT/build/win32" -DCMAKE_TOOLCHAIN_FILE="$ROOT/host/cmake/mingw-i686.cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build "$ROOT/build/win32" --target LocalDeskHost -j"$(nproc)"
# the second-screen helper, 32-bit and 64-bit (a 64-bit Windows only installs drivers from 64-bit programs)
for A in i686:LocalDeskDisplay.exe x86_64:LocalDeskDisplay64.exe; do
  "${A%%:*}-w64-mingw32-g++-posix" -std=c++17 -Os -Wall -Wextra -D_WIN32_WINNT=0x0601 -DUNICODE -D_UNICODE -static -municode -mwindows -s \
    "$ROOT/host/display/display_helper.cpp" -o "$ROOT/build/win32/${A##*:}" -lsetupapi -lnewdev -lshell32
done
(cd "$ROOT/host/installer" && makensis -V2 -DVERSION="$VERSION" -DEXE_PATH="$ROOT/build/win32/LocalDeskHost.exe" -DBUILD_DIR="$ROOT/build/win32" localdesk.nsi)
mkdir -p "$ROOT/dist"
mv "$ROOT/host/installer/LocalDesk-Host-Setup-$VERSION.exe" "$ROOT/dist/"
cp "$ROOT/build/win32/LocalDeskHost.exe" "$ROOT/dist/LocalDeskHost-portable.exe"
echo "Ready: $ROOT/dist/"

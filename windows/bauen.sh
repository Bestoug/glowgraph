#!/bin/sh
# Baut Glowgraph.exe für Windows (x64) mit mingw-w64, alles statisch: eine Datei, keine Laufzeit nötig.
# Aufruf: ./bauen.sh [ziel-ordner]   → <ziel-ordner>/Glowgraph.exe (Standard: ../build)
set -e
cd "$(dirname "$0")"
AUS="${1:-../build}"; mkdir -p "$AUS"
x86_64-w64-mingw32-windres glowgraph.rc -O coff -o "$AUS/glowgraph.res"
x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -municode -mwindows -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 \
  -Wall -Wno-unknown-pragmas -Wno-missing-braces \
  app.cpp vault.cpp laterne.cpp menue.cpp "$AUS/glowgraph.res" -o "$AUS/Glowgraph.exe" \
  -static -static-libgcc -static-libstdc++ -s \
  -ld3d11 -ld2d1 -ldwrite -ldxgi -ld3dcompiler -ldwmapi -lshcore -lwtsapi32 -lpsapi -lshlwapi -lole32 -luuid -lwindowscodecs -lruntimeobject -lcomctl32 -lshell32 -luser32 -lgdi32 -ladvapi32
ls -la "$AUS/Glowgraph.exe"

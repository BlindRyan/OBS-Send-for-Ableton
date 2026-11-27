#!/bin/sh
# Cross-compiles the "Ableton Send" OBS Studio plugin for Windows x64 with MinGW-w64.
# Built against OBS 30.0 headers so it loads in OBS 30 and every newer version.
set -e
OBS=${OBS_SRC:-$HOME/deps/obs}
OUT=${OUT:-dist/obs}
mkdir -p build/obsobj "$OUT/ableton-send/bin/64bit"
x86_64-w64-mingw32-dlltool -d obs/obs.def -l build/obsobj/libobs_import.a
x86_64-w64-mingw32-gcc-posix -O2 -std=gnu11 -Wall -I"$OBS/libobs" -c obs/ableton-send.c -o build/obsobj/ableton-send.o
x86_64-w64-mingw32-gcc-posix -shared -o "$OUT/ableton-send/bin/64bit/ableton-send.dll" build/obsobj/ableton-send.o obs/ableton-send.def \
  build/obsobj/libobs_import.a -lwinmm -static-libgcc -s
echo "built: $OUT/ableton-send/bin/64bit/ableton-send.dll"

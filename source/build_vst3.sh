#!/bin/sh
# Cross-compiles OBS Send.vst3 for Windows x64 with MinGW-w64.
set -e
SDK=${VST3_SDK:-$HOME/deps/vst3sdk}
OUT=${OUT:-dist/vst3}
OBJ=build/vst3obj
mkdir -p "$OBJ" "$OUT/OBS Send.vst3/Contents/x86_64-win"
CXX=x86_64-w64-mingw32-g++-posix
FLAGS="-O2 -std=c++17 -DNDEBUG=1 -DRELEASE=1 -DUNICODE -D_UNICODE -I$SDK -Wno-multichar"
SRCS="
$SDK/base/source/baseiids.cpp
$SDK/base/source/fbuffer.cpp
$SDK/base/source/fdebug.cpp
$SDK/base/source/fobject.cpp
$SDK/base/source/fstreamer.cpp
$SDK/base/source/fstring.cpp
$SDK/base/source/updatehandler.cpp
$SDK/base/thread/source/flock.cpp
$SDK/pluginterfaces/base/coreiids.cpp
$SDK/pluginterfaces/base/funknown.cpp
$SDK/pluginterfaces/base/ustring.cpp
$SDK/public.sdk/source/common/commoniids.cpp
$SDK/public.sdk/source/common/pluginview.cpp
$SDK/public.sdk/source/main/pluginfactory.cpp
$SDK/public.sdk/source/main/dllmain.cpp
$SDK/public.sdk/source/main/moduleinit.cpp
$SDK/public.sdk/source/vst/vstinitiids.cpp
$SDK/public.sdk/source/vst/vstbus.cpp
$SDK/public.sdk/source/vst/vstparameters.cpp
$SDK/public.sdk/source/vst/vstcomponentbase.cpp
$SDK/public.sdk/source/vst/vstsinglecomponenteffect.cpp
vst3/obssend.cpp
"
OBJS=""
for f in $SRCS; do
  o="$OBJ/$(basename "$f" .cpp).o"
  $CXX $FLAGS -c "$f" -o "$o"
  OBJS="$OBJS $o"
done
$CXX -shared -o "$OUT/OBS Send.vst3/Contents/x86_64-win/OBS Send.vst3" $OBJS vst3/obssend.def \
  -static -static-libgcc -static-libstdc++ -lole32 -luuid -s
echo "built: $OUT/OBS Send.vst3"

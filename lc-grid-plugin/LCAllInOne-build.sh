#!/bin/sh
set -eu
ROOT="$HOME/workspace/LCFloatingMenu-Custom"
GRID="$HOME/workspace/lc-grid-plugin"
SDK="$HOME/workspace/ios-sdks/iPhoneOS16.5.sdk"
OBJ=/tmp/fused-obj2
rm -rf "$OBJ"; mkdir -p "$OBJ"
FILES="
LCOrbit/Core/LCOrbitCore.m
LCOrbit/Core/LCOrbitHost.m
LCOrbit/Core/LCOrbitGuestUIKitDiagnostics.m
LCOrbit/Core/LCOrbitGuestService.m
LCOrbit/Core/LCOrbitMultitask.m
LCOrbit/Core/LCOrbitMultitaskUI.m
LCOrbit/Core/LCOrbitTaskSwitcher.m
LCOrbit/Core/LCOrbitOverlayManager.m
LCOrbit/Core/LCOrbitStorage.m
LCOrbit/Core/LCOrbitKeepAlive.m
LCFloatingMenu/LCFloatingMenu.m
"
OBJS=""
for f in $FILES; do
  o="$OBJ/$(basename "$f" .m).o"
  clang-23 -target arm64-apple-ios16.0 -isysroot "$SDK" -fobjc-arc -Os -ffunction-sections -fdata-sections -Wno-deprecated-declarations -c "$ROOT/$f" -o "$o"
  OBJS="$OBJS $o"
done
# Grid exactly as proven LCGridAll: iOS 15 target, App module keeps
# its own memcpy/memset/memmove, source module renamed. LC_FUSED
# only switches App-grid constructor to async install.
clang-23 -target arm64-apple-ios15.0 -Os -ffunction-sections -fdata-sections -fno-stack-protector -DLC_FUSED=1 \
  -c "$GRID/LCSimpleGrid-v11.18.1.c" -o "$OBJ/LCSimpleGrid.o"
clang-23 -target arm64-apple-ios15.0 -Os -ffunction-sections -fdata-sections -fno-stack-protector \
  -Dmemcpy=lcsg_memcpy -Dmemset=lcsg_memset -Dmemmove=lcsg_memmove \
  -c "$GRID/LCSourcesGrid.c" -o "$OBJ/LCSourcesGrid.o"
ld64.lld-23 -dead_strip -dylib -arch arm64 -platform_version ios 16.0 16.5 \
  -syslibroot "$SDK" \
  -install_name '@rpath/LCAllInOne.dylib' \
  -rpath '@executable_path/../../Tweaks' -rpath '@loader_path' \
  $OBJS "$OBJ/LCSimpleGrid.o" "$OBJ/LCSourcesGrid.o" \
  -framework Foundation -framework UIKit -framework QuartzCore -framework CoreGraphics \
  -framework Security -framework AVFoundation -framework AVFAudio -framework AudioToolbox \
  -lobjc -lSystem \
  -o /tmp/LCAllInOne-new.dylib
ls -l /tmp/LCAllInOne-new.dylib
file /tmp/LCAllInOne-new.dylib
llvm-strip-23 /tmp/LCAllInOne-new.dylib
cp /tmp/LCAllInOne-new.dylib "$GRID/LCAllInOne.dylib"
ls -l "$GRID/LCAllInOne.dylib"

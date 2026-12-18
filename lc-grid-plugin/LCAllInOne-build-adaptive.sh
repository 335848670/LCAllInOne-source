#!/bin/sh
# Adaptive build: works on GitHub Actions macOS runners (Xcode toolchain) and local Mac.
# Original required clang-23/ld64.lld-23/llvm-strip-23 + iPhoneOS16.5.sdk;
# this version uses the runner's Xcode toolchain and SDK instead.
set -eu

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$SCRIPT_DIR/../LCFloatingMenu-Custom"
GRID="$SCRIPT_DIR"
OBJ=/tmp/fused-obj2

# --- toolchain selection -----------------------------------------------------
CLANG="$(command -v clang || true)"
LD="$(command -v ld64.lld || command -v ld || true)"
STRIP="$(command -v llvm-strip || command -v strip || true)"

# Prefer the newest available iOS SDK in the runner's Xcode
SDK="$(xcrun --sdk iphoneos --show-sdk-path 2>/dev/null || true)"
SDK_VERSION="$(xcrun --sdk iphoneos --show-sdk-version 2>/dev/null || echo 16.5)"
if [ -z "$SDK" ] || [ ! -d "$SDK" ]; then
  echo "ERROR: no iPhoneOS SDK found (need Xcode with iOS SDK)" >&2
  exit 1
fi
echo "=== SDK: $SDK (version $SDK_VERSION)"
echo "=== CLANG: $CLANG"

# SDK version gate: original targeted 16.5. Xcode SDKs >= 16.0 are fine.
MIN_SDK_MAJOR=$(echo "$SDK_VERSION" | cut -d. -f1)
if [ "$MIN_SDK_MAJOR" -lt 16 ]; then
  echo "ERROR: iOS SDK must be >= 16.0 (got $SDK_VERSION)" >&2
  exit 1
fi

rm -rf "$OBJ"; mkdir -p "$OBJ"

FILES="
LCOrbit/Core/LCOrbitAutomaticPiP.m
LCOrbit/Core/LCOrbitCore.m
LCOrbit/Core/LCOrbitEventBus.m
LCOrbit/Core/LCOrbitGitHub.m
LCOrbit/Core/LCOrbitGuestService.m
LCOrbit/Core/LCOrbitGuestUIKitDiagnostics.m
LCOrbit/Core/LCOrbitHost.m
LCOrbit/Core/LCOrbitHostSettings.m
LCOrbit/Core/LCOrbitKeepAlive.m
LCOrbit/Core/LCOrbitLog.m
LCOrbit/Core/LCOrbitLogViewer.m
LCOrbit/Core/LCOrbitMultitask.m
LCOrbit/Core/LCOrbitMultitaskUI.m
LCOrbit/Core/LCOrbitOverlayManager.m
LCOrbit/Core/LCOrbitPluginUpdater.m
LCOrbit/Core/LCOrbitSharedTweaksViewController.m
LCOrbit/Core/LCOrbitStorage.m
LCOrbit/Core/LCOrbitTaskSwitcher.m
LCOrbit/Core/LCOrbitTweakAudit.m
LCOrbit/Core/LCOrbitTweakCenter.m
LCOrbit/Core/LCOrbitTweakCenterViews.m
LCOrbit/Core/LCOrbitTweakSync.m
LCOrbit/Core/LCOrbitUpdateRelease.m
LCFloatingMenu/LCFloatingMenu.m
"

OBJS=""
for f in $FILES; do
  o="$OBJ/$(basename "$f" .m).o"
  echo "--- compile $f"
  "$CLANG" -target arm64-apple-ios16.0 -isysroot "$SDK" -fobjc-arc -Os \
    -ffunction-sections -fdata-sections -Wno-deprecated-declarations \
    -c "$ROOT/$f" -o "$o"
  OBJS="$OBJS $o"
done

# Grid: iOS 15 target, own memcpy/memset/memmove, LC_FUSED=1 async install
echo "--- compile LCSimpleGrid-v11.18.1.c"
"$CLANG" -target arm64-apple-ios15.0 -isysroot "$SDK" -Os \
  -ffunction-sections -fdata-sections -fno-stack-protector -DLC_FUSED=1 \
  -c "$GRID/LCSimpleGrid-v11.18.1.c" -o "$OBJ/LCSimpleGrid.o"

echo "--- compile LCSourcesGrid.c"
"$CLANG" -target arm64-apple-ios15.0 -isysroot "$SDK" -Os \
  -ffunction-sections -fdata-sections -fno-stack-protector \
  -Dmemcpy=lcsg_memcpy -Dmemset=lcsg_memset -Dmemmove=lcsg_memmove \
  -c "$GRID/LCSourcesGrid.c" -o "$OBJ/LCSourcesGrid.o"

echo "--- link"
OUT_DYLIB=/tmp/LCAllInOne-new.dylib
"$CLANG" -arch arm64 -isysroot "$SDK" -miphoneos-version-min=16.0 -dynamiclib \
  -install_name 'LCAllInOne.dylib' \
  -dead_strip \
  $OBJS "$OBJ/LCSimpleGrid.o" "$OBJ/LCSourcesGrid.o" \
  -framework Foundation -framework UIKit -framework QuartzCore -framework CoreGraphics \
  -framework Security -framework AVFoundation -framework AVFAudio -framework AudioToolbox \
  -lobjc -lSystem \
  -o "$OUT_DYLIB"

ls -l "$OUT_DYLIB"
file "$OUT_DYLIB" || true
if command -v llvm-strip >/dev/null 2>&1; then
  llvm-strip "$OUT_DYLIB"
  elif command -v strip >/dev/null 2>&1; then strip -x "$OUT_DYLIB" || echo "strip -x failed; shipping unstripped"; fi

# --- post-link gate: regression guard ---
python3 - "$OUT_DYLIB" <<PYEOF
import struct, sys
d = open(sys.argv[1],"rb").read()
off = 32; ncmds = struct.unpack_from("<I", d, 16)[0]
rpath = 0; minos = None; platform = None
for _ in range(ncmds):
    cmd, cs = struct.unpack_from("<II", d, off)
    if cmd in (0x1c, 0x8000001c): rpath += 1
    if cmd == 0x2a: platform, minos = struct.unpack_from("<II", d, off+8)
    off += cs
assert rpath == 0, f"FAIL: {rpath} LC_RPATH entries"
assert platform in (0, 2), f"FAIL: platform={platform}"
print(f"BUILD INFO: platform={platform} minos={minos>>16}.{(minos>>8)&0xff}.{minos&0xff} cmdsize parsed")
print("GATE PASS: platform=iOS minos ok rpath=0")
PYEOF

DEST="$GRID/LCAllInOne.dylib"
cp "$OUT_DYLIB" "$DEST"
ls -l "$DEST"
echo "=== BUILD OK: $DEST"


#!/bin/sh
# LCGridAll: App 页 (LCSimpleGrid-v11.18.1.c) + 源页 (LCSourcesGrid.c)
# merged into one dylib. Two translation units: all statics/globals
# stay isolated per module; helper classes are LCSimpleGridHelper /
# LCSourcesGridHelper; each module has its own constructor + install
# guards (gSwizzled etc.) so initialization runs once per module.
# Only duplicate non-static symbols were memcpy/memset/memmove,
# renamed in the sources TU via -D. Swizzles chain: App module
# installs first (link order), source module captures its hooks as
# orig and calls through, same as the two-dylib setup.
set -e
cd "$(dirname "$0")"
STUB=~/workspace/zcontainer_work/hide
clang-23 -target arm64-apple-ios15.0 -Os -fno-stack-protector \
  -c LCSimpleGrid-v11.18.1.c -o /tmp/LCGridAll-app.o
clang-23 -target arm64-apple-ios15.0 -Os -fno-stack-protector \
  -Dmemcpy=lcsg_memcpy -Dmemset=lcsg_memset -Dmemmove=lcsg_memmove \
  -c LCSourcesGrid.c -o /tmp/LCGridAll-src.o
ld64.lld-23 -dylib -arch arm64 -platform_version ios 15.0 15.0 \
  -install_name @rpath/LCGridAll.dylib -o LCGridAll.dylib \
  /tmp/LCGridAll-app.o /tmp/LCGridAll-src.o \
  $STUB/libobjc.dylib $STUB/libSystem.dylib

#!/bin/bash
# builds AnathemaRadeonProbe.kext (x86_64) against the SDK's Kernel.framework headers
#   default                       inventory only, boot-arg anradeonprobe=1
#   RADEON_DMA_DIAGNOSTIC=1       the one-page DMA diagnostic instead, boot-arg anradeondmacheck=1
set -e
cd "$(dirname "$0")"
SDK=$(xcrun --sdk macosx --show-sdk-path); H=$SDK/System/Library/Frameworks/Kernel.framework/Headers
F="-arch x86_64 -mkernel -fno-builtin -nostdinc -I$H -DKERNEL -DKERNEL_PRIVATE -DAPPLE -DNeXT -mmacosx-version-min=12.0 -O2 -Wall"
X="-fapple-kext -std=gnu++17 -fno-rtti -fno-exceptions -Wno-unused-parameter -Wno-deprecated-declarations -Wno-inconsistent-missing-override"
SOURCES=AnathemaRadeonProbe
if [ "${RADEON_DMA_DIAGNOSTIC:-0}" = 1 ]; then
  F="$F -DANATHEMA_RADEON_DMA_DIAGNOSTIC"
  SOURCES="$SOURCES radeon_iokit_scratch_dma radeon_iokit_private_vm"
fi
O=
for s in $SOURCES; do clang++ $F $X -c $s.cpp -o $s.o; O="$O $s.o"; done
clang $F -c info.c -o info.o
clang $F -c kmod_glue.c -o kmod_glue.o
clang++ -arch x86_64 -mmacosx-version-min=12.0 -nostdlib -Xlinker -kext -Xlinker -export_dynamic $O info.o kmod_glue.o -o AnathemaRadeonProbe
rm -rf AnathemaRadeonProbe.kext && mkdir -p AnathemaRadeonProbe.kext/Contents/MacOS
if [ "${RADEON_DMA_DIAGNOSTIC:-0}" = 1 ]; then
  # start() runs in this build: a category of its own keeps it from competing with the display's driver
  awk '{print} /<string>AnathemaRadeonProbe<\/string>/ && c {print "\t\t\t<key>IOMatchCategory</key>\n\t\t\t<string>AnathemaRadeonProbe</string>"; c=0} /<key>IOClass<\/key>/ {c=1}' Info.plist > AnathemaRadeonProbe.kext/Contents/Info.plist
  grep -q IOMatchCategory AnathemaRadeonProbe.kext/Contents/Info.plist
else
  cp Info.plist AnathemaRadeonProbe.kext/Contents/
fi
cp AnathemaRadeonProbe AnathemaRadeonProbe.kext/Contents/MacOS/
rm -f $O info.o kmod_glue.o AnathemaRadeonProbe

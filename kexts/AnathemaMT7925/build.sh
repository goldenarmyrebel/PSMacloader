#!/bin/bash
# builds AnathemaMT7925.kext (x86_64) against the SDK's Kernel.framework headers
#   bring-up stages, boot-arg anmt7925bringup=1 or 2 (not run on a card)
set -e
cd "$(dirname "$0")"
SDK=$(xcrun --sdk macosx --show-sdk-path); H=$SDK/System/Library/Frameworks/Kernel.framework/Headers
F="-arch x86_64 -mkernel -fno-builtin -nostdinc -I$H -DKERNEL -DKERNEL_PRIVATE -DAPPLE -DNeXT -mmacosx-version-min=12.0 -O2 -Wall"
X="-fapple-kext -std=gnu++17 -fno-rtti -fno-exceptions -Wno-unused-parameter -Wno-deprecated-declarations -Wno-inconsistent-missing-override"
SOURCES=AnathemaMT7925
O=
for s in $SOURCES; do clang++ $F $X -c $s.cpp -o $s.o; O="$O $s.o"; done
clang $F -c info.c -o info.o
clang $F -c kmod_glue.c -o kmod_glue.o
clang++ -arch x86_64 -mmacosx-version-min=12.0 -nostdlib -Xlinker -kext -Xlinker -export_dynamic $O info.o kmod_glue.o -o AnathemaMT7925
rm -rf AnathemaMT7925.kext && mkdir -p AnathemaMT7925.kext/Contents/MacOS
cp Info.plist AnathemaMT7925.kext/Contents/
cp AnathemaMT7925 AnathemaMT7925.kext/Contents/MacOS/
rm -f $O info.o kmod_glue.o AnathemaMT7925

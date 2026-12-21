#!/bin/bash
# builds AnathemaRadeon.kext (x86_64): the Strix Point core driver (class PhxBringup), opt-in with boot-arg anradeon=1.
# Same flags as the upstream build, so it runs unchanged under kext/portable/build.sh (LLVM clang + anathema-kextld).
set -e
cd "$(dirname "$0")"
SDK=$(xcrun --sdk macosx --show-sdk-path); H=$SDK/System/Library/Frameworks/Kernel.framework/Headers
[ -d "$H" ] || H=$SDK/System/Library/Frameworks/Kernel.framework/Versions/A/Headers
F="-arch x86_64 -mmacosx-version-min=11.0 -mkernel -fno-builtin -fno-common -nostdinc -mno-sse -I$H -I. -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT -Os -w"
clang -x c $F -c kmod_info.c -o kmod_info.o
clang++ $F -std=c++17 -fapple-kext -fno-rtti -fno-exceptions -c PhxBringup.cpp -o PhxBringup.o
clang++ -arch x86_64 -mmacosx-version-min=11.0 -nostdlib -Xlinker -kext kmod_info.o PhxBringup.o -o AnathemaRadeon
rm -rf AnathemaRadeon.kext && mkdir -p AnathemaRadeon.kext/Contents/MacOS
cp Info.plist AnathemaRadeon.kext/Contents/
cp AnathemaRadeon AnathemaRadeon.kext/Contents/MacOS/
rm -f kmod_info.o PhxBringup.o AnathemaRadeon

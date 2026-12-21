#!/bin/bash
# Host-only check that a third-party Strix Point core driver (PhxBringup, MIT or GPL-2.0-only) compiles with the portable kext
# toolchain and that every symbol it imports exists in the 27.3 KDK kernel or IOPCIFamily. Runs nothing on a GPU and writes
# only under $OUT. It says "this would link and load as far as symbols go", not that it works.
#   usage: phx_link_check.sh PHX_REPO_CHECKOUT
#   SDK      Kernel.framework headers root (default ${WORK:-~/m27}/sdk/MacOSX.sdk)    KDK_DIR  the extracted KDK (kdk_files/..)
#   KEXTLD   anathema-kextld                                                          OUT      scratch dir (default /tmp/phx-link-check)
set -eu
repo=$(cd "${1:?usage: phx_link_check.sh PHX_REPO_CHECKOUT}" && pwd)
here=$(cd "$(dirname "$0")" && pwd); portable=$here/../../kext/portable
sdk=${SDK:-${WORK:-$HOME/m27}/sdk/MacOSX.sdk}; kdk=${KDK_DIR:?set KDK_DIR to the directory holding kdk_files}
kextld=${KEXTLD:-$here/../../../../target/release/anathema-kextld}; out=${OUT:-/tmp/phx-link-check}
llvm=$(ls -d /usr/lib/llvm-*/bin | sort -V | tail -1)
kern=$(find "$kdk" -path '*kdk_files/System/Library/Kernels/kernel' | head -1); pci=$(find "$kdk" -path '*IOPCIFamily.kext/Contents/MacOS/IOPCIFamily' | head -1)
[ -n "$kern" ] && [ -n "$pci" ] && [ -x "$kextld" ] && [ -d "$sdk/System/Library/Frameworks/Kernel.framework" ] || { echo "missing kernel, IOPCIFamily, kextld or SDK" >&2; exit 2; }
rm -rf "$out"; mkdir -p "$out/bin"; cp "$portable/clang" "$portable/xcrun" "$portable/xnu_trap.h" "$out/bin/"; ln -s clang "$out/bin/clang++"
export ANATHEMA_SDK=$sdk ANATHEMA_KEXTLD=$kextld ANATHEMA_REAL_CLANG=$llvm/clang ANATHEMA_REAL_CLANGXX=$llvm/clang++ PATH="$out/bin:$PATH"
K=$sdk/System/Library/Frameworks/Kernel.framework/Headers; [ -d "$K" ] || K=$sdk/System/Library/Frameworks/Kernel.framework/Versions/A/Headers
src=$repo/kernel/PhxBringup
F="-arch x86_64 -mmacosx-version-min=11.0 -mkernel -fno-builtin -fno-common -nostdinc -mno-sse -I$K -I$repo/common/include -I$src -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT -Os -w"
clang -x c $F -c "$src/kmod_info.c" -o "$out/kmod_info.o"
clang++ $F -std=c++17 -fapple-kext -fno-rtti -fno-exceptions -c "$src/PhxBringup.cpp" -o "$out/PhxBringup.o"
clang++ -arch x86_64 -nostdlib -Xlinker -kext "$out/kmod_info.o" "$out/PhxBringup.o" -o "$out/PhxBringup.bin"
"$llvm/llvm-nm" -u "$out/PhxBringup.bin" | sed 's/^ *U //' | sort -u > "$out/imports"
{ "$llvm/llvm-nm" --arch=x86_64 -g --defined-only "$kern"; "$llvm/llvm-nm" --arch=x86_64 -g --defined-only "$pci"; } | awk '{print $NF}' | sort -u > "$out/defined"
comm -23 "$out/imports" "$out/defined" > "$out/missing"
echo "imports $(wc -l < "$out/imports"), missing from kernel+IOPCIFamily: $(wc -l < "$out/missing")"; cat "$out/missing"
[ ! -s "$out/missing" ]

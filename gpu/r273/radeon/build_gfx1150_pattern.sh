#!/usr/bin/env bash
# Build a fixed shader fixture. This does not install or execute GPU code.
set -euo pipefail
if [[ $# -ne 1 || ! -d "$1" ]]; then
    echo "usage: bash $0 EXISTING_SCRATCH_DIRECTORY" >&2
    exit 2
fi
src="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
out="$(mktemp -d "$1/gfx1150-pattern.XXXXXX")"
cc="${CLANG:-clang-22}"
ld="${LLD:-ld.lld-22}"
inspect="${LLVM_READELF:-llvm-readelf-22}"
"$cc" -target amdgcn-amd-amdhsa -mcpu=gfx1150 -x cl -cl-std=CL2.0 -nogpulib \
    -O2 -Werror -c "$src/pattern_gfx1150.cl" -o "$out/pattern.o"
"$ld" -shared --no-undefined "$out/pattern.o" -o "$out/pattern.hsaco"
"$inspect" -h -n -r -s "$out/pattern.hsaco" > "$out/abi.txt"
grep -Eq '^ +Machine: +EM_AMDGPU$' "$out/abi.txt"
grep -Eq '^ +Flags: +0x43, gfx1150$' "$out/abi.txt"
grep -Fxq 'There are no relocations in this file.' "$out/abi.txt"
grep -Eq '^ +\.symbol: +pattern\.kd$' "$out/abi.txt"
grep -Eq '^ +\.kernarg_segment_size: +8$' "$out/abi.txt"
grep -Eq '^ +\.max_flat_workgroup_size: +64$' "$out/abi.txt"
grep -Eq '^ +\.wavefront_size: +32$' "$out/abi.txt"
python3 -B "$src/inspect_gfx1150_pattern.py" "$out/pattern.hsaco" "$out/abi.txt" --stage-image "$out/image.bin" > "$out/layout.json"
printf 'Verified fixed gfx1150 test artifact: %s\n' "$out/pattern.hsaco"
sha256sum "$out/pattern.hsaco"

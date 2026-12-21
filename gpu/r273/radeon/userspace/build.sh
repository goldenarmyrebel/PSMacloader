#!/bin/bash
# Cross-builds phxctl and mesboot (MIT, from the third-party Strix Point reference) for macOS x86_64 on Linux, without the macOS SDK:
# clang + ld64.lld, libc from tools/m27/aot/rt/sdkfree, IOKit/CoreFoundation from the small shim headers here.
# Usage: build.sh REFERENCE_CHECKOUT OUT_DIR   (env CLANG, LD64 to override). The .tbd stubs are generated from what the objects import.
set -euo pipefail
REF=$(cd "$1" && pwd); OUT=$2; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
D=$(cd "$(dirname "$0")" && pwd); SDKFREE=${SDKFREE:-"$D/../../../aot/rt/sdkfree"}
CLANG=${CLANG:-clang}; LD64=${LD64:-ld64.lld}
RI=$($CLANG -print-resource-dir)/include
CF=(-target x86_64-apple-macos15.0 -O2 -w -nostdinc -isystem "$RI" -isystem "$D/shim" -isystem "$SDKFREE" -I"$REF/common/include" -include "$D/shim/m27_extra.h")
stubs() { # name install-name symbols...
	local n=$1 i=$2; shift 2
	printf -- '--- !tapi-tbd\ntbd-version: 4\ntargets: [ x86_64-macos ]\ninstall-name: %s\ncurrent-version: 1\nexports:\n  - targets: [ x86_64-macos ]\n    symbols: [ %s ]\n...\n' "$i" "$(IFS=,; echo "$*" | sed 's/,/, /g')" > "$OUT/$n.tbd"
}
for t in phxctl mesboot; do
	$CLANG "${CF[@]}" -I"$REF/userspace/$t" -c "$REF/userspace/$t/$t.c" -o "$OUT/$t.o"
	imports=$(${NM:-llvm-nm} -u "$OUT/$t.o" | awk '{print $NF}' | sort -u)
	io=(); cf=(); sys=()
	for s in $imports; do case $s in _IO*|_kIO*) io+=("$s");; _CF*|_kCF*|___CF*) cf+=("$s");; *) sys+=("$s");; esac; done
	stubs libSystem /usr/lib/libSystem.B.dylib "${sys[@]}" _mach_task_self_
	stubs IOKit /System/Library/Frameworks/IOKit.framework/Versions/A/IOKit "${io[@]}"
	stubs CoreFoundation /System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation "${cf[@]}"
	$LD64 -arch x86_64 -platform_version macos 15.0 15.0 -o "$OUT/$t" "$OUT/$t.o" "$OUT/libSystem.tbd" "$OUT/IOKit.tbd" "$OUT/CoreFoundation.tbd"
	echo "built $OUT/$t ($(stat -c %s "$OUT/$t") bytes; imports: ${#sys[@]} libSystem, ${#io[@]} IOKit, ${#cf[@]} CoreFoundation)"
done

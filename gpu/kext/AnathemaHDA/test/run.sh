#!/bin/bash
# what azalia/ makes of the ALC1220 (test/alc1220.txt), without a machine: run.sh [CODEC_DUMP] prints it for another codec
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir "$T/IOKit"
printf '#include <stdint.h>\n#include <stdio.h>\n#define IOLog (printf)\n#define IODelay(x) (void)(x)\n' >"$T/IOKit/IOLib.h"
# Older Linux hosts lack strlcpy. Keep the compatibility shim test-only.
if ! printf '#include <string.h>\nint main(void){char s[2];return strlcpy(s,"",2);}' | cc -x c - -o "$T/check" 2>/dev/null; then
  cat >>"$T/IOKit/IOLib.h" <<'EOF'
#include <string.h>
static inline size_t test_copy(char *dst, const char *src, size_t n) {
    size_t len = strlen(src);
    if (n) {
        size_t k = len < n ? len : n - 1;
        memcpy(dst, src, k);
        dst[k] = 0;
    }
    return len;
}
#define strlcpy test_copy
EOF
fi
cc -w -D_GNU_SOURCE -I"$T" -I"$H/../azalia" -o "$T/t" "$H/codec_dump.c" "$H/../azalia/azalia_codec.c" "$H/../azalia/azalia_widget.c"
"$T/t" "${1:-$H/alc1220.txt}" >"$T/out"; cat "$T/out"
[ $# -gt 0 ] && exit
for want in "init 0: Realtek ALC1220" "out 14 dac 02" "out 15 dac 03" "out 16 dac 04" "out 1b dac 05" "in 18 adc 08" \
            "dacs0: 02 04 03 05" "dacs1: 06" "fhp 1b dac 05" "volume group: 02 05 14 1b"; do
  grep -q "^$want" "$T/out" || { echo "FAILED: no '$want'" >&2; exit 1; }
done
echo "ok"

# The secondary speaker must follow DAC 02 even with DAC 06 at index 0.
"$T/t" "$H/alc294-zenbook.txt" >"$T/zen"
for want in "init 0: Realtek ALC294" "pci subsystem 1df31043" "default 0" \
            "primary 14 dac 02 secondary 15 mic 19" "in 19 adc 08" \
            "14 ctl 40 sel 0 eapd 2" "15 ctl 40 sel 1 eapd 2" "volume group: 02 14 15"; do
  grep -q "^$want" "$T/zen" || { cat "$T/zen"; echo "FAILED: no '$want'" >&2; exit 1; }
done
echo "ALC294 synthetic topology ok"

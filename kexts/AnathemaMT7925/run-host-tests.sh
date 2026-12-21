#!/bin/bash
# Host tests of AnathemaMT7925 and AnathemaMT7925Probe (ASan/UBSan). With MT7925_FW="patch.bin ram.bin" (MediaTek's files, from
# ../../drivers/wifi/fetch_firmware_mt76.py) it also cross-checks our firmware parsers against AnathemaWiFi's (PR 344's) on the real files.
set -e
cd "$(dirname "$0")/.."
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
CF="-std=gnu++17 -g -Wall -fsanitize=address,undefined -IAnathemaMT7925 -IAnathemaMT7925Probe"
pids=(); names=()
for f in AnathemaMT7925/test_mt7925_[!r]*.cpp AnathemaMT7925/test_mt7925_rings.cpp AnathemaMT7925Probe/test_*.cpp; do
  n=$(basename "$f" .cpp); ( clang++ $CF "$f" -o "$t/$n" && "$t/$n" >"$t/$n.log" 2>&1 ) & pids+=($!); names+=("$n")
done
rc=0
for i in "${!pids[@]}"; do if wait "${pids[$i]}"; then echo "ok   ${names[$i]}"; else echo "FAIL ${names[$i]}"; tail -5 "$t/${names[$i]}.log"; rc=1; fi; done
if [ -n "${MT7925_FW:-}" ]; then
  clang -c -g -Wno-pointer-sign -fsanitize=address,undefined AnathemaWiFi/src/mt76/mt76_fw.c -o "$t/fw.o"
  clang++ $CF AnathemaMT7925/test_mt7925_realfw.cpp "$t/fw.o" -o "$t/realfw"
  "$t/realfw" $MT7925_FW | tail -1 || rc=1
fi
exit $rc

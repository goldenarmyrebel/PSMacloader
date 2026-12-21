#!/usr/bin/env bash
# PSMacloader end-to-end build as far as it works without Apple binaries and the PS5 Linux stub kernel.
# Verified on Debian/Ubuntu x86_64, Dec 2026. Needs network access to github.com.
#   apt-get install -y build-essential clang lld nasm acpica-tools xxd python3 uuid-dev git
# Steps that fail without extra inputs are marked MISSING.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; W="${W:-/tmp/psmac-build}"; mkdir -p "$W"; cd "$W"
# 1. loader (Anathema xboot) -> BOOTX64.EFI
(cd "$HERE/loader" && cargo build -p anathema-xboot --target x86_64-unknown-uefi --release)
# 2. UEFI firmware (EDK2 pinned rev + our diff + build-uefi.py), packed as ps5-upl.bin.
#    --lvgl-ui is left out: its patch scripts do not match the current hamitcan99/LvglPkg head.
[ -d edk2 ] || { git init -q edk2; git -C edk2 remote add origin https://github.com/tianocore/edk2
  git -C edk2 fetch -q --depth 1 origin ec82c96152507d64055a8965fe261fb9aaca3279; git -C edk2 checkout -q FETCH_HEAD
  git -C edk2 submodule update -q --init --depth 1 --recursive; git -C edk2 apply "$HERE/firmware/edk2/edk2-UsbMassBoot-worktree-only.diff"
  make -C edk2/BaseTools -j4 >/dev/null; }
FL=$(sed -n '/^FLAGS=(/,/^)/p' "$HERE/firmware/build-vN.sh" | grep -v 'FLAGS=\|^)' | tr -s ' \n' ' ' | sed 's/--lvgl-ui//')
rm -rf "$W/uefi-dir"
bash -c ". $W/edk2/edksetup.sh >/dev/null 2>&1; python3 $HERE/firmware/build-uefi.py --edk2 $W/edk2 --output $W/uefi-dir $FL" >/dev/null
python3 "$HERE/firmware/pack-payload.py" "$W/uefi-dir/UniversalPayload.elf" "$W/uefi-dir/ps5-upl.bin" >/dev/null
# 3. GameOS payload: MISSING input pswloader-kernel.bin (the Linux stub kernel, not in any repo we could reach).
#    With it next to the sources:  xxd must be installed; then
#    git clone ps5-linux-loader, checkout 14276a7, git apply pswloader/pswloader-v1.3-from-upstream-14276a7.patch,
#    copy ps5-upl.bin to pswloader-upl.bin, build ps5-payload-sdk (make DESTDIR=... install), then
#    make PS5_PAYLOAD_SDK=... in ps5-linux-loader.
echo "ps5-upl.bin: $(sha256sum "$W/uefi-dir/ps5-upl.bin" | cut -d' ' -f1)"

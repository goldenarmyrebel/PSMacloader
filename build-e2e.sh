#!/usr/bin/env bash
# PSMacloader end-to-end build as far as it works without Apple binaries.
# Verified on Debian/Ubuntu x86_64, Dec 2026. Needs network access to github.com.
#   apt-get install -y build-essential clang lld nasm acpica-tools xxd python3 uuid-dev git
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
# 3. GameOS payload -> PSMacloader.elf. Needs STUB=/path/to/pswloader-kernel.bin: the stage-1 stub from a
#    PSWloader release (PSW/ in the install zip). It is firmware/build-bootstrap.py output with an ACPI arena built
#    from captured console tables, which are not in this repo, so it cannot be rebuilt from here alone.
#    Also needs: clang-18 lld-18 xxd.
if [ -n "${STUB:-}" ]; then
  [ -d sdk ] || git clone -q --depth 1 https://github.com/ps5-payload-dev/sdk
  make -C sdk DESTDIR="$W/ps5sdk" install >/dev/null
  rm -rf ps5-linux-loader; git clone -q https://github.com/ps5-linux/ps5-linux-loader
  git -C ps5-linux-loader checkout -q 14276a7
  git -C ps5-linux-loader apply "$HERE/pswloader/pswloader-v1.3-from-upstream-14276a7.patch"
  cp "$STUB" ps5-linux-loader/pswloader-kernel.bin; cp uefi-dir/ps5-upl.bin ps5-linux-loader/pswloader-upl.bin
  make -C ps5-linux-loader PS5_PAYLOAD_SDK="$W/ps5sdk" >/dev/null
  cp ps5-linux-loader/bin/ps5-linux-loader.elf "$W/PSMacloader.elf"
  echo "PSMacloader.elf: $(sha256sum "$W/PSMacloader.elf" | cut -d' ' -f1)"
else
  echo "STUB not set: PSMacloader.elf not built"
fi
echo "ps5-upl.bin: $(sha256sum "$W/uefi-dir/ps5-upl.bin" | cut -d' ' -f1)"

#!/bin/bash
# Stages the GPU bring-up payload as a directory tree to copy into the macOS image (nothing is written to any disk here):
#   OUT/Users/Shared/gpu/{fw/*.bin, phxctl/phxctl, phxctl/fwplan, mesboot/mesboot, scripts/bringup5.sh, LICENSE.MIT}
# bringup5.sh is the reference's script, unchanged; it expects exactly this layout (STRIXARC_HOME, default /Users/Shared/gpu).
# fwplan: the reference's is C++ and needs libc++, so `fwplan` here is a shell script that prints the plan the reference's fwplan
# computed from these exact files (fwplan.expected, produced natively on the host), after checking each file's SHA-256.
# Usage: stage_gpu_payload.sh REFERENCE_CHECKOUT FW_DIR CROSS_BUILD_DIR OUT
set -euo pipefail
REF=$1; FW=$2; BIN=$3; OUT=$4; D=$(cd "$(dirname "$0")" && pwd)
G="$OUT/Users/Shared/gpu"; mkdir -p "$G/fw" "$G/phxctl" "$G/mesboot" "$G/scripts"
( cd "$FW" && sha256sum -c "$D/fw.sha256" ) >/dev/null || { echo "firmware does not match fw.sha256" >&2; exit 1; }
while read -r _ f; do cp "$FW/${f#\*}" "$G/fw/"; done < "$D/fw.sha256"
cp "$BIN/phxctl" "$G/phxctl/phxctl"; cp "$BIN/mesboot" "$G/mesboot/mesboot"
cp "$REF/scripts/bringup5.sh" "$G/scripts/"; cp "$REF/licenses/MIT.txt" "$G/LICENSE.MIT"
{
	echo '#!/bin/bash'
	echo '# Stand-in for the reference fwplan: prints the plan computed on the host for the pinned linux-firmware files.'
	echo 'D=${1:?fw dir}; cd "$D" || exit 1'
	echo 'while read -r h f; do [ "$(shasum -a 256 "${f#\*}" | cut -d" " -f1)" = "$h" ] || { echo "fwplan: $f changed" >&2; exit 1; }; done <<'"'"'SUMS'"'"''
	cat "$D/fw.sha256"
	echo 'SUMS'
	echo "cat <<'PLAN'"
	cat "$D/fwplan.expected"
	echo 'PLAN'
} > "$G/phxctl/fwplan"
chmod +x "$G/phxctl/phxctl" "$G/phxctl/fwplan" "$G/mesboot/mesboot" "$G/scripts/bringup5.sh"
echo "staged $(find "$G" -type f | wc -l) files under $G"

# Third-party notices for gpu/

## OpenBSD azalia(4) (AnathemaHDA, onboard audio)

`gpu/kext/AnathemaHDA/azalia/` is the codec half of OpenBSD's HD Audio driver, from OpenBSD src (revision
60b29d91b53a54609601fe927cb77f36a9b6e47d), each file with its own header kept (two-clause BSD):

- `azalia.h`: `sys/dev/pci/azalia.h` 1.69, with other includes and a few more prototypes.
- `azalia_codec.c`: `sys/dev/pci/azalia_codec.c` 1.189, with other includes, otherwise unchanged.
- `azalia_widget.c`: from `sys/dev/pci/azalia.c` 1.292, `azalia_codec_init` to `azalia_widget_check_conn` and
  `azalia_params2fmt`; its changes are marked "Anathema:".
- `azalia_compat.h` is ours: the names from OpenBSD's kernel and `audio(4)` that the three use.

Copyright (c) 2005 The NetBSD Foundation, Inc. All rights reserved. This code is derived from software contributed to
The NetBSD Foundation by TAMURA Kent.

A binary built from it must be distributed with that copyright notice, the list of conditions and the disclaimer in
the files' headers.

One hardware fact in `AnathemaHDA.cpp` (`eapdToVerb`) comes from Linux, `sound/hda/codecs/realtek/realtek.c`
(GPL-2.0-or-later): on the Realtek codecs 10ec:0899, 0900, 0b00, 1168 and 1220, coefficient 7 bit 1 has to be clear for
the EAPD verb to control the amplifier. No Linux code was copied; the code is Anathema's own.


## Strix Point core driver (AnathemaRadeon)

`gpu/kext/AnathemaRadeon/` is `kernel/PhxBringup` and `common/include` from https://github.com/Shrewdzl/strix-point-radeon-macos
(commit e1eabe5), used under its MIT option: Copyright (c) 2026 luuumi-dev and the nullarc contributors, text in `LICENSE.MIT`.
`PhxNativeABI.h` follows layouts of Cobalt64's Navi48NativeABI.h (BSD-3-Clause, (c) 2026 the Navi48 project) and values of the
amdgpu drm header (MIT). Changes: an opt-in boot-arg gate, the bundle identifier and the build script. The same repository's
`PhxAccel` and `NVMTLDriver` are PolyForm Noncommercial and are not used.


## AMD amdgpu headers (AnathemaRadeon)

`gpu/kext/AnathemaRadeon/probe/amd/discovery.h` and `soc15_hw_ip.h` are AMD's headers from drm-kmod's amdgpu
(`drivers/gpu/drm/amd/include/`), unchanged, MIT (Copyright 2018 Advanced Micro Devices, Inc., notice in each file).
`probe/hwnames.h` and `probe/fwtable.h` hold names from the same MIT sources. The kext itself compiles drm-kmod,
FreeBSD and linuxkpi sources from checkouts outside the repo (see that README); none of them is copied here. AMD's
firmware is fetched by `fetch_firmware.py` (linux-firmware, `LICENSE.amdgpu`) and never committed.

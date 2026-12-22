# Where the code for the PS5 lives in this repo

Nothing here has been booted on a PS5. "Reuse" means a starting point, not a working PS5 driver.

| Need | Where | State |
|---|---|---|
| Console jailbreak payload + UEFI firmware | `pswloader/`, `firmware/` (PSWloader fork) | firmware and payload build (`build-e2e.sh`); the payload needs the stage-1 stub from a PSWloader release (`STUB=`) |
| Loader that starts the macOS 27 kernel | `loader/` (Anathema xboot, MIT) | builds; PS5 DMA-hole profile via `\anathema\xps5` |
| CPU: AMD Zen 2 cpuid/topology/PAT/TSC and APIC timer | `loader/crates/anathema-xboot/src/main.rs`, `patches.rs` | generic AMD code, same as Zenbook; Zen 2 cache numbers still to be checked on the PS5 |
| PMC zeroing, IER (ext-APIC), no CMOS RTC | `ps5/prior-art/ps5-hackintosh/tools/make_ierfix.py`, `bringup/`, `ps5/prior-art/ps5-linux-patches/linux.patch` (`ps5_rtc.c`) | macOS 12 patch sites; needs redoing for 27 |
| Ethernet (Salina 104d:9104) | `ps5/prior-art/ps5-hackintosh/kexts/PS5SalinaGbE` (GPL-2.0), Linux `mts` in `linux.patch` | working on Monterey per its author, not 27 |
| Southbridge xHCI 104d:9108, Bluetooth | `linux.patch` (`xhci-ps5`), `kexts/AnathemaBT`, `kexts/AnathemaUSBMap` | Linux reference only; Apple's xHCI cannot drive Salina |
| Wi-Fi IW620 (1b4b:2b56) | `kexts/AnathemaWiFi/include/wifi_backend.h` + `kexts/AnxWiFi80211` (reusable 802.11 layer), `reference/windows-drivers` ps5wifi (GPL-2) | MT7925/Intel/Qualcomm backends exist; IW620 backend not written |
| macOS kext collection, AMFI, ACPI platform, debug console | `kexts/AnathemaACPIPlatform`, `AnathemaAMFI`, `AnathemaUSBConsole`; `build/` (kcbuild, anathema-kc, r273 pipeline, m27aot) | Zenbook-proven, generic; needs the Apple KDK, which is not included |
| HDMI/DP video | `firmware/dcn201-*`, `firmware/hdmi-*` (PSWloader) | boot-time display; no macOS driver |
| GPU, Metal, audio | `gpu/` | Zenbook Radeon 880M only, see `gpu/README.md` |
| Boot args | `ps5/boot-args.example.txt` | unverified starting point |

## Still missing (not in any repo reachable here)
- The ACPI tables to rebuild the stage-1 stub (`pswloader-kernel.bin`) from source; a release binary is used instead.
- The Apple KDK (macOS 27.3 kernel/kexts) and the macOS volume: Apple binaries, never committed.
- AMD/Cirrus/MediaTek and Sony firmware (fetch from linux-firmware or the console).
- PS5 `hwdump.txt` and ACPI dumps from the inventory stick.
- Everything PS5-specific for macOS 27: Salina GbE, xHCI, IW620 and RDNA 2 drivers.

## Left out on purpose (public repo)
Zenbook-only kexts (EC/battery/lid `AnathemaPlatform`, I2C HID, ALC codec, PS/2, UCSI, ACP), the Zenbook installer GUI,
QEMU/Windows helper scripts with personal paths, built images, firmware, helper `.bin` stubs, the private repo's `build-payload` scripts
(they write to a specific disk and carry personal paths).

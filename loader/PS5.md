# PS5 profile for the Anathema loader

`loader/crates/anathema-xboot` is the UEFI loader of [Anathema](https://github.com/summythq/anathema) (MIT, see
`LICENSE-MIT`), taken from the Zenbook S16 beta 1 branch (`beta/zenbook-s16`, tag `zenbook-s16-beta1`) with the
Windows-installer-only parts left out (the `twin` test needed `anathema-media`; `acpi_and_patches` needed the
installer's assets; `markers` and two `patches_vs_kernel` tests need a KDK kernel file and fail without one).

It is started by PSMacloader's firmware as `\EFI\BOOT\BOOTX64.EFI`.

## What the PS5 profile does (`\anathema\xps5` on the ESP)

| Change | Why | State |
|---|---|---|
| RAM `0x01000000-0x3fffffff` is retyped from conventional to reserved in the memory map handed to the kernel | Sony's southbridge DMA cannot reach it; macOS allocates its lowest free pages there (prior art: rodri0x/ps5-hackintosh) | built, unit-tested, **not booted on a PS5** |

The loader already measures the TSC and the APIC timer at boot (not hard-coded 1 GHz), applies the AMD CPU and
cache-topology patches (Zen 2 on the PS5 is AMD) and has a hardware-dump mode (`\anathema\xhwdump`).

## Not done yet (needs PS5 data or a test boot)

- PMC control registers zeroed on every core before XNU takes interrupts (the APs are started by the kernel, so this
  needs a kernel-side hook).
- AppleRTC replacement (PS5 has no CMOS RTC).
- Hiding Sony's NVMe/storage controllers from macOS; never let it touch the internal SSD.
- Framebuffer placement, and any PS5-specific kexts (Salina Ethernet, xHCI). The Zenbook kexts do not apply.
- Everything needs the PS5 `hwdump.txt` and ACPI tables from the inventory stick.

## Build and test

    cd loader
    cargo test -p anathema-xboot            # the kernel-file tests fail without a KDK kernel
    cargo build -p anathema-xboot --target x86_64-unknown-uefi --release

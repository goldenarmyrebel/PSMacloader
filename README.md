<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/psmacloader-logo-dark.svg">
    <img src=".github/assets/psmacloader-logo-light.svg" alt="PSMacloader" width="640">
  </picture>
</p>

# PSMacloader

[![Discord](https://img.shields.io/badge/discord-join-5865F2?logo=discord&logoColor=white)](https://discord.gg/rG5SHayDP)

Boot macOS on a jailbroken PlayStation 5. Questions, test reports and help: join the [PSMacloader Discord](https://discord.gg/rG5SHayDP).

PSMacloader is a fork of [PSWloader](https://github.com/mr-Native/PSWloader) by mr-Native. It keeps PSWloader's
GameOS payload and PS5 UEFI firmware, removes the Windows-specific parts, and is being changed to start the
[Anathema](https://github.com/summythq/anathema) loader, which boots Apple's x86_64 macOS 27 kernel without OpenCore.

> **Status: early research. Nothing here boots macOS yet.** Do not use it on a console you are not prepared to
> power-cycle by hand. Never let macOS touch the internal SSD: the GameOS areas live on it.

## Boot chain

```
GameOS payload (PSMacloader.elf, from PSWloader's ps5-linux-loader patch)
  -> PS5 UEFI firmware (EDK2, PSWloader's Ps5PlatformPkg)
  -> \EFI\BOOT\BOOTX64.EFI on a USB drive (anathema-xboot)
  -> macOS 27 x86_64 kernel, root on a USB SSD
```

## Target

- PS5 Slim and Fat, system software 10.00 to 13.60 (what PSWloader's payload supports). Developed on a Slim, 13.60.
- macOS on a USB SSD only. The internal M.2 and Sony's SSD stay untouched.

## Roadmap

1. Hardware inventory of the Slim with an inventory-only xboot under the existing PSWloader firmware.
2. This repo: Windows-only parts removed, firmware boots Anathema by default, renamed payload.
3. macOS-specific firmware work, informed by [rodri0x/ps5-hackintosh](https://github.com/rodri0x/ps5-hackintosh)
   (Monterey on PS5 via OpenCore):
   - boot framebuffer placed inside a GPU BAR (Apple's IONDRVFramebuffer refuses one outside),
   - RAM range 0x01000000-0x3fffffff kept out of the memory map (Sony southbridge DMA cannot reach it),
   - correct TSC and LAPIC timer frequencies handed to the kernel, no legacy RTC,
   - Sony storage controllers hidden from macOS.
4. A text-mode macOS boot (launchd and daemons), then WindowServer on the firmware framebuffer.

## Layout

| Path | What it is |
|---|---|
| `firmware/` | EDK2 changes, PS5 platform package, ACPI, display bring-up (from PSWloader) |
| `pswloader/` | The payload patch against ps5-linux-loader (GPL-3.0) |
| `loader/` | Anathema's UEFI loader (xboot, MIT) with a PS5 profile, see [loader/PS5.md](loader/PS5.md) |
| `kexts/`, `build/`, `gpu/`, `ps5/` | Anathema driver sources, build pipeline, GPU code and PS5 prior art, see [PS5-CODE-MAP.md](PS5-CODE-MAP.md) |
| `reference/windows-drivers/` | PSWloader's Windows drivers for Ethernet, power/fan, Wi-Fi and the M.2 GameOS guard, kept as references for macOS kexts |
| `evidence/` | PSWloader's hardware measurements |

## Building

Same as upstream for now: EDK2 at `ec82c96152507d64055a8965fe261fb9aaca3279` with `firmware/edk2/*.diff`, then
`EDK2=/path/to/edk2 firmware/build-vN.sh <version>`; the payload is ps5-linux-loader `14276a7` plus the patch in
`pswloader/`, built with the ps5-payload-sdk. Works under Linux or WSL.

## License

Inherited from PSWloader: PolyForm Noncommercial 1.0.0 (no commercial use), with the GPL-2.0-only and GPL-3.0
exceptions marked in the files and listed in [THIRD-PARTY.md](THIRD-PARTY.md). PlayStation and PS5 are trademarks of
Sony Interactive Entertainment, macOS of Apple. Not affiliated with either, or with PSWloader's author.

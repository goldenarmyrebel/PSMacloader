# Third-party code and licenses

PSMacloader is a fork of [PSWloader](https://github.com/mr-Native/PSWloader) by mr-Native (commit `fc9457a`). Everything below that names PSWloader is that upstream work, under the license it was published with.

Our own code is PolyForm Noncommercial 1.0.0 (see [LICENSE](LICENSE)) unless a file says otherwise. This page lists everything that comes from somewhere else or carries a different license.

## In this repo

| Path | Origin | License |
|---|---|---|
| `firmware/atom-host/atom-host.c` and headers | Port of the ATOM BIOS interpreter from the Linux `amdgpu` driver (`atom.c`, Copyright 2008 Advanced Micro Devices) | MIT, notice kept in the files |
| `firmware/atom-host/kmd-*.h` | Glue for using the interpreter inside a Windows driver | GPL-2.0-only, as marked |
| `firmware/dcn201-*.c` | Register sequences following the Linux `amdgpu` display code (DCN 2.0.x, link encoder, command tables; that code is MIT-licensed). Each file names its sources in the header | PolyForm Noncommercial 1.0.0 |
| `firmware/flava3-*.c`, `firmware/icc-*.c`, `firmware/hdmi-commands.c` | Command and register facts taken from the PS5 Linux `hdmi.c` and ICC code | PolyForm Noncommercial 1.0.0 |
| `reference/windows-drivers/ps5gbe/` | Windows NDIS driver (kept as reference for a macOS port) for Sony's Ethernet MAC, following the PS5 Linux `mts` driver | GPL-2.0-only, as marked |
| `reference/windows-drivers/ps5pwr/` | Windows driver for the ICC mailbox (reference) (power, LED), following PS5 Linux `spcie.c` and `ps5.c` | GPL-2.0-only, as marked |
| `firmware/acpi/ps5-dsdt.asl` | Our own DSDT with the measured PCI windows, compiled into the stage 1 ACPI tables. The console's MADT and MCFG are read from your console when you build; they are not shipped | PolyForm Noncommercial 1.0.0 |
| `firmware/edk2/` | Changes to EDK2 | BSD-2-Clause-Patent, like EDK2 |
| `firmware/lvgl-fonts/` | LVGL bitmap fonts generated with lv_font_conv (LVGL project, MIT) from Montserrat (Copyright The Montserrat Project Authors) and Font Awesome Free (Fonticons, Inc.) | SIL Open Font License 1.1 (fonts), MIT (LVGL font format) |
| `pswloader/` | PSWloader, the GameOS payload that starts the firmware: a patch against [ps5-linux-loader](https://github.com/ps5-linux/ps5-linux-loader) commit 14276a7. The released `PSWloader.elf` is built from that commit plus this patch | GPL-3.0 |

## Not in this repo, fetched or provided by you

- **EDK2** (TianoCore), BSD-2-Clause-Patent. Build against the revision named in the README (*Building from source*).
- **LVGL** (MIT) and **LvglPkg** (MIT, hamitcan99/LvglPkg, used as a fork) for the firmware setup screens. Fetched at build time, not in this repo.
- **PS5 Linux loader** (ps5-linux-loader, GPL-3.0). Its source is not in this repo; `pswloader/` holds our patch against it (see above), and you fetch the upstream source at the pinned commit to rebuild the payload. The released `pswloader.elf` is a build of upstream plus that patch.
- **The jailbreak.** Not included and not linked.
- **GPU microcode** (`cyan_skillfish2_*.bin`). Comes from `linux-firmware` under its own license. Not in this repo.
- **macOS** and the **Anathema** loader ([summythq/anathema](https://github.com/summythq/anathema), MIT). No Apple files are in this repo.

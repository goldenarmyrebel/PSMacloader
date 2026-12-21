# Zenbook S16 Radeon 880M: Vulkan and Metal plan (26C62)

Status 2026-12-18: no GPU command has ever run on this 880M. Everything below "done" is a host check.

## The hardware (read from Windows, read-only)
PCI c4:00.0, 1002:150e, subsystem 1043:1df3, rev c4, class 038000, link 16 GT/s x16 (Windows' figure; the probe will show what
macOS sees). BARs: a 256 MB prefetchable aperture at 0x8000000000 (BAR0), 2 MB at 0xDC000000 (doorbells, BAR2), 512 KB at
0xDC500000 (registers, BAR5). Windows reports 512 MB of dedicated memory, so the BIOS UMA size is the smallest the third-party
driver's code accepts (it needs >= 512 MB, and its tested size is 4 GB). A bigger UMA setting in the BIOS is the first thing to try.

## What exists to build on
| Piece | Licence | Use |
|---|---|---|
| `AnathemaRadeonProbe` (this repo, PR 252) | MIT | read-only inventory and one-page DMA check; first native boot |
| Shrewdzl/strix-point-radeon-macos `kernel/PhxBringup`, `userspace/mesboot,fwplan,phxctl`, `common/` | MIT or GPL-2.0-only | PSP firmware load, GART, MES, rings, fences; the only Strix Point core driver that is claimed to have run. Verified on one other laptop only. |
| same repo `kernel/PhxAccel`, `userspace/NVMTLDriver` | PolyForm Noncommercial | **not used**, not copied |
| Mesa RADV with Darwin patches (`userspace/mesa-patches`, Cobalt64) | MIT | Vulkan on the core driver |
| summythq/anathema PR 323 (`tools/m27/metal`) | MIT, clean-room | Metal on Vulkan; tested on Venus and lavapipe in QEMU, never on a Radeon |
| AMD firmware (`linux-firmware`, tag 20260916) | AMD binary licence | downloaded, never committed |

## Steps
Each has a check. **[host]** runs on this PC or in WSL; **[boot]** needs the laptop booted natively from the new stick.

1. **Read-only probe on the laptop** [boot]. Stick carries `M27_ZENBOOK_PROBES=1` with `anradeonprobe=1`, later the DMA build
   (`RADEON_DMA_DIAGNOSTIC=1`, `anradeondmacheck=1`). Check: log lines with PCI config dump and BAR sizes; DMA check says
   `idle-ring-sync-and-cleanup-ok` or why not (`no-device-mapper` would mean the 880M has no IOMMU mapper under macOS, which
   changes how DMA is addressed).
2. **Core driver builds and links here** [host]. DONE for PhxBringup 1.0.83: `tools/m27/r273/radeon/phx_link_check.sh` compiles
   it with the portable toolchain, links it with `anathema-kextld` (300,520 bytes) and finds all 401 imports in the 26C60 kernel
   and IOPCIFamily. This proves symbols only.
3. **Import the core under its MIT licence with notices** [host]. Copy the MIT parts into `tools/m27/kext/AnathemaRadeon/`,
   keep copyright headers, add to `THIRD_PARTY.md`. Check: builds in the stick recipe behind a new opt-in (`M27_RADEON=1`); nothing
   from the noncommercial parts. Keep it unloaded unless `anradeon=1`.
4. **Firmware pin and fetch** [host]. Fetch the ten linux-firmware files by pinned commit and SHA-256, check with the existing
   `inspect_firmware.py`. Check: hashes match, headers parse. Firmware never committed.
5. **Safe first bring-up: PSP rings, firmware load, stop** [boot]. No GART, no MES, no display. Check: PSP answers each command
   with status 0 and the log says so. A wrong write can hang the laptop. Do it only after step 1, with a watchdog reboot.
6. **One verified GPU write** [boot]. Run the fixed 13-dword packet from `radeon_owned_queue_words.h` through a compute queue and
   read the word back. Check: `QueueProbe::Passed` logged. This is the line that decides whether the rest is worth doing.
7. **RADV Vulkan on it** [host build, boot test]. Build Mesa with the Darwin patches on a Mac or with the cross toolchain, run
   `vulkaninfo` and a compute test. Check: device listed, compute sample result correct.
8. **Metal layer** [boot]. Build PR 323's bundle (`tools/m27/metal/build-macos.sh`) and run its `mtltest` against the RADV ICD.
   Check: 39/39 cases pass, as it does on Venus. Metal 4 and WindowServer come after.
9. **Desktop on the GPU** [boot]. Only with `anametal=1` for chosen apps first; WindowServer last.

Steps 1, 5, 6, 8 and 9 need a native boot; 3, 4 and parts of 7 can be done here now.

## Risks to say plainly
- The third-party driver was verified on a different laptop (4 GB UMA, different panel). This laptop has 512 MB UMA by default.
- Display takeover is not planned: the firmware framebuffer stays until steps 1 to 8 pass.
- Upstream reviewers on PR 252 asked for a config-space dump and a second look at the IOMMU mapping teardown; step 1 answers the first.

## Testing without the laptop: QEMU virtio-gpu
Steps 7 to 9 can be rehearsed in QEMU with virtio-gpu (Venus or VirGL on the host GPU, or lavapipe): this is how PR 323 was tested
(39/39 on both). It checks the Metal layer, the shader translator and the desktop gate, **not** the Radeon driver, firmware or
DMA path: those only run on the laptop. WSL here has `qemu-system-x86_64`, `/dev/kvm` and a `/dev/dri/renderD128` node.
Existing host harness: `tools/m27/r273/virtio_gpu_qtest.py` (diskless). A full guest needs a stick built with PR 320/322/324.

## Firmware check, 2026-12-18
Ten files from linux-firmware tag 20260916 (gitlab.com raw, 1.9 MB in all, kept outside the repo in WSL `~/zenbook-gpu/fw`) match the
SHA-256 list of the third-party `fetch-amdgpu-fw.sh`. That shows they are the files that script pins, not that AMD published those
hashes. `inspect_firmware.py` parses the six GC headers but reports `crc_matches_payload=False` for all of them: its CRC range is
not the one AMD's header uses. Checked: the header crc covers everything after the 32-byte common header. The script now reports `crc_matches_after_header`, true for pfp, me, mec, mes_2 and mes1; false for rlc (header v2.3), which has a different layout and is not yet explained.

## First native probe, 2026-12-18 (4-core boot, `anradeonprobe=2`)
1002:150e subsystem 1043:1df3 rev c4, class 038000. Command 0006 (memory and bus master already on, left by the firmware).
BAR0 0x8000000c (64-bit prefetchable, the 256 MB aperture at 0x8000000000), BAR2 0x9080000c (64-bit prefetchable, 2 MB
doorbells at 0x90800000), BAR5 0xdc100000 (32-bit, 512 KB registers); Windows placed BAR2 and BAR5 elsewhere, so the addresses are
not fixed. Capabilities: power management at 50, PCIe at 64 (trained 16 GT/s x16, as the internal link always reports), MSI at a0
(64-bit, 4 vectors), MSI-X at c0 (4 vectors), vendor at 48. `iommu-parent` absent, with `dart=0` in the boot args.
- BAR layout matches what PhxBringup maps (BAR0 aperture, BAR2 doorbells, BAR5 registers). Step 3's assumption holds.
- No IOMMU mapper: the GPU is addressed by plain physical addresses, which is what PhxBringup does (physically contiguous buffers
  below 2^47). So this is not a blocker. It makes the probe's DMA check (`radeon_iokit_scratch_dma.cpp`) pointless: it returns
  `no-device-mapper` by design. Skip it; the proof is the verified GPU write (step 6). Unknown: whether the firmware left AMD-Vi
  (IVRS table present) enabled with tables that block the GPU; the first write to system memory answers that.
- Next probe level: `anradeonprobe=3` adds the extended config space and, from BAR5, the three MMHUB framebuffer registers (VRAM
  base, top and offset: the UMA size). Read-only; maps BAR5 only.

## Second native probe (6-core boot, `anradeonprobe=3`)
BAR5 mapped (524,288 bytes) and answered. MMHUB FB_LOCATION_BASE 0x8000 and TOP 0x801f, in 16 MiB units: base 0x8000000000 (equals BAR0's
address, so the register map and unit are right) and 0x20 units = **512 MiB of VRAM carve-out**, the BIOS UMA setting. FB_OFFSET 0x660
means the carve-out sits at system physical 0x660000000. Extended config space: Secondary PCIe, ACS, ATS, PRI and PASID capabilities
(0x270..0x2d0), nothing else; ATS/PRI/PASID are IOMMU-facing features, unused without a mapper.
The third-party bring-up script needs `FB_SIZE >= 0x20000000`: 512 MiB passes with nothing to spare (its TMR would sit at 0x16000000,
ends at 0x1e900000). Raise the UMA size in the BIOS if it offers one; it is untested at 512 MiB either way.
Open for step 5: the upstream userspace tools (`phxctl`, `fwplan`, `mesboot`) link IOKit and CoreFoundation, and the SDK here has only
Kernel.framework. They must be cross-built the way PR 323 builds its macOS bundle, or the firmware load must move into the kext.

## Firmware tools and payload (host only), 2026-12-18
`tools/m27/r273/radeon/userspace/`: `build.sh` cross-builds `phxctl` (22 KB) and `mesboot` (195 KB) without the SDK;
`stage_gpu_payload.sh` stages `/Users/Shared/gpu` (15 files: firmware, tools, `bringup5.sh`). The reference `fwplan` ran natively on
the pinned files: 17 PSP load entries, all within `bringup5.sh`'s slot sizes. Not yet in the stick recipe (stick writes wait for
the person). Not run on macOS: whether the tools talk to our kext (`PhxBringup` user client) is the step-5 boot test.

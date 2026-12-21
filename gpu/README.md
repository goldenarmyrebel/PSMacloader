# gpu/: graphics, Metal and audio code from Anathema (Zenbook S16 beta 1)

Imported from the Anathema Zenbook S16 beta 1 branch (`beta/zenbook-s16`, tag `zenbook-s16-beta1`), MIT, see
`LICENSE-MIT` and `THIRD_PARTY.md`. Original paths were `tools/m27/...`.

| Dir | What it is |
|---|---|
| `kext/AnathemaRadeon` | amdgpu port for macOS (FreeBSD drm-kmod + LinuxKPI shims), DCN 3.5 display, VCN, PSP/GFX bring-up for Strix Point |
| `kext/AnathemaRadeonProbe` | earlier probe and queue-test kext |
| `kext/AnathemaFB` | boot framebuffer / scanout kext (also a virtio-gpu backend) |
| `kext/AnathemaAccel` | IOAccelerator glue that Metal talks to |
| `kext/AnathemaHDA` | Intel HD Audio controller driver and OpenBSD azalia codec code |
| `metal/` | `libanametal`, the Metal runtime over Vulkan/Radeon, and the air2spv shader translator |
| `vcn-probe/` | VCN video-decode test programs |
| `r273/radeon/` | GPU probe tools and staging scripts |
| `docs/` | GPU plans and test notes from Anathema |

## Read this before expecting anything on a PS5

- **None of this targets the PS5 GPU.** It is written for the Zenbook's Radeon 880M (Strix Point, RDNA 3.5, GC 11.5.0,
  DCN 3.5, VCN 4.0.5). The PS5 has RDNA 2 "Oberon" (GC 10.x family, DCN 2.01), a different generation. The
  register headers, firmware names (`gc_11_5_0_*`, `psp_14_0_0_*`, `vcn_4_0_5`), PSP/MES/IMU bring-up, and the DCN 3.5
  display code do not apply.
- **HDMI/DP audio is not in here.** `AnathemaHDA` drives the Zenbook's analog codec. Its own README lists HDMI/DisplayPort
  audio as "Not done" (it needs the graphics driver to power the display codec). The Zenbook HDMI audio function
  (1002:1640) was never driven. On the PS5, PSWloader's firmware already brings up HDMI video (`firmware/dcn201-*`,
  `firmware/hdmi-*`) and the Linux side has PS5 HDMI audio, which is the better reference.
- **Not imported:** AMD/Cirrus/MediaTek firmware blobs (the build fetches them from linux-firmware; redistribution needs the
  LICENSE files), Apple binaries (KDK kernel/kexts), and built kexts or images. The repo these came from is private.
  The sources here are all MIT or BSD files with their headers kept, none of them Apple code.

## What a PS5 port would need

1. A PS5 GPU identification and probe path: PCI 1002:13xx Oberon/Cyan Skillfish family, GC 10.1.x (the Linux amdgpu patches in
   `ps5-linux-patches`), with Sony's firmware state: the console leaves the GPU initialised, its microcode loaded and the
   framebuffer in a VRAM carve-out, and the SMU/MP1 must never be messaged.
2. Display: reuse PSWloader's DCN 2.01 scanout from `firmware/` for a boot framebuffer; macOS (Monterey prior art) needed the
   framebuffer inside a GPU BAR.
3. Acceleration: macOS 27 has no AMD kexts, so `AnathemaAccel` + `libanametal` would need an RDNA 2 command-processor
   back end (GFX 10.1 ring, SDMA 5.x) from scratch.
4. HDMI audio: an HDMI codec (azalia) path on the PS5's HD-audio function, once the display is powered by our own code.

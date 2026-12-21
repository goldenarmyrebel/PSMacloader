# Zenbook Radeon 880M acceptance probe

No installer and no kernel or graphics configuration changes. The probe enumerates Metal devices,
walks each registry object to a PCI parent, and runs only on a unique 1002:150e / 1043:1df3 match.
The compute shader overwrites 256 sentinel words. A full-screen triangle reads
those words in the fragment shader and draws a private 64 × 4 RGBA8Uint texture.
A blit copies that texture to a separate shared buffer. The CPU checks every
word and every channel after the command completes. Exact output and valid Metal GPU times are
all needed to pass. A missing device, ambiguous device, or missing timing does not count as success.
This does not validate WindowServer, the internal panel, brightness, video decoding or suspend.

The manual Metal probe workflow builds the Intel executable on macOS without
running it. Alternatively, compile with an Apple macOS SDK and run after native boot.
```sh
xcrun --sdk macosx clang -arch x86_64 -mmacosx-version-min=12.0 -fobjc-arc -fblocks \
  -Wall -Wextra -Werror -framework Foundation -framework Metal -framework IOKit \
  radeon880m_metal_probe.m -o radeon880m_metal_probe
./radeon880m_metal_probe
```

For a single QEMU VirtIO GPU use `./radeon880m_metal_probe --virtio`. This selects
1af4:1050 / 1af4:1100 exclusively. Exit 4 means no unique matching Metal device.
The software display pipe does not implement a Metal provider. Successful
readback on a virtual GPU alone cannot establish physical Radeon execution.

Portable fixture:
```sh
clang -std=c17 -Wall -Wextra -Werror -fsanitize=address,undefined \
  test_radeon880m_probe_core.c -o /tmp/test_radeon880m_probe_core
/tmp/test_radeon880m_probe_core
```

Fixture success alone says nothing about GPU support. This source contains no third-party driver code.

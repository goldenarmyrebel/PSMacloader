# AnathemaRadeonProbe: native 880M bring-up, not a complete accelerator

Explicitly opt in with anradeonprobe=1 (identity line) or 2 (also the 256-byte config dump, BARs, capability list and PCIe link, read-only) only when testing a collection built with this bundle.
The kext logs a strictly matched ASUS UM5606WA device (1002:150e, 1043:1df3, c4, 038000)
and then returns no match. No BAR mapping, bus mastering, MMIO, firmware loading, GPU queue,
or display takeover occurs. Leave it out of release boot images pending native review.

radeon_queue_probe.h is an offline-tested contract for a future native backend. It owns one
test buffer and accepts no caller addresses or command stream. A failed or uncertain submit
must not free memory still owned by the device. Report completion and correct readback
separately from registration. No actual GPU packet or hardware backend is included.

Portable fixtures: run with a C++17 compiler and sanitizers:
```sh
clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
  test_radeon_queue_probe.cpp -o /tmp/test_radeon_queue_probe
/tmp/test_radeon_queue_probe
```

Next: once the Zenbook boots natively, confirm the inventory log and scanout; build a real
firmware, memory and command-queue backend against public AMD documentation and audited
compatible sources. Verify the native scratch-buffer operation before wiring any Metal or
WindowServer integration. The private VM staging code checks all four
CPU backing pages before synchronization. This does not confirm GPU visibility.
Run test_radeon_private_vm_image.cpp with the same host flags to check corruption
and short copies. The default probe does not stage page tables or submit work.

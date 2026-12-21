# GPU bring-up userspace payload

`phxctl` and `mesboot` come from the third-party Strix Point reference (MIT option; `kernel/PhxAccel` and `userspace/NVMTLDriver`
there are noncommercial and are not used). `build.sh` cross-builds both on Linux for macOS x86_64 with no SDK (clang, ld64.lld,
the libc headers in `tools/m27/aot/rt/sdkfree`, and the small IOKit/CoreFoundation declarations in `shim/`). The `.tbd` stubs are
generated from what the objects import. Verified here only to the extent that both build and link, and `llvm-objdump` shows the
expected three libraries (libSystem, IOKit, CoreFoundation). Nothing has run on macOS.

`stage_gpu_payload.sh` lays out `/Users/Shared/gpu/...` (the layout the reference `bringup5.sh` expects) as a directory tree;
it writes to no disk. The firmware is checked against `fw.sha256` (pinned linux-firmware 20260916). The reference `fwplan` is C++
and needs libc++, so the staged `fwplan` is a shell script that checks the hashes and prints `fwplan.expected`, which the reference
`fwplan` produced natively for these exact files (17 firmware entries for the PSP; every one fits the script's slot sizes).

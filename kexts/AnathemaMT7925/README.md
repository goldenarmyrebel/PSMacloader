# AnathemaMT7925

MT7925 (14c3:7925) Wi-Fi bring-up for the Zenbook S16, in parts that can be tested without the card:
`mt7925_hw.h` (address map and remap, WFSYS reset, DMA disable and enable), `mt7925_rings.h` (descriptors and rings),
`mt7925_mcu.h` (command frames and answers), `mt7925_bringup.h` (the order of the first steps). Ported from Linux 6.18.67 (ISC), see
`THIRD_PARTY.md`. Each has a host test: `clang++ -std=gnu++17 -fsanitize=address,undefined test_mt7925_hw.cpp -o /tmp/t && /tmp/t`.

The kext `AnathemaMT7925.cpp` does nothing unless booted with `anmt7925bringup=1` or `2` (see the file). It loads no firmware and joins
no network. **None of it has run on the card.** Plan and status: `docs/zenbook-mt7925-scope.md`.

# AnathemaMT7925Probe

Step 1 of `docs/zenbook-mt7925-scope.md`: what the Zenbook's MT7925 Wi-Fi card (14c3:7925) says about itself. It never claims
the card, powers it, enables bus mastering or writes a chip register. Boot-arg `anmt7925probe=1`: config space only.
`anmt7925probe=2`: also turns memory space on (one write to the PCI command register) and reads 17 dwords of BAR0.
Read the lines starting `AnathemaMT7925Probe:` in the kernel log (`serial=3`, or `log show`). Nothing here has run on the card.

Host test: `clang++ -std=gnu++17 -o /tmp/t test_mt7925_pci.cpp && /tmp/t`. Kext: `./build.sh` (a Mac with the SDK).

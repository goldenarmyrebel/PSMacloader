# MT7925 transport check

Build this diagnostic separately with `bash build.sh`. It is excluded from the
normal image. In a diagnostic collection, `anmtprobe=1` allows the PCIe link
read on 14c3:7925 and one bounded Bluetooth interface GET_STATUS on
13d3:3608 configuration 1, interface 0. The USB interface must be available.
The probe closes it after the request. It never resets the controller or
downloads firmware. No pairing, HCI startup, Wi-Fi association or network
traffic is implemented. Verify actual kernel collection imports before boot.

Run the descriptor and PCI capability fixtures from the parent folder with
`clang++ -std=c++17 test_mediatek.cpp -o /tmp/test_mt && /tmp/test_mt`.

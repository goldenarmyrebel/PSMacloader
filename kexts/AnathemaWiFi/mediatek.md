# Zenbook MT7925 bring-up

The Zenbook identifies Wi-Fi as PCI 14c3:7925 and Bluetooth as USB 13d3:3608.
They require independent transport drivers. These are offline models for PCI
capability and USB HCI inspection, not probes wired into the kext. They do not
claim a device, connect to Wi-Fi, or pair Bluetooth. The upstream MT7921/7922
backend is unchanged and does not support MT7925.

Compile and run `test_mediatek.cpp` with C++17. From the repository root, run
`python3 tools/m27/drivers/wifi/mt7925_preflight.py DIR` to validate the pinned
patch and RAM pair locally. The firmware stays outside the repository.

Before enabling traffic, implement and verify read-only PCI and USB diagnostics on
hardware. Wi-Fi still needs firmware ownership, DMA rings, MCU download and
network integration. Bluetooth still needs controller firmware setup, HCI
transport and a pairing and reconnect test.

The portable startup code is not yet connected to the kext. Build
`test_startup.cpp` with C++17 to exercise firmware transfer sequencing,
partial-transfer failures, HCI version and buffer-size replies, and malformed
events. `mt7925_download.h` expects verified inputs from the preflight step.
The caller owns the patch semaphore and must handle cleanup on any error.
`mt7925_hci.h` expects complete USB events, a timeout and disconnect handling
from a transport. Its Ready state only confirms the two HCI queries.

Offline Bluetooth USB integration uses mt7925_usb_startup.h to pair the event framer with the startup command state machine. Serialize all calls, keep one session object stable through its async callbacks, never reenter from an event callback, and cancel or drain USB requests before destroying the object. Each receive uses its captured connection generation; each command timeout or transfer failure uses its original connection and command token. An old completion, timeout or disconnect cannot advance or cancel a new session. This is not yet connected to any USB interface or enabled in the kext. Run test_usb_startup.cpp with C++17.

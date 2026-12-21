#pragma once
namespace anathema_radeon {
struct PciIdentity {
    unsigned vendor, device, subsystem_vendor, subsystem_device, revision, pci_class;
};
constexpr bool exact_zenbook(PciIdentity p) {
    return p.vendor == 0x1002 && p.device == 0x150e &&
           p.subsystem_vendor == 0x1043 && p.subsystem_device == 0x1df3 &&
           p.revision == 0xc4 && p.pci_class == 0x038000;
}
}

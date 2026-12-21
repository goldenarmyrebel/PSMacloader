// Standalone, opt-in diagnostics. Never start the MT7921 backend on 7925.
#include <IOKit/IOLib.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/usb/IOUSBHostDevice.h>
#include <IOKit/usb/IOUSBHostInterface.h>
#include <pexpert/pexpert.h>
#include "../mediatek.h"

class AnathemaMT7925Probe : public IOService {
    OSDeclareDefaultStructors(AnathemaMT7925Probe)
public:
    IOService *probe(IOService *, SInt32 *) override;
    bool start(IOService *) override;
};
OSDefineMetaClassAndStructors(AnathemaMT7925Probe, IOService)

IOService *AnathemaMT7925Probe::probe(IOService *provider, SInt32 *) {
    unsigned enabled = 0;
    if (!PE_parse_boot_argn("anmtprobe", &enabled, sizeof(enabled)) || enabled != 1) return nullptr;
    if (auto *pci = OSDynamicCast(IOPCIDevice, provider)) {
        if (pci->configRead32(0) != 0x792514c3 || pci->configRead16(0x0a) != 0x0280) return nullptr;
        mt7925::Transport link;
        if (mt7925::transport([pci](unsigned i) { return pci->configRead8(i); }, link))
            IOLog("MT7925: PCIe speed code %u x%u MSI@%x MSI-X@%x\n",
                  link.speed, link.lanes, link.msi, link.msix);
        else IOLog("MT7925: no valid PCIe link\n");
        return nullptr;
    }
    auto *intf = OSDynamicCast(IOUSBHostInterface, provider);
    auto *dev = intf ? intf->getDevice() : nullptr;
    auto *d = dev ? dev->getDeviceDescriptor() : nullptr;
    return d && d->idVendor == 0x13d3 && d->idProduct == 0x3608 ? this : nullptr;
}

bool AnathemaMT7925Probe::start(IOService *provider) {
    auto *intf = OSDynamicCast(IOUSBHostInterface, provider);
    if (!intf || !IOService::start(provider)) return false;
    if (!intf->open(this)) {
        IOLog("MT7925: Bluetooth interface busy or unavailable\n");
        return false;
    }
    const auto *cd = intf->getConfigurationDescriptor();
    const auto *id = intf->getInterfaceDescriptor();
    mt7925::HciEndpoints eps;
    const uintptr_t offset = uintptr_t(id) - uintptr_t(cd);
    if (cd && id && offset < cd->wTotalLength &&
        mt7925::active_hci(reinterpret_cast<const unsigned char *>(cd), cd->wTotalLength, offset, eps)) {
        // USB GET_STATUS, interface recipient. Do not reset or consume HCI events.
        StandardUSB::DeviceRequest request = {0x81, 0, 0, id->bInterfaceNumber, 2};
        uint16_t status = 0;
        uint32_t n = 0;
        IOReturn r = intf->deviceRequest(request, &status, n, 500);
        if (r == kIOReturnSuccess && n == 2)
            IOLog("MT7925: Bluetooth GET_STATUS %04x event %02x RX %02x TX %02x\n",
                  status, eps.events, eps.rx, eps.tx);
        else IOLog("MT7925: Bluetooth GET_STATUS failed %08x bytes %u\n", r, n);
    } else IOLog("MT7925: Bluetooth active descriptors rejected\n");
    intf->close(this);
    return false; // no persistent service, even on successful readback
}

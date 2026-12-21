#include <cassert>
#include <cstring>
using boolean_t = int;
struct IOService { virtual ~IOService() = default; };
struct IOPCIDevice : IOService {
    unsigned vendor = 0x1002, device = 0x150e, subvendor = 0x1043, subsystem = 0x1df3;
    unsigned revision = 0xc4, pciClass = 0x038000;
    unsigned configRead16(unsigned reg) {
        switch (reg) {
        case 0: return vendor;
        case 2: return device;
        case 0x2c: return subvendor;
        case 0x2e: return subsystem;
        default: assert(false); return 0;
        }
    }
    unsigned configRead8(unsigned reg) { assert(reg == 8); return revision; }
    unsigned configRead32(unsigned reg) { assert(reg == 8); return pciClass << 8 | revision; }
};
#define OSDynamicCast(T, value) dynamic_cast<T *>(value)
#include "DisplayProvider.h"
static unsigned flag;
static unsigned virtFlag;
extern "C" boolean_t PE_parse_boot_argn(const char *name, void *value, int size) {
    assert((!strcmp(name, "anzenpipe") || !strcmp(name, "anvirtpipe")) && size == sizeof(flag));
    unsigned selected = !strcmp(name, "anvirtpipe") ? virtFlag : flag;
    if (!selected) return false;
    memcpy(value, &selected, sizeof(selected));
    return true;
}
int main() {
    IOPCIDevice gpu;
    assert(!allowDisplayProvider(nullptr) && !allowDisplayProvider(&gpu));
    flag = 2;
    assert(!allowDisplayProvider(&gpu));
    flag = 1;
    assert(allowDisplayProvider(&gpu));
    unsigned *fields[] = {&gpu.vendor, &gpu.device, &gpu.subvendor, &gpu.subsystem,
                          &gpu.revision, &gpu.pciClass};
    for (auto *field : fields) {
        *field ^= 1;
        assert(!allowDisplayProvider(&gpu));
        *field ^= 1;
    }
    gpu.vendor = 0x1af4;
    gpu.device = 0x1050;
    gpu.subvendor = 0x1af4;
    gpu.subsystem = 0x1100;
    gpu.pciClass = 0x030000;
    assert(!allowDisplayProvider(&gpu));
    flag = 0;
    virtFlag = 1;
    assert(allowDisplayProvider(&gpu));
    gpu.pciClass = 0x038000;
    assert(!allowDisplayProvider(&gpu));
    gpu.pciClass = 0x030000;
    gpu.subsystem++;
    assert(!allowDisplayProvider(&gpu));
    gpu.vendor = 0x1234;
    gpu.device = 0x1111;
    assert(allowDisplayProvider(&gpu));
}

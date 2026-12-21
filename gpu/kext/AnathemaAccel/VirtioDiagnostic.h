#pragma once
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODMACommand.h>
#include "VirtioQueue.h"

namespace zenvirt {
struct MacIO {
    volatile uint8_t *bar;
    volatile uint32_t *page;
    IODMACommand *dma;
    volatile uint32_t *words(){return page;}
    uint8_t r8(unsigned n){return bar[n];}
    uint16_t r16(unsigned n){return *reinterpret_cast<volatile uint16_t *>(bar+n);}
    uint32_t r32(unsigned n){return *reinterpret_cast<volatile uint32_t *>(bar+n);}
    void w8(unsigned n,uint8_t v){bar[n]=v;}
    void w16(unsigned n,uint16_t v){*reinterpret_cast<volatile uint16_t *>(bar+n)=v;}
    void w32(unsigned n,uint32_t v){*reinterpret_cast<volatile uint32_t *>(bar+n)=v;}
    bool publish(){
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        return dma->synchronize(kIODirectionOut)==kIOReturnSuccess;
    }
    bool consume(){
        if (dma->synchronize(kIODirectionIn)!=kIOReturnSuccess) return false;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        return true;
    }
    void pause(){IOSleep(1);}
};

// Exclusive secondary QEMU adapter only. Never reset an initialized device.
inline void run(IOPCIDevice *pci,Layout l,IOMemoryMap *map) {
    auto *mem=IOBufferMemoryDescriptor::withOptions(kIODirectionInOut,4096,4096);
    if (!mem) { IOLog("zenvirt: page unavailable\n"); return; }
    auto *dma=IODMACommand::withSpecification(kIODMACommandOutputHost64,48,4096,
        IODMACommand::kMapped,4096,4096);
    bool attached=false,prepared=false,retain=false,started=false;
    do {
        if (!dma || !mem->getBytesNoCopy()) break;
        bzero(mem->getBytesNoCopy(),4096);
        if (dma->setMemoryDescriptor(mem,false)!=kIOReturnSuccess) break;
        attached=true;
        if (dma->prepare(0,4096)!=kIOReturnSuccess) break;
        prepared=true;
        IODMACommand::Segment64 seg{};
        UInt64 offset=0;
        UInt32 count=1;
        if (dma->gen64IOVMSegments(&offset,&seg,&count)!=kIOReturnSuccess ||
            count!=1 || offset!=4096 || seg.fLength!=4096 || !seg.fIOVMAddr ||
            (seg.fIOVMAddr&4095)) break;
        MacIO io{reinterpret_cast<volatile uint8_t *>(map->getVirtualAddress()),
            static_cast<volatile uint32_t *>(mem->getBytesNoCopy()),dma};
        if (io.r8(20)!=0) { IOLog("zenvirt: device in use\n"); break; }
        started=true;
        Queue<MacIO> q{io,seg.fIOVMAddr};
        bool ok=false;
        if (q.setup(l)) {
            pci->setBusMasterEnable(true);
            if (pci->configRead16(4)&4) ok=render(q,seg.fIOVMAddr+1024);
        }
        io.w8(20,0);
        for (unsigned i=0;i<250 && io.r8(20);i++) IOSleep(1);
        retain=io.r8(20)!=0;
        pci->setBusMasterEnable(false);
        IOLog("zenvirt: requests=%u pixels-and-teardown=%u reset=%u\n",q.seq,ok,!retain);
    } while(false);
    if (!started) IOLog("zenvirt: stopped before queue setup attached=%u prepared=%u\n",attached,prepared);
    if (retain || (prepared && dma->complete()!=kIOReturnSuccess) ||
        (attached && dma->clearMemoryDescriptor(false)!=kIOReturnSuccess)) {
        IOLog("zenvirt: retaining DMA backing after uncertain cleanup\n");
        return;
    }
    if (dma) dma->release();
    mem->release();
}
}

class AnathemaVirtioDiagnostic : public IOService {
    OSDeclareDefaultStructors(AnathemaVirtioDiagnostic)
public:
    IOService *probe(IOService *provider,SInt32 *) override {
        unsigned flag=0;
        auto *pci=OSDynamicCast(IOPCIDevice,provider);
        if (!pci || !PE_parse_boot_argn("anvirtcheck",&flag,sizeof flag) || flag!=1) return nullptr;
        IOLog("zenvirt: probe pci=%08x sub=%08x class=%08x\n",
              pci->configRead32(0),pci->configRead32(0x2c),pci->configRead32(8));
        if (pci->configRead32(0)!=0x10501af4 || pci->configRead32(0x2c)!=0x11001af4 ||
            (pci->configRead32(8)>>8)!=0x038000) return nullptr;
        return this;
    }
    bool start(IOService *provider) override {
        auto *pci=OSDynamicCast(IOPCIDevice,provider);
        zenvirt::Layout l{};
        if (!pci || !zenvirt::layout(*pci,l)) {
            IOLog("zenvirt: incompatible PCI capabilities\n");
            return false;
        }
        if (!pci->open(this)) { IOLog("zenvirt: exclusive open failed\n"); return false; }
        static unsigned attempted=0;
        if (__atomic_exchange_n(&attempted,1u,__ATOMIC_RELAXED)) {
            pci->close(this);
            return false;
        }
        auto command=pci->configRead16(4);
        if (!(command&4)) {
            if (!(command&2)) pci->setMemoryEnable(true);
            auto *map=pci->mapDeviceMemoryWithRegister(0x20,kIOMapInhibitCache);
            if (map && map->getLength()==16384 && map->getVirtualAddress() &&
                (pci->configRead16(4)&2)) zenvirt::run(pci,l,map);
            else IOLog("zenvirt: BAR4 unavailable\n");
            if (map) map->release();
            if (!(command&2)) pci->setMemoryEnable(false);
        } else IOLog("zenvirt: bus mastering already active, skipping\n");
        pci->close(this);
        return false;
    }
};
OSDefineMetaClassAndStructors(AnathemaVirtioDiagnostic,IOService)

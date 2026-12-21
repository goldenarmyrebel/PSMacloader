#pragma once
#include "VirtioRender.h"

namespace zenvirt {
// IO supplies ordered BAR access and coherent DMA storage. No packed rings,
// indirect descriptors, event index, MSI-X or concurrent requests.
template<class IO> struct Queue {
    IO &io;
    uint64_t dma;
    uint32_t bell = 0;
    uint16_t seq = 0;
    bool setup(Layout l) {
        if (!dma || (dma & 4095) || io.r8(20)) return false;
        io.w8(20,3);
        for (unsigned i=0;i<2;i++) {
            io.w32(0,i);
            if (!(io.r32(4)&1)) return false;
            io.w32(8,i);
            io.w32(12,1);
        }
        io.w8(20,11);
        if (io.r8(20)!=11) return false;
        io.w16(22,0);
        if (io.r16(24)<8 || io.r16(28)) return false;
        unsigned off=io.r16(30)*l.multiplier;
        if (off+2>l.span) return false;
        bell=l.notify+off;
        io.w16(24,8);
        for (unsigned i=0;i<3;i++) {
            uint64_t addr=dma+(i==0?0:i==1?128:160);
            io.w32(32+i*8,uint32_t(addr));
            io.w32(36+i*8,uint32_t(addr>>32));
        }
        io.w16(28,1);
        io.w8(20,15);
        return io.r8(20)==15;
    }
    bool send(uint32_t opcode,uint32_t ctx,const uint32_t *data,unsigned bytes) {
        if (bytes>232 || bytes%4 || (bytes && !data) || seq>=13) return false;
        unsigned n=seq++%8;
        unsigned length=opcode==0x100?408:24;
        auto *p=io.words();
        p[64]=opcode; p[65]=1; p[66]=seq; p[67]=0; p[68]=ctx; p[69]=0;
        for (unsigned i=0;i<bytes/4;i++) p[70+i]=data[i];
        for (unsigned i=0;i<6;i++) p[128+i]=0;
        p[0]=uint32_t(dma+256); p[1]=uint32_t(dma>>32); p[2]=24+bytes; p[3]=0x10001;
        p[4]=uint32_t(dma+512); p[5]=uint32_t(dma>>32); p[6]=length; p[7]=2;
        // Every available entry references head 0. Suppress interrupts.
        __atomic_thread_fence(__ATOMIC_RELEASE);
        p[32]=(uint32_t(seq)<<16)|1;
        if (!io.publish()) return false;
        io.w16(bell,0);
        for (unsigned poll=0;poll<250;poll++) {
            if (!io.consume()) return false;
            if ((p[40]>>16)==seq) {
                __atomic_thread_fence(__ATOMIC_ACQUIRE);
                return p[41+2*n]==0 && p[42+2*n]==length &&
                    p[128]==(opcode==0x100?0x1101u:0x1100u) &&
                    p[129]==1 && p[130]==seq && !p[131];
            }
            io.pause();
        }
        return false;
    }
    bool verify(uint32_t expected) {
        for (unsigned i=0;i<16;i++) if (io.words()[256+i]!=expected) return false;
        return true;
    }
};
}

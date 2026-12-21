#pragma once
#include <stdint.h>

// QEMU x86_64 only. Serialized split queue, one outstanding descriptor pair.
// Page offsets: descriptors 0, avail 128, used 160, request 256,
// response 512, render backing 1024. No pointers from userspace.
namespace zenvirt {
struct Layout { uint32_t common, notify, span, multiplier; };
template<class P> bool layout(P &pci, Layout &out) {
    unsigned next = pci.configRead8(0x34);
    uint64_t seen = 0;
    unsigned found = 0;
    while (next) {
        if (next < 64 || next > 252 || (next & 3)) return false;
        uint64_t bit = 1ULL << (next / 4);
        if (seen & bit) return false;
        seen |= bit;
        unsigned type = pci.configRead8(next+3);
        if (pci.configRead8(next) == 9 && (type == 1 || type == 2)) {
            unsigned len = pci.configRead8(next+2);
            if ((found & type) || len < (type == 1 ? 16u : 20u) ||
                next + len > 256 || pci.configRead8(next+4) != 4) return false;
            unsigned off = pci.configRead32(next+8), size = pci.configRead32(next+12);
            if ((off & 3) || off >= 16384 || size > 16384-off) return false;
            if (type == 1) {
                if (off || size < 56 || size > 4096) return false;
                out.common = off;
            } else {
                if (off != 12288 || size < 2) return false;
                out.notify = off;
                out.span = size;
                out.multiplier = pci.configRead32(next+16);
                if (out.multiplier != 4) return false;
            }
            found |= type;
        }
        next = pci.configRead8(next+1);
    }
    return found == 3;
}

template<class Queue> bool render(Queue &q, uint64_t backing) {
    const uint32_t ctx[18] = {3,0,0x6e657a};
    const uint32_t resource[] = {1,0};
    const uint32_t create[] = {1,2,1,2,4,4,1,1,0,0,0,0};
    const uint32_t attach[] = {1,1,uint32_t(backing),uint32_t(backing>>32),64,0};
    const uint32_t box[] = {0,0,0,4,4,1,0,0,1,0,16,0};
    constexpr uint32_t one = 0x3f800000;
    const uint32_t red[] = {76,0,0x50801,1,1,1,0,0,0x30005,1,0,1,
                            0x80007,4,one,0,0,one,0,0,0};
    const uint32_t green[] = {36,0,0x80007,4,0,one,0,one,0,0,0};
    return q.send(0x100,0,nullptr,0) &&
        q.send(0x200,1,ctx,sizeof ctx) && q.send(0x204,0,create,sizeof create) &&
        q.send(0x106,0,attach,sizeof attach) && q.send(0x202,1,resource,sizeof resource) &&
        q.send(0x207,1,red,sizeof red) && q.send(0x206,1,box,sizeof box) &&
        q.verify(0xffff0000) &&
        q.send(0x207,1,green,sizeof green) && q.send(0x206,1,box,sizeof box) &&
        q.verify(0xff00ff00) &&
        q.send(0x203,1,resource,sizeof resource) && q.send(0x201,1,nullptr,0) &&
        q.send(0x107,0,resource,sizeof resource) && q.send(0x102,0,resource,sizeof resource);
}
}

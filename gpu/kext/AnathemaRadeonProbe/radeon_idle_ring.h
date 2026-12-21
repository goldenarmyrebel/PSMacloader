#pragma once
#include <stdint.h>

namespace anathema_radeon {
// One uninstalled coherent page. Every 64-byte AQL packet starts INVALID.
// This must never be called on a running queue or a page visible to the GPU.
inline bool stage_idle_ring(void *page, uint64_t length) {
    if (!page || length!=4096 || (reinterpret_cast<uintptr_t>(page)&63)) return false;
    auto *bytes=static_cast<volatile uint8_t *>(page);
    for (unsigned i=0;i<4096;i++) bytes[i]=(i%64==0)?1:0;
    for (unsigned i=0;i<4096;i++) if (bytes[i]!=((i%64==0)?1:0)) return false;
    return true;
}
}

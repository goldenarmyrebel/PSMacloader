#include "radeon_idle_ring.h"
#include <cassert>
#include <cstring>
int main() {
    alignas(64) uint8_t storage[4160];
    std::memset(storage,0xcc,sizeof storage);
    using anathema_radeon::stage_idle_ring;
    assert(!stage_idle_ring(nullptr,4096));
    assert(!stage_idle_ring(storage+1,4096));
    assert(!stage_idle_ring(storage,4095));
    assert(!stage_idle_ring(storage,4160));
    for (auto b:storage) assert(b==0xcc);
    assert(stage_idle_ring(storage,4096));
    for (unsigned n=0;n<64;n++) {
        assert(storage[64*n]==1);
        for (unsigned j=1;j<64;j++) assert(!storage[64*n+j]);
    }
    for (unsigned i=4096;i<4160;i++) assert(storage[i]==0xcc);
}

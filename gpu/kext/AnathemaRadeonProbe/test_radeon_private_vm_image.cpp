#include "radeon_private_vm_image.h"
#include "radeon_private_scratch_leaf.h"
#include <cassert>
using namespace anathema_radeon;

int main() {
    constexpr uint64_t va = (255ull << 39) | (5ull << 30) | (511ull << 21) | (400ull << 12);
    constexpr uint64_t pages[4]{0x1000, 0x6000, 0x8000, 0x9000};
    constexpr uint64_t scratch = 0xa000;
    constexpr auto mode = PrivateVmMode::Gc11FourLevelNoTranslateFurther;
    PrivateVmImage image{};
    assert(stage_private_vm(mode, va, pages, scratch, image));
    assert(image.encoded_root == 0x1003 && image.leaf_index == 400);
    auto copy = image;
    assert(vm_page_matches(image, 0, copy.page[0], 4096));
    assert(!vm_page_matches(image, 4, copy.page[0], 4096));
    assert(!vm_page_matches(image, 0, nullptr, 4096));
    assert(!vm_page_matches(image, 0, copy.page[0], 4095));
    copy.page[3][511] = 1;
    assert(!vm_page_matches(image, 3, copy.page[3], 4096));
    const unsigned indices[]{255, 5, 511, 400};
    for (unsigned level = 0; level < 4; ++level)
        for (unsigned i = 0; i < 512; ++i)
            assert(image.page[level][i] ==
                   ((level < 3 && i == indices[level]) ? pages[level + 1] | 3 : 0));
    assert(stage_private_vm(mode, kGc11AddressLimit - 4096, pages, scratch, image));
    assert(image.leaf_index == 511 && image.page[0][511] == 0x6003);
    assert(!stage_private_vm(PrivateVmMode::Unknown, va, pages, scratch, image));
    for (const auto &p : image.page)
        for (const auto entry : p) assert(entry == 0);
    assert(image.encoded_root == 0);
    assert(!stage_private_vm(mode, va | 1, pages, scratch, image));
    assert(!stage_private_vm(mode, kGc11AddressLimit, pages, scratch, image));
    assert(!stage_private_vm(mode, va, pages, 0x6000, image));
    const uint64_t repeated[]{0x1000, 0x8000, 0x8000, 0x9000};
    assert(!stage_private_vm(mode, va, repeated, scratch, image));
    const uint64_t unaligned[]{0x1001, 0x6000, 0x8000, 0x9000};
    assert(!stage_private_vm(mode, va, unaligned, scratch, image));
    const uint64_t too_high[]{0x1000, 0x6000, 0x8000, kGc11AddressLimit};
    assert(!stage_private_vm(mode, va, too_high, scratch, image));
    assert(image.encoded_root == 0);
}

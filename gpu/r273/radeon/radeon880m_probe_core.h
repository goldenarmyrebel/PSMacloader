#ifndef ANATHEMA_RADEON880M_PROBE_CORE_H
#define ANATHEMA_RADEON880M_PROBE_CORE_H
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t vendor, device, subvendor, subsystem;
} PciId;

static inline bool zenbook(PciId p)
{
    return p.vendor == 0x1002 && p.device == 0x150e &&
           p.subvendor == 0x1043 && p.subsystem == 0x1df3;
}

static inline bool virtio_vga(PciId p)
{
    return p.vendor == 0x1af4 && p.device == 0x1050 &&
           p.subvendor == 0x1af4 && p.subsystem == 0x1100;
}

static inline uint32_t probe_expected(uint32_t index)
{
    return (UINT32_C(0x13579bdf) ^ (index * UINT32_C(2654435761))) + index;
}

enum { probe_width = 64, probe_height = 4, probe_pixels = probe_width * probe_height };

static inline size_t first_bad_pixel(const uint8_t *rgba)
{
    for (size_t i = 0; i < probe_pixels; ++i) {
        uint32_t value = probe_expected((uint32_t)i);
        for (unsigned c = 0; c < 4; ++c)
            if (rgba[4 * i + c] != (uint8_t)(value >> (8 * c)))
                return i;
    }
    return probe_pixels;
}

static inline bool valid_gpu_clock(double start, double end)
{
    return isfinite(start) && isfinite(end) && start > 0.0 && end > start;
}

static inline size_t first_bad_word(const uint32_t *words, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        if (words[i] != probe_expected((uint32_t)i))
            return i;
    return count;
}
#endif

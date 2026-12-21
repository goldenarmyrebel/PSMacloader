#pragma once

// Callers supply non-overlapping mappings and cached shadow storage of dstPitch * height.
// Validate the entire copy before changing any pixels. Never read back write-combined VRAM.
static inline uint64_t presentRows(uint8_t *dst, uint64_t dstLen, uint32_t dstPitch,
                                   uint32_t width, uint32_t height, uint8_t *shadow,
                                   bool &valid, const uint8_t *src, uint64_t srcLen,
                                   uint32_t offset, uint32_t srcPitch, uint32_t w, uint32_t h)
{
    const uint32_t rows = h < height ? h : height;
    const uint64_t bytes = (uint64_t)(w < width ? w : width) * 4;
    if (!src || !dst || !rows || !bytes || bytes > srcPitch || (uint64_t)width * 4 > dstPitch ||
        (uint64_t)height * dstPitch > dstLen || offset > srcLen ||
        (uint64_t)(rows - 1) * srcPitch + bytes > srcLen - offset) {
        valid = false;
        return 0;
    }
    src += offset;
    uint64_t wrote = 0;
    for (uint32_t y = 0; y < rows; ++y) {
        auto *s = src + (uint64_t)y * srcPitch;
        auto *d = dst + (uint64_t)y * dstPitch;
        auto *r = shadow ? shadow + (uint64_t)y * dstPitch : nullptr;
        if (!r || !valid) {
            memcpy(d, s, bytes);
            if (r) memcpy(r, s, bytes);
            wrote += bytes;
            continue;
        }
        // Skip unchanged rows in one comparison. Only subdivide changed rows.
        if (!memcmp(r, s, bytes)) continue;
        for (uint64_t x = 0; x < bytes; x += 256) {
            const auto n = bytes - x < 256 ? bytes - x : 256;
            if (!memcmp(r + x, s + x, n)) continue;
            memcpy(d + x, s + x, n);
            memcpy(r + x, s + x, n);
            wrote += n;
        }
    }
    valid = shadow && rows == height && w >= width;
    return wrote;
}

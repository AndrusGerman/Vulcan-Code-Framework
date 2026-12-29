#pragma once

// Keep the spatial pointer grid raster-ordered. Only permute its backing
// MB_MODE_INFO slots. Each aligned 128x128 tile owns 32x32 independent
// cells; the first 64 represent all possible 16x16-aligned origins,
// and the first 256 cover all 8x8-aligned origins.
static inline unsigned vkcf_mi_tile_slot(unsigned stride, unsigned row, unsigned col) {
    const unsigned base = (row & ~31u) * stride + ((col & ~31u) << 5);
    const unsigned low = ((row & 1u) << 9) | ((col & 1u) << 8);
    const unsigned next = ((row & 2u) << 6) | ((col & 2u) << 5);
    const unsigned origin = ((row & 28u) << 1) | ((col & 28u) >> 2);
    return base + (low | next | origin);
}

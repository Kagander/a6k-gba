#include "scale.h"

#include <string.h>

#include "frontend.h"

static const struct { int w, h, yrep; } k_modes[FE_SCALE_COUNT] = {
    { 540, 480, 3 },   // aspect: 4 source pixels -> 9 output pixels
    { 480, 320, 2 },   // integer
    { 640, 480, 3 },   // stretch: 3 -> 8
};

static uint16_t s_cols[FE_SCALE_COUNT][FE_OUT_W];   // output column -> source column
static int s_ready;

static void build_tables(void)
{
    for (int m = 0; m < FE_SCALE_COUNT; m++)
        for (int x = 0; x < k_modes[m].w; x++)
            // Nearest neighbour, sampling at each output pixel's centre.
            s_cols[m][x] = (uint16_t)(((2 * x + 1) * FE_W) / (2 * k_modes[m].w));
    s_ready = 1;
}

void fe_scale_rect(int mode, int *x, int *y, int *w, int *h)
{
    if (mode < 0 || mode >= FE_SCALE_COUNT) mode = FE_SCALE_ASPECT;
    *w = k_modes[mode].w;
    *h = k_modes[mode].h;
    *x = (FE_OUT_W - *w) / 2;
    *y = (FE_OUT_H - *h) / 2;
}

void fe_scale(const uint16_t *src, unsigned src_pitch, uint16_t *dst, unsigned dst_pitch, int mode)
{
    int x0, y0, w, h;
    if (!s_ready) build_tables();
    fe_scale_rect(mode, &x0, &y0, &w, &h);
    if (mode < 0 || mode >= FE_SCALE_COUNT) mode = FE_SCALE_ASPECT;
    const uint16_t *cols = s_cols[mode];
    const int yrep = k_modes[mode].yrep;

    for (int sy = 0; sy < FE_H; sy++) {
        const uint16_t *s = src + (size_t)sy * src_pitch;
        uint16_t *d = dst + (size_t)(y0 + sy * yrep) * dst_pitch + x0;
        if (mode == FE_SCALE_INTEGER) {
            uint32_t *d32 = (uint32_t *)d;   // x0 = 80: 4-byte aligned
            for (int x = 0; x < FE_W; x++) d32[x] = s[x] * 0x00010001u;
        } else {
            for (int x = 0; x < w; x++) d[x] = s[cols[x]];
        }
        for (int r = 1; r < yrep; r++) memcpy(d + (size_t)r * dst_pitch, d, (size_t)w * 2);
    }
}

void fe_scale_fill_bars(uint16_t *dst, unsigned dst_pitch, int mode, uint16_t color)
{
    int x0, y0, w, h;
    fe_scale_rect(mode, &x0, &y0, &w, &h);
    for (int y = 0; y < FE_OUT_H; y++) {
        uint16_t *row = dst + (size_t)y * dst_pitch;
        if (y < y0 || y >= y0 + h) {
            for (int x = 0; x < FE_OUT_W; x++) row[x] = color;
        } else {
            for (int x = 0; x < x0; x++) row[x] = color;
            for (int x = x0 + w; x < FE_OUT_W; x++) row[x] = color;
        }
    }
}

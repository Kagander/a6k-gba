// Scales a 240x160 RGB565 frame onto the camera's 640x480 RGB565 panel.
#ifndef GBACAM_SCALE_H
#define GBACAM_SCALE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FE_OUT_W 640
#define FE_OUT_H 480

enum fe_scale_mode {
    // 540x480: correct 3:2 picture if a panel pixel is 4/3 as wide as it is high
    // (x 2.25, y 3). The default.
    FE_SCALE_ASPECT = 0,
    FE_SCALE_INTEGER = 1,   // 480x320, x 2 both ways: sharpest, smaller
    FE_SCALE_STRETCH = 2,   // 640x480, fills the panel
    FE_SCALE_COUNT
};

// Where the picture lands in the 640x480 output.
void fe_scale_rect(int mode, int *x, int *y, int *w, int *h);

// Writes only the picture area; dst_pitch is in pixels.
void fe_scale(const uint16_t *src, unsigned src_pitch, uint16_t *dst, unsigned dst_pitch, int mode);

// Fills everything outside the picture area with color (once per buffer is enough).
void fe_scale_fill_bars(uint16_t *dst, unsigned dst_pitch, int mode, uint16_t color);

#ifdef __cplusplus
}
#endif

#endif

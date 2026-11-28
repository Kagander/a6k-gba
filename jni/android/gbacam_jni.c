// JNI side of the Phase 0 test app: draws the test pattern straight into an RGB565 bitmap
// (the same path the emulator core's frames will take) and runs the platform probes.
#include <jni.h>
#include <android/bitmap.h>
#include <android/log.h>
#include <stdint.h>
#include <string.h>

#include "probe.h"

#define TAG "gbacam"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)

#define JNIFN(name) Java_com_a6kgba_GbaActivity_##name

#define W 640
#define H 480

static inline uint16_t rgb565(int r, int g, int b)
{
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static uint16_t s_static[W * H];
static int s_static_ready;

static void rect_outline(int x0, int y0, int x1, int y1, uint16_t c)
{
    for (int x = x0; x <= x1; x++) { s_static[y0 * W + x] = c; s_static[y1 * W + x] = c; }
    for (int y = y0; y <= y1; y++) { s_static[y * W + x0] = c; s_static[y * W + x1] = c; }
}

// Ellipse ring with radii rx, ry (pixels), about 2 pixels thick.
static void ring(int cx, int cy, double rx, double ry, uint16_t c)
{
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            double dx = (x - cx) / rx, dy = (y - cy) / ry;
            double d = dx * dx + dy * dy;
            double t = 2.0 / (ry < rx ? ry : rx);   // relative thickness
            if (d > 1.0 - t && d < 1.0 + t) s_static[y * W + x] = c;
        }
    }
}

static void build_static(void)
{
    static const uint8_t bars[8][3] = {
        {255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0},
        {255, 0, 255}, {255, 0, 0}, {0, 0, 255}, {0, 0, 0},
    };
    for (int i = 0; i < W * H; i++) s_static[i] = rgb565(40, 40, 40);

    // Colour bars across the top.
    for (int y = 0; y < 60; y++)
        for (int x = 0; x < W; x++) {
            const uint8_t *c = bars[x * 8 / W];
            s_static[y * W + x] = rgb565(c[0], c[1], c[2]);
        }

    // Red, green and blue ramps: show 565 banding and channel order.
    for (int y = 400; y < 440; y++)
        for (int x = 0; x < W; x++) {
            int v = x * 255 / (W - 1), band = (y - 400) / 14;
            s_static[y * W + x] = band == 0 ? rgb565(v, 0, 0) : band == 1 ? rgb565(0, v, 0) : rgb565(0, 0, v);
        }

    // Frames of the planned scaling modes: aspect 540x480 (yellow), integer 480x320 (cyan).
    rect_outline((W - 540) / 2, 0, (W + 540) / 2 - 1, H - 1, rgb565(255, 220, 0));
    rect_outline((W - 480) / 2, (H - 320) / 2, (W + 480) / 2 - 1, (H + 320) / 2 - 1, rgb565(0, 200, 255));

    // Grey: round in pixels. White: round if a pixel is 4/3 as wide as it is high,
    // which is how the emulator shows the panel. On a real camera, the one that looks
    // round tells the pixel shape.
    ring(W / 2, 240, 150, 150, rgb565(128, 128, 128));
    ring(W / 2, 240, 150 * 3.0 / 4.0, 150, rgb565(255, 255, 255));

    s_static_ready = 1;
}

JNIEXPORT void JNICALL JNIFN(nativeDrawPattern)(JNIEnv *env, jobject thiz, jobject bmp, jint frame)
{
    AndroidBitmapInfo info;
    void *pixels;
    if (!s_static_ready) build_static();
    if (AndroidBitmap_getInfo(env, bmp, &info) < 0 || info.format != ANDROID_BITMAP_FORMAT_RGB_565
        || info.width != W || info.height != H)
        return;
    if (AndroidBitmap_lockPixels(env, bmp, &pixels) < 0) return;

    for (int y = 0; y < H; y++)
        memcpy((char *)pixels + (size_t)y * info.stride, s_static + y * W, W * 2);

    // A block that moves one step per frame along the bottom: shows that frames advance
    // and whether any are dropped or torn.
    int bx = (frame * 4) % (W - 16);
    for (int y = 448; y < 464; y++) {
        uint16_t *row = (uint16_t *)((char *)pixels + (size_t)y * info.stride);
        for (int x = bx; x < bx + 16; x++) row[x] = rgb565(255, 80, 0);
    }
    AndroidBitmap_unlockPixels(env, bmp);
}

JNIEXPORT jstring JNICALL JNIFN(nativeProbe)(JNIEnv *env, jobject thiz)
{
    char buf[512];
    probe_run(buf, sizeof buf);
    LOGI("probe: %s", buf);
    return (*env)->NewStringUTF(env, buf);
}

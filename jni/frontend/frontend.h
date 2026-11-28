// Minimal libretro frontend for one statically linked GBA core.
// Portable C: no Android headers here. Used by the camera app (jni/android) and by the
// host test runner (host/gbarun.c). Not thread-safe: call everything from one thread.
#ifndef GBACAM_FRONTEND_H
#define GBACAM_FRONTEND_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FE_W 240
#define FE_H 160

// GBA buttons, as bits of the mask given to fe_set_buttons (libretro joypad ids).
enum {
    FE_B = 1 << 0, FE_SELECT = 1 << 2, FE_START = 1 << 3,
    FE_UP = 1 << 4, FE_DOWN = 1 << 5, FE_LEFT = 1 << 6, FE_RIGHT = 1 << 7,
    FE_A = 1 << 8, FE_L = 1 << 10, FE_R = 1 << 11,
};

enum fe_log_level { FE_DEBUG, FE_INFO, FE_WARN, FE_ERROR };
typedef void (*fe_log_fn)(int level, const char *msg);

typedef struct {
    const char *system_dir;   // gba_bios.bin is looked for here (bios = "auto")
    const char *save_dir;     // <rom name>.sav and states go here
    fe_log_fn log;            // may be NULL
    const char *bios;         // "auto" (file if present, else built-in) or "builtin"
    int frameskip;            // 0 = render every frame, n > 0 = render one frame in n + 1,
                              // -1 = the caller decides per frame with fe_set_skip
    unsigned sound_rate;      // 0 = core default (65536); gpSP also takes 32768
    int dynarec;              // 1 = use the recompiler if the core was built with one
} fe_config;

int  fe_init(const fe_config *cfg);
// fe_init, fe_load, ..., fe_unload can be repeated in one process to change games.
int  fe_load(const char *rom_path);        // 0 on success; also loads the battery save
void fe_unload(void);                      // writes the battery save if it changed, deinits

// With frameskip = -1: whether the core should skip rendering the next frame.
void fe_set_skip(int skip);

void fe_set_buttons(unsigned mask);
void fe_run_frame(void);                   // one GBA frame (1/59.73 s of game time)

// Latest rendered frame, FE_W x FE_H RGB565, pitch in pixels. seq counts rendered frames,
// so a caller can tell a new frame from a skipped one.
const uint16_t *fe_frame(unsigned *pitch_px, uint32_t *seq);

unsigned fe_sample_rate(void);
size_t   fe_audio_take(int16_t *stereo, size_t max_frames);   // drains the ring buffer

// Battery save. Call often with the current time; it writes when the save memory has
// changed and then stayed the same for debounce_ms, or at once when force is set.
// Returns 1 if a file was written, 0 if not, -1 on a write error.
int fe_save_poll(uint64_t now_ms, unsigned debounce_ms, int force);
const char *fe_save_path(void);
const uint8_t *fe_save_data(size_t *size);  // the core's save memory (NULL before fe_load)

int fe_state_save(const char *path);       // 0 on success
int fe_state_load(const char *path);

#ifdef __cplusplus
}
#endif

#endif

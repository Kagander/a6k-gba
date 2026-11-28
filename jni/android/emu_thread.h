// The emulation thread: owns every call into the core, paces it to GBA speed, decides
// which frames to render, and hands finished frames to the display thread.
#ifndef GBACAM_EMU_THREAD_H
#define GBACAM_EMU_THREAD_H

#include <stdint.h>

#include "frontend.h"

enum emu_skip_mode {
    EMU_SKIP_AUTO = -1,    // render about 30 frames a second (what the panel shows),
                           // fewer while the emulation is behind
    // 0..3: render one frame in n + 1
};

typedef struct {
    float emu_fps;         // emulated frames per second (59.73 = full speed)
    float render_fps;      // frames the core rendered per second
    float core_ms;         // average time per emulated frame inside the core
    float behind_pct;      // share of frames that started late
    int dynarec;           // whether the loaded game runs on the recompiler
} emu_stats;

int  emu_start(const char *gba_dir, fe_log_fn log);   // once per process
void emu_log(int level, const char *fmt, ...);

int  emu_load(const char *rom_path, int dynarec, const char *bios);  // 0 = ok; waits
void emu_unload(void);                                 // saves, then frees the core; waits
void emu_pause(int paused);                            // pausing saves; waits
int  emu_state_save(const char *path);                 // waits
int  emu_state_load(const char *path);                 // waits

void emu_set_buttons(unsigned held);                   // buttons held down now
void emu_pulse(unsigned buttons, int ms);              // press for ms (dials send no hold)
void emu_set_fast(int on);
void emu_set_skip_mode(int mode);

// Copies the newest rendered frame into dst (FE_W x FE_H) if it is newer than *seq.
// Returns 1 and updates *seq if it copied.
int  emu_take_frame(uint16_t *dst, uint32_t *seq);
void emu_get_stats(emu_stats *out);

// Runs the lines of a self-test file without pacing; see emu_thread.c. Waits.
// Writes a report into out.
void emu_selftest(const char *list_path, char *out, int out_size);

#endif

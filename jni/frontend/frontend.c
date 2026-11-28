// Minimal libretro frontend. See frontend.h.
#include "frontend.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "libretro.h"

static fe_config s_cfg;
static char s_system_dir[512], s_save_dir[512], s_save_path[600];
static char s_frameskip_interval[8];
static char s_sound_rate[8];
static bool s_loaded, s_inited;
static retro_audio_buffer_status_callback_t s_skip_cb;
static unsigned s_buttons;

static uint16_t s_frame[FE_W * FE_H];
static uint32_t s_frame_seq;

#define AUDIO_RING 16384                    // stereo frames, about 0.25 s at 64 kHz
static int16_t s_ring[AUDIO_RING * 2];
static size_t s_ring_r, s_ring_w;           // free-running counters

static uint8_t *s_save_shadow;              // what the save file holds
static size_t s_save_size;
static bool s_save_dirty;
static uint64_t s_save_changed_ms;

// --------------------------------------------------------------------- logging

static void logf_(int level, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (s_cfg.log) s_cfg.log(level, buf);
}

static void core_log(enum retro_log_level level, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    size_t n;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    n = strlen(buf);
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    if (s_cfg.log) s_cfg.log((int)level, buf);
}

// ---------------------------------------------------------------- environment

static const char *variable(const char *key)
{
    if (!strcmp(key, "gpsp_bios")) return s_cfg.bios ? s_cfg.bios : "auto";
    if (!strcmp(key, "gpsp_boot_mode")) return "game";
    if (!strcmp(key, "gpsp_frameskip"))
        return s_cfg.frameskip > 0 ? "fixed_interval" : s_cfg.frameskip < 0 ? "auto" : "disabled";
    if (!strcmp(key, "gpsp_frameskip_interval")) return s_frameskip_interval;
    if (!strcmp(key, "gpsp_sound_rate") && s_sound_rate[0]) return s_sound_rate;
    if (!strcmp(key, "gpsp_drc")) return s_cfg.dynarec ? "enabled" : "disabled";
    return NULL;   // the core keeps its default
}

static bool environment(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char **)data = s_system_dir;
        return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = s_save_dir;
        return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = core_log;
        return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        if (data) *(bool *)data = true;
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = data;
        v->value = variable(v->key);
        return v->value != NULL;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool *)data = false;
        return true;
    case RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK: {
        // gpSP's "auto" frame skip asks the frontend whether audio is about to run dry.
        // The camera app answers "yes" for every frame it does not want rendered.
        const struct retro_audio_buffer_status_callback *cb = data;
        s_skip_cb = cb ? cb->callback : NULL;
        return true;
    }
    case RETRO_ENVIRONMENT_SET_MESSAGE: {
        const struct retro_message *m = data;
        logf_(FE_INFO, "core message: %s", m->msg);
        return true;
    }
    case RETRO_ENVIRONMENT_SET_MESSAGE_EXT: {
        const struct retro_message_ext *m = data;
        logf_(FE_INFO, "core message: %s", m->msg);
        return true;
    }
    default:
        return false;
    }
}

// ------------------------------------------------------------ video, audio, input

static void video_refresh(const void *data, unsigned width, unsigned height, size_t pitch)
{
    if (!data || width != FE_W || height != FE_H) return;   // NULL = frame skipped (dupe)
    for (unsigned y = 0; y < FE_H; y++)
        memcpy(s_frame + y * FE_W, (const uint8_t *)data + y * pitch, FE_W * 2);
    s_frame_seq++;
}

static size_t audio_batch(const int16_t *data, size_t frames)
{
    for (size_t i = 0; i < frames; i++) {
        size_t slot = s_ring_w % AUDIO_RING;
        s_ring[slot * 2] = data[i * 2];
        s_ring[slot * 2 + 1] = data[i * 2 + 1];
        s_ring_w++;
    }
    if (s_ring_w - s_ring_r > AUDIO_RING) s_ring_r = s_ring_w - AUDIO_RING;   // drop oldest
    return frames;
}

static void audio_sample(int16_t l, int16_t r)
{
    int16_t s[2] = { l, r };
    audio_batch(s, 1);
}

static void input_poll(void) { }

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    (void)index;
    if (port != 0 || device != RETRO_DEVICE_JOYPAD) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)s_buttons;
    return (s_buttons >> id) & 1;
}

// ------------------------------------------------------------------ files

// Writes data to path through a temporary file, fsync and rename, so a power cut leaves
// either the old or the new file, never a torn one. The temporary file is path with its
// extension replaced by .tmp: the camera mounts the card as plain FAT with 8.3 names
// only, so "x.sav.tmp" is not a usable name there.
static void tmp_name(const char *path, char *tmp, size_t n)
{
    const char *slash = strrchr(path, '/');
    const char *dot = strrchr(path, '.');
    if (dot && (!slash || dot > slash)) snprintf(tmp, n, "%.*s.tmp", (int)(dot - path), path);
    else snprintf(tmp, n, "%s.tmp", path);
}

static int write_atomic(const char *path, const void *data, size_t size)
{
    char tmp[640], dir[640];
    int fd;
    const uint8_t *p = data;
    size_t left = size;
    const char *slash = strrchr(path, '/');

    tmp_name(path, tmp, sizeof tmp);
    snprintf(dir, sizeof dir, "%.*s", slash ? (int)(slash - path) : 1, slash ? path : ".");
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { logf_(FE_ERROR, "open %s: %s", tmp, strerror(errno)); return -1; }
    while (left) {
        ssize_t n = write(fd, p, left);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { logf_(FE_ERROR, "write %s: %s", tmp, strerror(errno)); close(fd); unlink(tmp); return -1; }
        p += n;
        left -= (size_t)n;
    }
    if (fsync(fd) != 0) logf_(FE_WARN, "fsync %s: %s", tmp, strerror(errno));
    close(fd);
    if (rename(tmp, path) != 0) {
        // The camera's FAT mount refuses to rename onto an existing file. Remove the old
        // file first; if power fails in between, the .tmp file is complete and
        // fe_load picks it up (see tmp_name / load_with_fallback).
        int e = errno;
        unlink(path);
        if (rename(tmp, path) != 0) {
            logf_(FE_ERROR, "rename %s: %s (first try: %s)", tmp, strerror(errno), strerror(e));
            return -1;
        }
    }
    fd = open(dir, O_RDONLY);                  // make the rename itself durable
    if (fd >= 0) { fsync(fd); close(fd); }
    return 0;
}

static long read_file(const char *path, void *buf, size_t max)
{
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return -1;
    n = fread(buf, 1, max, f);
    fclose(f);
    return (long)n;
}

// Reads path, or its .tmp file if only that exists: a write that lost power between
// removing the old file and renaming the new one (see write_atomic).
static long load_with_fallback(const char *path, void *buf, size_t max)
{
    char tmp[640];
    long got = read_file(path, buf, max);
    if (got >= 0) return got;
    tmp_name(path, tmp, sizeof tmp);
    got = read_file(tmp, buf, max);
    if (got >= 0) {
        logf_(FE_WARN, "%s missing, using %s", path, tmp);
        if (rename(tmp, path) != 0) logf_(FE_WARN, "could not rename %s back", tmp);
    }
    return got;
}

// ------------------------------------------------------------------ public

int fe_init(const fe_config *cfg)
{
    s_cfg = *cfg;
    snprintf(s_system_dir, sizeof s_system_dir, "%s", cfg->system_dir ? cfg->system_dir : ".");
    snprintf(s_save_dir, sizeof s_save_dir, "%s", cfg->save_dir ? cfg->save_dir : ".");
    snprintf(s_frameskip_interval, sizeof s_frameskip_interval, "%d", cfg->frameskip > 0 ? cfg->frameskip : 0);
    s_sound_rate[0] = 0;
    if (cfg->sound_rate) snprintf(s_sound_rate, sizeof s_sound_rate, "%u", cfg->sound_rate);
    retro_set_environment(environment);
    retro_set_video_refresh(video_refresh);
    retro_set_audio_sample(audio_sample);
    retro_set_audio_sample_batch(audio_batch);
    retro_set_input_poll(input_poll);
    retro_set_input_state(input_state);
    retro_init();
    s_inited = true;
    return 0;
}

int fe_load(const char *rom_path)
{
    struct retro_game_info game = { rom_path, NULL, 0, NULL };
    const char *base = strrchr(rom_path, '/');
    char name[256];
    char *dot;
    long got;

    if (!retro_load_game(&game)) { logf_(FE_ERROR, "core refused %s", rom_path); return -1; }
    s_loaded = true;
    s_frame_seq = 0;
    s_ring_r = s_ring_w = 0;

    snprintf(name, sizeof name, "%s", base ? base + 1 : rom_path);
    dot = strrchr(name, '.');
    if (dot) *dot = 0;
    snprintf(s_save_path, sizeof s_save_path, "%s/%s.sav", s_save_dir, name);

    // The core clears its save memory in retro_load_game, so the file goes in after it.
    s_save_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    free(s_save_shadow);
    s_save_shadow = NULL;
    s_save_dirty = false;
    if (s_save_size) {
        uint8_t *mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
        got = load_with_fallback(s_save_path, mem, s_save_size);
        if (got > 0) logf_(FE_INFO, "save loaded: %s (%ld bytes)", s_save_path, got);
        else logf_(FE_INFO, "no save file yet: %s", s_save_path);
        s_save_shadow = malloc(s_save_size);
        if (s_save_shadow) memcpy(s_save_shadow, mem, s_save_size);
    }
    return 0;
}

void fe_unload(void)
{
    if (s_loaded) {
        fe_save_poll(0, 0, 1);
        retro_unload_game();
    }
    // Also after a failed load: retro_init allocated the ROM buffer and the JIT cache.
    if (s_inited) retro_deinit();
    free(s_save_shadow);
    s_save_shadow = NULL;
    s_loaded = false;
    s_inited = false;
    s_skip_cb = NULL;
}

void fe_set_buttons(unsigned mask) { s_buttons = mask; }

void fe_set_skip(int skip)
{
    if (s_skip_cb) s_skip_cb(true, skip ? 0 : 100, skip != 0);
}

void fe_run_frame(void) { retro_run(); }

const uint16_t *fe_frame(unsigned *pitch_px, uint32_t *seq)
{
    if (pitch_px) *pitch_px = FE_W;
    if (seq) *seq = s_frame_seq;
    return s_frame;
}

unsigned fe_sample_rate(void)
{
    struct retro_system_av_info av;
    retro_get_system_av_info(&av);
    return (unsigned)av.timing.sample_rate;
}

size_t fe_audio_take(int16_t *stereo, size_t max_frames)
{
    size_t n = 0;
    while (n < max_frames && s_ring_r < s_ring_w) {
        size_t slot = s_ring_r % AUDIO_RING;
        stereo[n * 2] = s_ring[slot * 2];
        stereo[n * 2 + 1] = s_ring[slot * 2 + 1];
        s_ring_r++;
        n++;
    }
    return n;
}

int fe_save_poll(uint64_t now_ms, unsigned debounce_ms, int force)
{
    const uint8_t *mem;
    if (!s_loaded || !s_save_shadow) return 0;
    mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    if (memcmp(mem, s_save_shadow, s_save_size) != 0) {
        // Changed since the file was written. Copy it, so the next poll sees whether
        // the game is still writing.
        memcpy(s_save_shadow, mem, s_save_size);
        s_save_dirty = true;
        s_save_changed_ms = now_ms;
        if (!force) return 0;
    }
    if (!s_save_dirty) return 0;
    if (!force && now_ms - s_save_changed_ms < debounce_ms) return 0;
    if (write_atomic(s_save_path, s_save_shadow, s_save_size) != 0) return -1;
    s_save_dirty = false;
    logf_(FE_INFO, "save written: %s", s_save_path);
    return 1;
}

const char *fe_save_path(void) { return s_save_path; }

const uint8_t *fe_save_data(size_t *size)
{
    if (size) *size = s_loaded ? s_save_size : 0;
    return s_loaded ? retro_get_memory_data(RETRO_MEMORY_SAVE_RAM) : NULL;
}

int fe_state_save(const char *path)
{
    size_t size = retro_serialize_size();
    void *buf = malloc(size);
    int rc = -1;
    if (!buf) return -1;
    if (retro_serialize(buf, size)) rc = write_atomic(path, buf, size);
    else logf_(FE_ERROR, "core could not serialize");
    free(buf);
    if (rc == 0) logf_(FE_INFO, "state saved: %s (%zu bytes)", path, size);
    return rc;
}

int fe_state_load(const char *path)
{
    size_t size = retro_serialize_size();
    void *buf = malloc(size);
    long got;
    int rc = -1;
    if (!buf) return -1;
    got = load_with_fallback(path, buf, size);
    if (got == (long)size && retro_unserialize(buf, size)) rc = 0;
    else logf_(FE_ERROR, "could not load state %s (%ld of %zu bytes)", path, got, size);
    free(buf);
    if (rc == 0) logf_(FE_INFO, "state loaded: %s", path);
    return rc;
}

// Emulation thread. See emu_thread.h.
//
// Every core call happens on this thread. Other threads post one command at a time
// (load, unload, pause, states, self-test) and wait for its result; buttons, pulses,
// fast-forward and the skip mode are plain shared values read once per frame.
#include "emu_thread.h"

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FRAME_NS 16742706LL            // 1 / 59.7275 Hz
#define SAVE_DEBOUNCE_MS 2000

enum { CMD_NONE, CMD_LOAD, CMD_UNLOAD, CMD_PAUSE, CMD_RESUME, CMD_STATE_SAVE, CMD_STATE_LOAD, CMD_SELFTEST };

static pthread_t s_thread;
static pthread_mutex_t s_mx = PTHREAD_MUTEX_INITIALIZER;     // command slot and flags
static pthread_cond_t s_cmd_cv = PTHREAD_COND_INITIALIZER;
static pthread_cond_t s_done_cv = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t s_caller_mx = PTHREAD_MUTEX_INITIALIZER; // one caller at a time
static int s_cmd, s_cmd_int, s_cmd_result, s_cmd_done;
static char s_cmd_path[512], s_cmd_bios[16];
static char *s_cmd_out;
static int s_cmd_out_size;

static fe_log_fn s_log;
static char s_gba_dir[256];
static int s_loaded, s_paused, s_dynarec;

static volatile unsigned s_held;
static volatile int s_fast, s_skip_mode = EMU_SKIP_AUTO;
static int64_t s_pulse_until[16];          // ms, per button bit
static pthread_mutex_t s_pulse_mx = PTHREAD_MUTEX_INITIALIZER;

static pthread_mutex_t s_frame_mx = PTHREAD_MUTEX_INITIALIZER;
static uint16_t s_pub[FE_W * FE_H];
static uint32_t s_pub_seq;

static pthread_mutex_t s_stats_mx = PTHREAD_MUTEX_INITIALIZER;
static emu_stats s_stats;

// ------------------------------------------------------------------ helpers

static int64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static void sleep_ns(int64_t ns)
{
    struct timespec ts = { (time_t)(ns / 1000000000LL), (long)(ns % 1000000000LL) };
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) { }
}

void emu_log(int level, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (s_log) s_log(level, buf);
}

static void rom_name(const char *path, char *out, size_t n)
{
    const char *b = strrchr(path, '/');
    char *dot;
    snprintf(out, n, "%s", b ? b + 1 : path);
    dot = strrchr(out, '.');
    if (dot) *dot = 0;
}

static int core_load(const char *path, int dynarec, const char *bios, int frameskip, const char *save_dir,
                     unsigned sound_rate)
{
    fe_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.system_dir = s_gba_dir;
    cfg.save_dir = save_dir;
    cfg.log = s_log;
    cfg.bios = bios;
    cfg.frameskip = frameskip;
    cfg.sound_rate = sound_rate;
    cfg.dynarec = dynarec;
    fe_init(&cfg);
    if (fe_load(path) != 0) { fe_unload(); return -1; }
    return 0;
}

// ---------------------------------------------------------------- self-test

typedef struct { int from, to; unsigned mask; } key_span;

static unsigned parse_buttons(const char *s)
{
    static const struct { const char *n; unsigned m; } k[] = {
        {"A", FE_A}, {"B", FE_B}, {"L", FE_L}, {"R", FE_R}, {"START", FE_START},
        {"SELECT", FE_SELECT}, {"UP", FE_UP}, {"DOWN", FE_DOWN}, {"LEFT", FE_LEFT}, {"RIGHT", FE_RIGHT},
    };
    unsigned mask = 0;
    char buf[128], *tok, *save = NULL;
    snprintf(buf, sizeof buf, "%s", s);
    for (tok = strtok_r(buf, "+", &save); tok; tok = strtok_r(NULL, "+", &save))
        for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
            if (!strcmp(tok, k[i].n)) mask |= k[i].m;
    return mask;
}

static int load_keys(const char *path, key_span *spans, int max)
{
    FILE *f = fopen(path, "r");
    char line[256], btn[128];
    int n = 0;
    if (!f) return -1;
    while (fgets(line, sizeof line, f) && n < max) {
        int from, to;
        if (line[0] == '#' || sscanf(line, "%d %d %127s", &from, &to, btn) != 3) continue;
        spans[n].from = from;
        spans[n].to = to;
        spans[n].mask = parse_buttons(btn);
        n++;
    }
    fclose(f);
    return n;
}

static uint64_t frame_hash(void)       // the same FNV-1a 64 as host/gbarun.c
{
    unsigned pitch;
    const uint16_t *p = fe_frame(&pitch, NULL);
    uint64_t h = 1469598103934665603ull;
    for (int y = 0; y < FE_H; y++)
        for (int x = 0; x < FE_W; x++) {
            uint16_t v = p[y * pitch + x];
            h = (h ^ (v & 0xFF)) * 1099511628211ull;
            h = (h ^ (v >> 8)) * 1099511628211ull;
        }
    return h;
}

static void write_ppm(const char *path)
{
    unsigned pitch;
    const uint16_t *p = fe_frame(&pitch, NULL);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", FE_W, FE_H);
    for (int y = 0; y < FE_H; y++)
        for (int x = 0; x < FE_W; x++) {
            uint16_t v = p[y * pitch + x];
            unsigned char rgb[3] = { (unsigned char)(((v >> 11) & 31) * 255 / 31),
                                     (unsigned char)(((v >> 5) & 63) * 255 / 63),
                                     (unsigned char)((v & 31) * 255 / 31) };
            fwrite(rgb, 1, 3, f);
        }
    fflush(f);
    fsync(fileno(f));
    fclose(f);
}

// The list has the format of host/expected-hashes.txt: "ROM FRAMES KEYS HASH [DRC_HASH]",
// paths relative to the list's folder, plus optional "mode interpreter|dynarec|both" lines.
// DRC_HASH is what the recompiler shows where its timing makes the frame differ.
// Each game runs with the built-in BIOS, no frame skip and no pacing, like the host
// runner, so the hashes must match the host's.
static void run_selftest(const char *list, char *out, int out_size)
{
    char base[512], line[768], rom[512], keys[512], hash_s[64], drc_s[64], path[600], kpath[600], name[128];
    char save_dir[600];
    const char *slash = strrchr(list, '/');
    int modes = 1;            // bit 0 interpreter, bit 1 dynarec
    int pass = 0, fail = 0, used = 0;
    FILE *f = fopen(list, "r");
    static key_span spans[256];

    out[0] = 0;
    if (!f) { snprintf(out, out_size, "cannot open %s", list); return; }
    snprintf(base, sizeof base, "%.*s", slash ? (int)(slash - list) : 1, slash ? list : ".");
    snprintf(save_dir, sizeof save_dir, "%s/saves", base);
    mkdir(save_dir, 0755);

    while (fgets(line, sizeof line, f)) {
        int frames, m;
        if (!strncmp(line, "mode ", 5)) {
            modes = strstr(line, "both") ? 3 : strstr(line, "dynarec") ? 2 : 1;
            continue;
        }
        drc_s[0] = 0;
        if (line[0] == '#' || sscanf(line, "%511s %d %511s %63s %63s", rom, &frames, keys, hash_s, drc_s) < 4) continue;
        snprintf(path, sizeof path, "%s/%s", base, rom);
        rom_name(rom, name, sizeof name);
        int nspans = 0;
        if (strcmp(keys, "-")) {
            snprintf(kpath, sizeof kpath, "%s/%s", base, keys);
            nspans = load_keys(kpath, spans, 256);
            if (nspans < 0) { emu_log(FE_ERROR, "selftest: no key file %s", kpath); nspans = 0; }
        }
        for (m = 0; m < 2; m++) {
            if (!(modes & (1 << m))) continue;
            char sav[700];
            snprintf(sav, sizeof sav, "%s/%s.sav", save_dir, name);
            unlink(sav);
            if (core_load(path, m == 1, "builtin", 0, save_dir, 0) != 0) {   // as host/gbarun
                emu_log(FE_ERROR, "selftest: cannot load %s", path);
                fail++;
                continue;
            }
            int64_t core = 0;
            for (int fr = 1; fr <= frames; fr++) {
                unsigned mask = 0;
                for (int i = 0; i < nspans; i++)
                    if (fr >= spans[i].from && fr < spans[i].to) mask |= spans[i].mask;
                fe_set_buttons(mask);
                int64_t t0 = now_ns();
                fe_run_frame();
                core += now_ns() - t0;
                fe_audio_take(NULL, 0);
                fe_save_poll((uint64_t)fr * 1000 / 60, 1000, 0);
            }
            char got[20];
            snprintf(got, sizeof got, "%016llx", (unsigned long long)frame_hash());
            int ok = !strcmp(got, m == 1 && drc_s[0] ? drc_s : hash_s);
            if (!ok) {
                // The final frame as PPM, for a look on the Mac: NAME.PPI (interpreter) or
                // NAME.PPD (dynarec), 8.3 names for the camera's FAT mount.
                char ppm[700];
                snprintf(ppm, sizeof ppm, "%s/%s.%s", base, name, m ? "PPD" : "PPI");
                write_ppm(ppm);
            }
            fe_unload();
            if (ok) pass++; else fail++;
            emu_log(FE_INFO, "selftest %-11s %-26s %s %s  %.2f ms/frame (%.0f%% of a frame)",
                    m ? "dynarec" : "interpreter", name, got, ok ? "ok" : "MISMATCH",
                    core / 1e6 / frames, core / 1e6 / frames / 16.743 * 100);
            if (used < out_size - 1)
                used += snprintf(out + used, out_size - used, "%s %-24s %s %6.2f ms\n",
                                 m ? "drc" : "int", name, ok ? "ok" : "MISMATCH", core / 1e6 / frames);
        }
    }
    fclose(f);
    if (used < out_size - 1)
        snprintf(out + used, out_size - used, "self-test: %d ok, %d mismatched\n", pass, fail);
    emu_log(FE_INFO, "selftest done: %d ok, %d mismatched", pass, fail);
}

// --------------------------------------------------------------------- loop

static void publish_frame(void)
{
    unsigned pitch;
    const uint16_t *p = fe_frame(&pitch, NULL);
    pthread_mutex_lock(&s_frame_mx);
    for (int y = 0; y < FE_H; y++) memcpy(s_pub + y * FE_W, p + y * pitch, FE_W * 2);
    s_pub_seq++;
    pthread_mutex_unlock(&s_frame_mx);
}

static unsigned effective_buttons(int64_t now_ms)
{
    unsigned mask = s_held;
    pthread_mutex_lock(&s_pulse_mx);
    for (int b = 0; b < 16; b++)
        if (s_pulse_until[b] > now_ms) mask |= 1u << b;
    pthread_mutex_unlock(&s_pulse_mx);
    return mask;
}

static int handle_command(int cmd)
{
    char sd[300];
    switch (cmd) {
    case CMD_LOAD:
        if (s_loaded) { fe_unload(); s_loaded = 0; }
        snprintf(sd, sizeof sd, "%s/saves", s_gba_dir);
        mkdir(sd, 0755);
        // Sound is not played yet; 32768 Hz costs less than the default 65536.
        if (core_load(s_cmd_path, s_cmd_int, s_cmd_bios, -1, sd, 32768) != 0) return -1;
        s_loaded = 1;
        s_paused = 0;
        s_dynarec = s_cmd_int;
        emu_log(FE_INFO, "loaded %s (%s)", s_cmd_path, s_dynarec ? "dynarec" : "interpreter");
        return 0;
    case CMD_UNLOAD:
        if (s_loaded) { fe_unload(); s_loaded = 0; }
        return 0;
    case CMD_PAUSE:
        if (s_loaded) fe_save_poll(0, 0, 1);
        s_paused = 1;
        return 0;
    case CMD_RESUME:
        s_paused = 0;
        return 0;
    case CMD_STATE_SAVE:
        return s_loaded ? fe_state_save(s_cmd_path) : -1;
    case CMD_STATE_LOAD:
        return s_loaded ? fe_state_load(s_cmd_path) : -1;
    case CMD_SELFTEST:
        if (s_loaded) { fe_unload(); s_loaded = 0; }
        run_selftest(s_cmd_path, s_cmd_out, s_cmd_out_size);
        return 0;
    }
    return -1;
}

static void *thread_main(void *arg)
{
    int64_t next = 0, win_start = now_ns(), core_ns = 0;
    int win_frames = 0, win_rendered = 0, win_behind = 0, since_render = 0;
    uint32_t last_seq = 0;
    unsigned frame_no = 0;
    (void)arg;

    for (;;) {
        pthread_mutex_lock(&s_mx);
        while (s_cmd == CMD_NONE && (!s_loaded || s_paused))
            pthread_cond_wait(&s_cmd_cv, &s_mx);
        if (s_cmd != CMD_NONE) {
            int cmd = s_cmd;
            pthread_mutex_unlock(&s_mx);
            int r = handle_command(cmd);
            pthread_mutex_lock(&s_mx);
            s_cmd_result = r;
            s_cmd = CMD_NONE;
            s_cmd_done = 1;
            pthread_cond_broadcast(&s_done_cv);
            pthread_mutex_unlock(&s_mx);
            next = 0;                           // restart pacing after any command
            if (s_loaded) fe_frame(NULL, &last_seq);
            continue;
        }
        pthread_mutex_unlock(&s_mx);

        // ---- one frame
        int64_t now = now_ns();
        if (next == 0) next = now;
        int fast = s_fast;
        // Late by a whole frame. Not less: sleeps on the camera's kernel can overshoot by
        // up to 10 ms (100 Hz tick), which is not a sign of a slow game.
        int behind = !fast && now > next + FRAME_NS;
        int mode = s_skip_mode, render;
        if (fast) render = (frame_no % 4) == 0;
        else if (mode == EMU_SKIP_AUTO)
            // The panel shows about 30 frames a second: render a frame when the previous
            // one was skipped, unless late; never skip more than 3 in a row.
            render = (since_render >= 1 && !behind) || since_render >= 3;
        else render = (frame_no % (unsigned)(mode + 1)) == 0;
        fe_set_skip(!render);
        fe_set_buttons(effective_buttons(now / 1000000));

        int64_t t0 = now_ns();
        fe_run_frame();
        int64_t t1 = now_ns();
        core_ns += t1 - t0;
        frame_no++;
        win_frames++;
        win_behind += behind;

        uint32_t seq;
        fe_frame(NULL, &seq);
        if (seq != last_seq) { last_seq = seq; publish_frame(); win_rendered++; since_render = 0; }
        else since_render++;
        fe_audio_take(NULL, 0);                  // no sound output yet: let the ring drop

        if (frame_no % 15 == 0) fe_save_poll((uint64_t)(t1 / 1000000), SAVE_DEBOUNCE_MS, 0);

        // ---- pacing
        next += FRAME_NS;
        if (!fast) {
            int64_t wait = next - now_ns();
            if (wait > 0) sleep_ns(wait);
            else if (-wait > 6 * FRAME_NS) next = now_ns();   // too far behind: stop catching up
        } else {
            next = now_ns();
        }

        if (t1 - win_start >= 1000000000LL) {
            double sec = (t1 - win_start) / 1e9;
            pthread_mutex_lock(&s_stats_mx);
            s_stats.emu_fps = (float)(win_frames / sec);
            s_stats.render_fps = (float)(win_rendered / sec);
            s_stats.core_ms = win_frames ? (float)(core_ns / 1e6 / win_frames) : 0;
            s_stats.behind_pct = win_frames ? 100.0f * win_behind / win_frames : 0;
            s_stats.dynarec = s_dynarec;
            pthread_mutex_unlock(&s_stats_mx);
            win_start = t1;
            win_frames = win_rendered = win_behind = 0;
            core_ns = 0;
        }
    }
    return NULL;
}

// ------------------------------------------------------------------- public

int emu_start(const char *gba_dir, fe_log_fn log)
{
    static int started;
    pthread_attr_t attr;
    if (started) return 0;
    s_log = log;
    snprintf(s_gba_dir, sizeof s_gba_dir, "%s", gba_dir);
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1024 * 1024);
    if (pthread_create(&s_thread, &attr, thread_main, NULL) != 0) return -1;
    started = 1;
    return 0;
}

static int post(int cmd)
{
    int r;
    pthread_mutex_lock(&s_mx);
    s_cmd = cmd;
    s_cmd_done = 0;
    pthread_cond_signal(&s_cmd_cv);
    while (!s_cmd_done) pthread_cond_wait(&s_done_cv, &s_mx);
    r = s_cmd_result;
    pthread_mutex_unlock(&s_mx);
    return r;
}

static int post_path(int cmd, const char *path, int arg)
{
    int r;
    pthread_mutex_lock(&s_caller_mx);
    snprintf(s_cmd_path, sizeof s_cmd_path, "%s", path ? path : "");
    s_cmd_int = arg;
    r = post(cmd);
    pthread_mutex_unlock(&s_caller_mx);
    return r;
}

int emu_load(const char *rom_path, int dynarec, const char *bios)
{
    int r;
    pthread_mutex_lock(&s_caller_mx);
    snprintf(s_cmd_path, sizeof s_cmd_path, "%s", rom_path);
    snprintf(s_cmd_bios, sizeof s_cmd_bios, "%s", bios ? bios : "auto");
    s_cmd_int = dynarec;
    r = post(CMD_LOAD);
    pthread_mutex_unlock(&s_caller_mx);
    return r;
}

void emu_unload(void) { post_path(CMD_UNLOAD, NULL, 0); }
void emu_pause(int paused) { post_path(paused ? CMD_PAUSE : CMD_RESUME, NULL, 0); }
int emu_state_save(const char *path) { return post_path(CMD_STATE_SAVE, path, 0); }
int emu_state_load(const char *path) { return post_path(CMD_STATE_LOAD, path, 0); }

void emu_selftest(const char *list_path, char *out, int out_size)
{
    pthread_mutex_lock(&s_caller_mx);
    snprintf(s_cmd_path, sizeof s_cmd_path, "%s", list_path);
    s_cmd_out = out;
    s_cmd_out_size = out_size;
    post(CMD_SELFTEST);
    pthread_mutex_unlock(&s_caller_mx);
}

void emu_set_buttons(unsigned held) { s_held = held; }

void emu_pulse(unsigned buttons, int ms)
{
    int64_t until = now_ns() / 1000000 + ms;
    pthread_mutex_lock(&s_pulse_mx);
    for (int b = 0; b < 16; b++)
        if (buttons & (1u << b)) s_pulse_until[b] = until;
    pthread_mutex_unlock(&s_pulse_mx);
}

void emu_set_fast(int on) { s_fast = on; }
void emu_set_skip_mode(int mode) { s_skip_mode = mode; }

int emu_take_frame(uint16_t *dst, uint32_t *seq)
{
    int copied = 0;
    pthread_mutex_lock(&s_frame_mx);
    if (s_pub_seq != *seq) {
        memcpy(dst, s_pub, sizeof s_pub);
        *seq = s_pub_seq;
        copied = 1;
    }
    pthread_mutex_unlock(&s_frame_mx);
    return copied;
}

void emu_get_stats(emu_stats *out)
{
    pthread_mutex_lock(&s_stats_mx);
    *out = s_stats;
    pthread_mutex_unlock(&s_stats_mx);
}

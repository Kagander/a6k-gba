// Host test runner: drives the same frontend the camera app uses, without a screen.
//
//   gbarun ROM [options]
//     --frames N          frames to run (default 600)
//     --keys FILE         key script: lines "FROM TO BUTTONS", buttons held for frames
//                         FROM..TO-1, e.g. "100 106 START" or "200 210 A+RIGHT"; # comments
//     --hash-at LIST      print the frame hash after these frames, e.g. 60,300,600
//     --ppm OUT           write the last frame (240x160) as PPM
//     --scaled OUT        write the last frame scaled to 640x480 (see --scale) as PPM
//     --scale MODE        aspect | integer | stretch (default aspect)
//     --save-dir DIR      battery saves (default: the ROM's folder)
//     --bios MODE         builtin (default, reproducible) | auto
//     --frameskip N       render one frame in N + 1; -1 = frontend decides (skips odd frames)
//     --then ROM2         afterwards unload, init again and run ROM2 for --frames frames
//                         (checks that games can be switched in one process)
//     --state-save F@N    save a state to F after frame N
//     --state-load F      load a state before the first frame
//     --wav OUT           write the audio as a 16-bit stereo WAV
//     --save-hash         print a hash of the save memory after loading and at the end
//     --quiet             core log at warnings and above only
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "frontend.h"
#include "scale.h"

static int s_quiet;

static void log_cb(int level, const char *msg)
{
    static const char *names[] = { "debug", "info", "warn", "error" };
    if (s_quiet && level < FE_WARN) return;
    fprintf(stderr, "[%s] %s\n", names[level & 3], msg);
}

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
    for (tok = strtok_r(buf, "+", &save); tok; tok = strtok_r(NULL, "+", &save)) {
        size_t i;
        for (i = 0; i < sizeof k / sizeof k[0]; i++)
            if (!strcmp(tok, k[i].n)) { mask |= k[i].m; break; }
        if (i == sizeof k / sizeof k[0]) { fprintf(stderr, "unknown button %s\n", tok); exit(2); }
    }
    return mask;
}

static int load_keys(const char *path, key_span *spans, int max)
{
    FILE *f = fopen(path, "r");
    char line[256], btn[128];
    int n = 0;
    if (!f) { perror(path); exit(2); }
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

static uint64_t bytes_hash(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ull;      // FNV-1a 64
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

static void print_save_hash(const char *when)
{
    size_t n;
    const uint8_t *p = fe_save_data(&n);
    printf("save %s hash %016llx (%zu bytes)\n", when, (unsigned long long)bytes_hash(p, n), n);
}

static uint64_t frame_hash(void)
{
    unsigned pitch;
    const uint16_t *p = fe_frame(&pitch, NULL);
    uint64_t h = 1469598103934665603ull;      // FNV-1a 64
    for (int y = 0; y < FE_H; y++)
        for (int x = 0; x < FE_W; x++) {
            uint16_t v = p[y * pitch + x];
            h = (h ^ (v & 0xFF)) * 1099511628211ull;
            h = (h ^ (v >> 8)) * 1099511628211ull;
        }
    return h;
}

static void write_ppm(const char *path, const uint16_t *px, unsigned w, unsigned h, unsigned pitch)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%u %u\n255\n", w, h);
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++) {
            uint16_t v = px[y * pitch + x];
            unsigned char rgb[3] = {
                (unsigned char)(((v >> 11) & 31) * 255 / 31),
                (unsigned char)(((v >> 5) & 63) * 255 / 63),
                (unsigned char)((v & 31) * 255 / 31),
            };
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

static void put32(FILE *f, uint32_t v) { fputc(v & 255, f); fputc(v >> 8 & 255, f); fputc(v >> 16 & 255, f); fputc(v >> 24, f); }
static void put16(FILE *f, uint16_t v) { fputc(v & 255, f); fputc(v >> 8, f); }

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
    const char *rom = NULL, *keys = NULL, *ppm = NULL, *scaled = NULL, *save_dir = NULL;
    const char *bios = "builtin", *hash_at = "", *state_load = NULL, *wav = NULL, *then = NULL;
    char state_save[512] = "";
    int frames = 600, scale = FE_SCALE_ASPECT, frameskip = 0, state_at = -1;
    static key_span spans[1024];
    int nspans = 0, save_hash = 0;
    char dir[512];

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--frames") && v) { frames = atoi(v); i++; }
        else if (!strcmp(a, "--keys") && v) { keys = v; i++; }
        else if (!strcmp(a, "--hash-at") && v) { hash_at = v; i++; }
        else if (!strcmp(a, "--ppm") && v) { ppm = v; i++; }
        else if (!strcmp(a, "--scaled") && v) { scaled = v; i++; }
        else if (!strcmp(a, "--scale") && v) {
            scale = !strcmp(v, "integer") ? FE_SCALE_INTEGER : !strcmp(v, "stretch") ? FE_SCALE_STRETCH : FE_SCALE_ASPECT;
            i++;
        }
        else if (!strcmp(a, "--save-dir") && v) { save_dir = v; i++; }
        else if (!strcmp(a, "--bios") && v) { bios = v; i++; }
        else if (!strcmp(a, "--frameskip") && v) { frameskip = atoi(v); i++; }
        else if (!strcmp(a, "--state-save") && v) {
            const char *at = strrchr(v, '@');
            if (!at) { fprintf(stderr, "--state-save FILE@FRAME\n"); return 2; }
            snprintf(state_save, sizeof state_save, "%.*s", (int)(at - v), v);
            state_at = atoi(at + 1);
            i++;
        }
        else if (!strcmp(a, "--state-load") && v) { state_load = v; i++; }
        else if (!strcmp(a, "--wav") && v) { wav = v; i++; }
        else if (!strcmp(a, "--then") && v) { then = v; i++; }
        else if (!strcmp(a, "--quiet")) s_quiet = 1;
        else if (!strcmp(a, "--save-hash")) save_hash = 1;
        else if (a[0] != '-' && !rom) rom = a;
        else { fprintf(stderr, "bad argument %s (see the top of host/gbarun.c)\n", a); return 2; }
    }
    if (!rom) { fprintf(stderr, "usage: gbarun ROM [options]\n"); return 2; }
    if (keys) nspans = load_keys(keys, spans, 1024);
    if (!save_dir) {
        const char *slash = strrchr(rom, '/');
        snprintf(dir, sizeof dir, "%.*s", slash ? (int)(slash - rom) : 1, slash ? rom : ".");
        save_dir = dir;
    }

    fe_config cfg = { save_dir, save_dir, log_cb, bios, frameskip, 0, 0 };
    fe_init(&cfg);
    int then_frames = frames;
    if (fe_load(rom) != 0) {
        fe_unload();                       // must release the core even after a failed load
        if (!then) return 1;
        frames = 0;
    }
    if (state_load && fe_state_load(state_load) != 0) return 1;
    if (save_hash) print_save_hash("loaded");

    FILE *wf = NULL;
    uint32_t wav_frames = 0;
    if (wav) {
        wf = fopen(wav, "wb");
        if (wf) fseek(wf, 44, SEEK_SET);
    }

    double t0 = now_s();
    uint32_t rendered = 0, last_seq = 0;
    for (int f = 1; f <= frames; f++) {
        unsigned mask = 0;
        for (int i = 0; i < nspans; i++)
            if (f >= spans[i].from && f < spans[i].to) mask |= spans[i].mask;
        fe_set_buttons(mask);
        if (frameskip < 0) fe_set_skip(f % 2 == 1);
        fe_run_frame();

        uint32_t seq;
        fe_frame(NULL, &seq);
        if (seq != last_seq) { rendered++; last_seq = seq; }

        int16_t buf[4096 * 2];
        size_t n;
        while ((n = fe_audio_take(buf, 4096)) > 0) {
            if (wf) { fwrite(buf, 4, n, wf); wav_frames += (uint32_t)n; }
        }

        // Saves after one emulated second without changes, as the app will do.
        fe_save_poll((uint64_t)f * 1000 / 60, 1000, 0);

        char key[16];
        snprintf(key, sizeof key, "%d", f);
        for (const char *p = hash_at; *p; ) {
            size_t len = strcspn(p, ",");
            if (len == strlen(key) && !strncmp(p, key, len))
                printf("frame %d hash %016llx\n", f, (unsigned long long)frame_hash());
            p += len;
            if (*p == ',') p++;
        }
        if (f == state_at && fe_state_save(state_save) != 0) return 1;
    }
    double dt = now_s() - t0;

    if (ppm) {
        unsigned pitch;
        const uint16_t *px = fe_frame(&pitch, NULL);
        write_ppm(ppm, px, FE_W, FE_H, pitch);
    }
    if (scaled) {
        static uint16_t out[FE_OUT_W * FE_OUT_H];
        unsigned pitch;
        const uint16_t *px = fe_frame(&pitch, NULL);
        fe_scale_fill_bars(out, FE_OUT_W, scale, 0);
        fe_scale(px, pitch, out, FE_OUT_W, scale);
        write_ppm(scaled, out, FE_OUT_W, FE_OUT_H, FE_OUT_W);
    }
    if (wf) {
        unsigned rate = fe_sample_rate();
        fseek(wf, 0, SEEK_SET);
        fwrite("RIFF", 1, 4, wf); put32(wf, 36 + wav_frames * 4); fwrite("WAVEfmt ", 1, 8, wf);
        put32(wf, 16); put16(wf, 1); put16(wf, 2); put32(wf, rate); put32(wf, rate * 4);
        put16(wf, 4); put16(wf, 16); fwrite("data", 1, 4, wf); put32(wf, wav_frames * 4);
        fclose(wf);
    }
    printf("frames %d rendered %u in %.3f s = %.0f fps (%.1fx real time), audio %u Hz\n",
           frames, rendered, dt, frames / dt, frames / dt / 59.7275, fe_sample_rate());
    printf("final hash %016llx\n", (unsigned long long)frame_hash());
    if (save_hash) print_save_hash("final");
    fe_unload();
    if (then) {
        fe_init(&cfg);
        if (fe_load(then) != 0) return 1;
        for (int f = 1; f <= then_frames; f++) { fe_set_buttons(0); fe_run_frame(); fe_audio_take(NULL, 0); }
        printf("then final hash %016llx\n", (unsigned long long)frame_hash());
        fe_unload();
    }
    return 0;
}

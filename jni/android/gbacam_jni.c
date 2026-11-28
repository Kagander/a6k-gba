// JNI entry points for com.a6kgba.Native. The Java side owns the screen, the keys and the
// menus; this side owns the log file, the emulation thread and the scaled blit.
#include <jni.h>
#include <android/bitmap.h>
#include <android/log.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "emu_thread.h"
#include "frontend.h"
#include "probe.h"
#include "scale.h"

#define TAG "gbacam"
#define JNIFN(name) Java_com_a6kgba_Native_##name

static char s_log_path[512];
static pthread_mutex_t s_log_mx = PTHREAD_MUTEX_INITIALIZER;

// One log for both sides: logcat (tag gbacam) and <card>/GBA/gbacam.log.
static void log_line(int level, const char *msg)
{
    static const int prio[] = { ANDROID_LOG_DEBUG, ANDROID_LOG_INFO, ANDROID_LOG_WARN, ANDROID_LOG_ERROR };
    __android_log_print(prio[level & 3], TAG, "%s", msg);
    if (level == FE_DEBUG) return;
    pthread_mutex_lock(&s_log_mx);
    if (s_log_path[0]) {
        // A real camera has no adb: this file is the only record, and the camera can lose
        // power or switch itself off at any time. On its card mount a file's size only
        // reaches the directory when the file is closed (fsync alone left 0 bytes), so
        // every line is opened, written, synced and closed. Lines are rare.
        int fd = open(s_log_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd >= 0) {
            char buf[600];
            struct timespec ts;
            clock_gettime(CLOCK_MONOTONIC, &ts);
            int n = snprintf(buf, sizeof buf, "%6ld.%03ld %s\n", (long)ts.tv_sec, ts.tv_nsec / 1000000, msg);
            if (n > (int)sizeof buf) n = sizeof buf;
            if (write(fd, buf, n) < 0) { }
            fsync(fd);
            close(fd);
        }
    }
    pthread_mutex_unlock(&s_log_mx);
}

static const char *jstr(JNIEnv *env, jstring s) { return s ? (*env)->GetStringUTFChars(env, s, NULL) : NULL; }
static void jfree(JNIEnv *env, jstring s, const char *c) { if (s && c) (*env)->ReleaseStringUTFChars(env, s, c); }

JNIEXPORT jint JNICALL JNIFN(start)(JNIEnv *env, jclass cls, jstring jdir, jstring jlog)
{
    const char *dir = jstr(env, jdir), *log = jstr(env, jlog);
    pthread_mutex_lock(&s_log_mx);
    if (!s_log_path[0] && log) {
        // Keep the previous session's log (it may hold a crash) as gbacam.old: 8.3 name.
        char old[600];
        const char *dot = strrchr(log, '.');
        snprintf(old, sizeof old, "%.*s.old", dot ? (int)(dot - log) : (int)strlen(log), log);
        unlink(old);
        rename(log, old);
        snprintf(s_log_path, sizeof s_log_path, "%s", log);
    }
    pthread_mutex_unlock(&s_log_mx);
    int r = emu_start(dir, log_line);
    jfree(env, jdir, dir);
    jfree(env, jlog, log);
    return r;
}

JNIEXPORT void JNICALL JNIFN(log)(JNIEnv *env, jclass cls, jstring jmsg)
{
    const char *m = jstr(env, jmsg);
    if (m) log_line(FE_INFO, m);
    jfree(env, jmsg, m);
}

JNIEXPORT jstring JNICALL JNIFN(probe)(JNIEnv *env, jclass cls)
{
    char buf[512];
    probe_run(buf, sizeof buf);
    return (*env)->NewStringUTF(env, buf);
}

JNIEXPORT jint JNICALL JNIFN(load)(JNIEnv *env, jclass cls, jstring jrom, jboolean dynarec, jstring jbios)
{
    const char *rom = jstr(env, jrom), *bios = jstr(env, jbios);
    int r = emu_load(rom, dynarec, bios);
    jfree(env, jrom, rom);
    jfree(env, jbios, bios);
    return r;
}

JNIEXPORT void JNICALL JNIFN(unload)(JNIEnv *env, jclass cls) { emu_unload(); }
JNIEXPORT void JNICALL JNIFN(pause)(JNIEnv *env, jclass cls, jboolean p) { emu_pause(p); }

JNIEXPORT jint JNICALL JNIFN(stateSave)(JNIEnv *env, jclass cls, jstring jp)
{
    const char *p = jstr(env, jp);
    int r = emu_state_save(p);
    jfree(env, jp, p);
    return r;
}

JNIEXPORT jint JNICALL JNIFN(stateLoad)(JNIEnv *env, jclass cls, jstring jp)
{
    const char *p = jstr(env, jp);
    int r = emu_state_load(p);
    jfree(env, jp, p);
    return r;
}

JNIEXPORT void JNICALL JNIFN(setButtons)(JNIEnv *env, jclass cls, jint m) { emu_set_buttons((unsigned)m); }
JNIEXPORT void JNICALL JNIFN(pulse)(JNIEnv *env, jclass cls, jint m, jint ms) { emu_pulse((unsigned)m, ms); }
JNIEXPORT void JNICALL JNIFN(setFast)(JNIEnv *env, jclass cls, jboolean on) { emu_set_fast(on); }
JNIEXPORT void JNICALL JNIFN(setSkipMode)(JNIEnv *env, jclass cls, jint mode) { emu_set_skip_mode(mode); }

// Scales the newest frame into a 640x480 RGB_565 bitmap. Returns true if the bitmap
// changed (a new frame, or force after a mode change, which also repaints the bars).
JNIEXPORT jboolean JNICALL JNIFN(blit)(JNIEnv *env, jclass cls, jobject bmp, jint mode, jboolean force)
{
    static uint16_t frame[FE_W * FE_H];
    static uint32_t seq;
    static int have;
    AndroidBitmapInfo info;
    void *px;
    int fresh = emu_take_frame(frame, &seq);
    if (fresh) have = 1;
    if (!fresh && !force) return JNI_FALSE;
    if (AndroidBitmap_getInfo(env, bmp, &info) < 0 || info.format != ANDROID_BITMAP_FORMAT_RGB_565
        || info.width != FE_OUT_W || info.height != FE_OUT_H)
        return JNI_FALSE;
    if (AndroidBitmap_lockPixels(env, bmp, &px) < 0) return JNI_FALSE;
    if (force) fe_scale_fill_bars(px, info.stride / 2, mode, 0);
    if (have) fe_scale(frame, FE_W, px, info.stride / 2, mode);
    AndroidBitmap_unlockPixels(env, bmp);
    return JNI_TRUE;
}

JNIEXPORT jfloatArray JNICALL JNIFN(stats)(JNIEnv *env, jclass cls)
{
    emu_stats s;
    emu_get_stats(&s);
    float v[5] = { s.emu_fps, s.render_fps, s.core_ms, s.behind_pct, (float)s.dynarec };
    jfloatArray a = (*env)->NewFloatArray(env, 5);
    (*env)->SetFloatArrayRegion(env, a, 0, 5, v);
    return a;
}

JNIEXPORT jstring JNICALL JNIFN(selftest)(JNIEnv *env, jclass cls, jstring jlist)
{
    static char out[4096];
    const char *list = jstr(env, jlist);
    emu_selftest(list, out, sizeof out);
    jfree(env, jlist, list);
    return (*env)->NewStringUTF(env, out);
}

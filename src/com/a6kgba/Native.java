package com.a6kgba;

import android.graphics.Bitmap;

/** The native side (jni/android/gbacam_jni.c). Every call is thread-safe. */
final class Native {
    static { System.loadLibrary("gbacam"); }

    private Native() { }

    /** Starts the emulation thread; log goes to logcat (tag gbacam) and logPath. */
    static native int start(String gbaDir, String logPath);
    static native void log(String msg);
    static native String probe();

    /** Loads a game (unloading any other). bios: "auto" or "builtin". 0 = ok. Blocks. */
    static native int load(String rom, boolean dynarec, String bios);
    /** Writes the battery save and frees the core. Blocks. */
    static native void unload();
    /** Pausing also writes the battery save. Blocks. */
    static native void pause(boolean paused);
    static native int stateSave(String path);
    static native int stateLoad(String path);

    /** GBA buttons held now (bits as in KeyMap). */
    static native void setButtons(int mask);
    /** Presses buttons for ms milliseconds (for dials, which send no hold). */
    static native void pulse(int mask, int ms);
    static native void setFast(boolean on);
    /** -1 = auto, n >= 0 = render one frame in n + 1. */
    static native void setSkipMode(int mode);

    /** Scales the newest frame into a 640x480 RGB_565 bitmap; true if it changed. */
    static native boolean blit(Bitmap bmp, int scaleMode, boolean force);
    /** {emulated fps, rendered fps, core ms per frame, % frames late, dynarec 0/1} */
    static native float[] stats();
    /** Runs a self-test list (see jni/android/emu_thread.c) and returns the report. */
    static native String selftest(String listPath);
}

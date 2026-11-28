package com.a6kgba;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.util.Log;
import android.view.KeyEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.Window;
import android.view.WindowManager;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.FileWriter;
import java.util.ArrayList;
import java.util.List;

/**
 * Phase 0 test app: a test pattern drawn by native code through the RGB565 path, an
 * on-screen log of every key event, and the platform probes. MENU quits.
 */
public class GbaActivity extends Activity implements SurfaceHolder.Callback, Runnable {

    static final String TAG = "gbacam";
    static final int W = 640, H = 480;

    // Camera scan codes (see AGENTS.md).
    static final int SC_MENU = 514, SC_MENU_ALT = 229;

    private static final String[] CARD_CANDIDATES = {
        "/sdcard", "/mnt/sdcard", "/mnt/sdcard0", "/mnt/sdcard1",
        "/mnt/ext_card", "/mnt/card", "/storage/sdcard0", "/mnt/media_rw/sdcard"
    };

    static { System.loadLibrary("gbacam"); }

    private native void nativeDrawPattern(Bitmap bmp, int frame);
    private native String nativeProbe();

    private SurfaceHolder holder;
    private Bitmap frame;
    private Thread loop;
    private volatile boolean running;
    private volatile int clearFrames = 8;
    private int dstX, dstY;
    private final Paint paint = new Paint();
    private final Paint text = new Paint();
    private final Paint shade = new Paint();

    private final List<String> info = new ArrayList<String>();
    private final List<String> keys = new ArrayList<String>();
    private File logFile;
    private String fpsLine = "";

    @Override
    protected void onCreate(Bundle s) {
        super.onCreate(s);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN
                           | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        SurfaceView view = new SurfaceView(this);
        holder = view.getHolder();
        holder.addCallback(this);
        // The camera's surface is RGB_565; any other bitmap format is converted and
        // dithered in software on every draw (99 ms per frame in DoomCam).
        holder.setFormat(PixelFormat.RGB_565);
        setContentView(view);
        frame = Bitmap.createBitmap(W, H, Bitmap.Config.RGB_565);
        paint.setDither(false);
        paint.setFilterBitmap(false);
        paint.setAntiAlias(false);
        text.setColor(Color.WHITE);
        text.setTextSize(13);
        text.setAntiAlias(true);
        shade.setColor(0xB0000000);
    }

    @Override
    protected void onResume() {
        super.onResume();
        broadcast("com.android.server.DAConnectionManagerService.AppInfoReceive", null, null);
        broadcast("com.android.server.DAConnectionManagerService.apo", "apo_info", "APO/NO");
    }

    @Override
    protected void onPause() {
        broadcast("com.android.server.DAConnectionManagerService.apo", "apo_info", "APO/NORMAL");
        super.onPause();
    }

    /** Registers the app with Sony's key router (AppInfoReceive) or sets auto power off. */
    private void broadcast(String action, String key, String value) {
        try {
            Intent i = new Intent(action);
            if (key == null) {
                i.putExtra("package_name", getComponentName().getPackageName());
                i.putExtra("class_name", getComponentName().getClassName());
            } else {
                i.putExtra(key, value);
            }
            sendBroadcast(i);
        } catch (Throwable t) { Log.e(TAG, "broadcast " + action, t); }
    }

    // ------------------------------------------------------------------ logging

    synchronized void log(String msg) {
        Log.i(TAG, msg);
        if (logFile == null) return;
        try {
            FileWriter w = new FileWriter(logFile, true);
            w.write(msg);
            w.write("\n");
            w.close();
        } catch (Throwable ignored) { }
    }

    void addInfo(String line) {
        synchronized (info) { info.add(line); }
        log(line);
    }

    // ---------------------------------------------------------------- lifecycle

    public void surfaceCreated(SurfaceHolder h) {
        if (loop == null) { running = true; loop = new Thread(this, "render"); loop.start(); }
    }

    public void surfaceChanged(SurfaceHolder h, int fmt, int w, int hh) {
        dstX = Math.max(0, (w - W) / 2);
        dstY = Math.max(0, (hh - H) / 2);
        clearFrames = 8;
        Log.i(TAG, "surface " + w + "x" + hh + " fmt=" + fmt);
        addInfo("surface " + w + "x" + hh + " format " + fmt);
    }

    public void surfaceDestroyed(SurfaceHolder h) { }

    @Override
    protected void onDestroy() {
        running = false;
        super.onDestroy();
    }

    // ------------------------------------------------------------------ storage

    private File findCard() {
        List<File> cands = new ArrayList<File>();
        try { cands.add(Environment.getExternalStorageDirectory()); } catch (Throwable ignored) { }
        for (int i = 0; i < CARD_CANDIDATES.length; i++) cands.add(new File(CARD_CANDIDATES[i]));
        for (int i = 0; i < cands.size(); i++) {
            File f = cands.get(i);
            if (f != null && f.isDirectory() && f.canWrite()) return f;
        }
        return null;
    }

    // ------------------------------------------------------------------- probes

    private void probes() {
        addInfo("android " + Build.VERSION.RELEASE + " sdk " + Build.VERSION.SDK_INT
                + " model " + Build.MODEL);
        try {
            String[] p = nativeProbe().split("\n");
            for (int i = 0; i < p.length; i++) addInfo(p[i]);
        } catch (Throwable t) { addInfo("native probe failed: " + t); }
        grep("/proc/cpuinfo", new String[] {"Processor", "model name", "BogoMIPS",
                "Features", "CPU part", "CPU revision", "Hardware"});
        grep("/proc/meminfo", new String[] {"MemTotal", "MemFree", "Cached"});
        addInfo("java heap max " + (Runtime.getRuntime().maxMemory() >> 20) + " MB");
        new Thread(new AudioProbe(this), "audio-probe").start();
    }

    // Static nested classes only, no inner or anonymous ones: javac 21 gives their
    // constructors a MethodParameters entry without a name, and d8 2.1.7 crashes on it.
    static final class AudioProbe implements Runnable {
        final GbaActivity a;
        AudioProbe(GbaActivity a) { this.a = a; }
        public void run() { a.audioProbe(); }
    }

    private void grep(String path, String[] prefixes) {
        try {
            BufferedReader r = new BufferedReader(new FileReader(path));
            String line;
            List<String> seen = new ArrayList<String>();
            while ((line = r.readLine()) != null) {
                for (int i = 0; i < prefixes.length; i++) {
                    if (line.startsWith(prefixes[i])) {
                        String l = line.replaceAll("\\s+", " ").trim();
                        if (!seen.contains(l)) { seen.add(l); addInfo(l); }
                    }
                }
            }
            r.close();
        } catch (Throwable t) { addInfo(path + ": " + t); }
    }

    /**
     * Opens a streaming AudioTrack and writes one second of a quiet 440 Hz tone.
     * A write that never returns means nothing consumes the samples.
     */
    void audioProbe() {
        AudioWriter aw = new AudioWriter(this);
        Thread w = new Thread(aw, "audio-write");
        w.start();
        try { w.join(4000); } catch (InterruptedException ignored) { }
        if (w.isAlive()) {
            AudioTrack t = aw.track;
            addInfo("audio write still blocked after 4 s, head "
                    + (t != null ? t.getPlaybackHeadPosition() : -1));
        }
        try {
            Thread.sleep(500);
            if (aw.track != null) { aw.track.stop(); aw.track.release(); }
        } catch (Throwable ignored) { }
    }

    static final class AudioWriter implements Runnable {
        final GbaActivity a;
        volatile AudioTrack track;
        AudioWriter(GbaActivity a) { this.a = a; }
        void addInfo(String s) { a.addInfo(s); }

        public void run() {
            final int rate = 32768;
            try {
                int min = AudioTrack.getMinBufferSize(rate, AudioFormat.CHANNEL_OUT_MONO,
                        AudioFormat.ENCODING_PCM_16BIT);
                addInfo("audio min buffer " + min + " bytes at " + rate + " Hz");
                AudioTrack t = new AudioTrack(AudioManager.STREAM_MUSIC, rate,
                        AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT,
                        Math.max(min, 8192), AudioTrack.MODE_STREAM);
                track = t;
                addInfo("audio state " + t.getState() + " (1 = initialised)");
                if (t.getState() != AudioTrack.STATE_INITIALIZED) return;
                short[] pcm = new short[rate];
                for (int i = 0; i < pcm.length; i++)
                    pcm[i] = (short) (3000 * Math.sin(2 * Math.PI * 440 * i / rate));
                t.play();
                long t0 = System.currentTimeMillis();
                int n = t.write(pcm, 0, pcm.length);
                long took = System.currentTimeMillis() - t0;
                addInfo("audio wrote " + n + " samples in " + took + " ms, head "
                        + t.getPlaybackHeadPosition());
            } catch (Throwable e) { addInfo("audio failed: " + e); }
        }
    }

    // -------------------------------------------------------------- render loop

    public void run() {
        File card = findCard();
        if (card != null) {
            File dir = new File(card, "GBA");
            if (!dir.isDirectory()) dir.mkdirs();
            logFile = new File(dir.isDirectory() ? dir : card, "gbacam.log");
            try { if (logFile.exists()) logFile.delete(); } catch (Throwable ignored) { }
        }
        log("=== gbacam phase 0 ===");
        addInfo("card " + (card != null ? card.getAbsolutePath() : "none") + ", log "
                + (logFile != null ? logFile.getAbsolutePath() : "none"));
        probes();

        int n = 0;
        long t0 = System.currentTimeMillis(), tDraw = 0, tLock = 0, tPost = 0;
        while (running) {
            long a = System.currentTimeMillis();
            nativeDrawPattern(frame, n);
            long b = System.currentTimeMillis();
            Canvas c = holder.lockCanvas();
            long d = System.currentTimeMillis();
            if (c == null) { try { Thread.sleep(20); } catch (InterruptedException ignored) { } continue; }
            if (clearFrames > 0) { c.drawColor(Color.BLACK); clearFrames--; }
            c.drawBitmap(frame, dstX, dstY, paint);
            overlay(c);
            long e = System.currentTimeMillis();
            holder.unlockCanvasAndPost(c);
            tDraw += b - a;
            tLock += d - b;
            tPost += System.currentTimeMillis() - e;
            if (++n % 300 == 0) {
                long now = System.currentTimeMillis();
                fpsLine = "fps " + (300000L / Math.max(1, now - t0)) + "  ms/frame: pattern "
                        + (tDraw / 300) + " lock " + (tLock / 300) + " post " + (tPost / 300);
                log(fpsLine);
                t0 = now;
                tDraw = tLock = tPost = 0;
            }
        }
    }

    private void overlay(Canvas c) {
        // Probe results and fps from the top; the last key events in a box at the bottom.
        final int step = 14;
        int x = dstX + 64, y = dstY + 74;
        int lines;
        synchronized (info) { lines = info.size(); }
        c.drawRect(x - 4, y - 12, dstX + W - 64, y + step * (lines + 1) - 8, shade);
        synchronized (info) {
            for (int i = 0; i < info.size(); i++, y += step) c.drawText(info.get(i), x, y, text);
        }
        c.drawText(fpsLine, x, y, text);
        synchronized (keys) {
            y = dstY + H - 8 - step * (keys.size() - 1);
            c.drawRect(dstX + W - 260, y - 12, dstX + W - 60, dstY + H - 4, shade);
            for (int i = 0; i < keys.size(); i++, y += step) c.drawText(keys.get(i), dstX + W - 256, y, text);
        }
    }

    // -------------------------------------------------------------------- input

    // Handle keys here instead of through super.dispatchKeyEvent(): otherwise the camera
    // UI receives some of them (see AGENTS.md).
    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int sc = e.getScanCode();
        String what = e.getAction() == KeyEvent.ACTION_DOWN ? "down" :
                      e.getAction() == KeyEvent.ACTION_UP ? "up" : "act" + e.getAction();
        String line = what + " sc=" + sc + " kc=" + e.getKeyCode() + " rep=" + e.getRepeatCount();
        synchronized (keys) {
            keys.add(line);
            while (keys.size() > 5) keys.remove(0);
        }
        log("key " + line);
        if (e.getAction() == KeyEvent.ACTION_UP && (sc == SC_MENU || sc == SC_MENU_ALT)) {
            running = false;
            finish();
        }
        return true;
    }
}

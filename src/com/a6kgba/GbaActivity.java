package com.a6kgba;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.os.Bundle;
import android.os.Environment;
import android.util.Log;
import android.view.KeyEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.Window;
import android.view.WindowManager;

import java.io.File;
import java.io.FileOutputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;

/**
 * The whole app: a game list, the game, and an emulator menu over the game (Playback).
 *
 * Threads: the UI thread only turns key events into state changes and queued actions.
 * The render thread runs queued actions (they may block on the native side), blits the
 * newest emulated frame and draws the list and menu. The emulation itself runs on a
 * native thread (jni/android/emu_thread.c).
 *
 * Only static nested classes here: d8 2.1.7 cannot dex inner or anonymous classes
 * compiled by javac 21 (AGENTS.md).
 */
public class GbaActivity extends Activity implements SurfaceHolder.Callback, Runnable {

    static final String TAG = "gbacam";
    static final int W = 640, H = 480;

    static final int MODE_BUSY = 0, MODE_LIST = 1, MODE_GAME = 2, MODE_MENU = 3, MODE_REPORT = 4, MODE_CONTROLS = 5;

    // Queued actions, run on the render thread.
    static final int ACT_NONE = 0, ACT_START_GAME = 1, ACT_OPEN_MENU = 2, ACT_RESUME = 3,
            ACT_STATE_SAVE = 4, ACT_STATE_LOAD = 5, ACT_TO_LIST = 6, ACT_QUIT = 7, ACT_APPLY = 8;

    // The emulator menu, in menuKey() order.
    static final String[] MENU_ITEMS = { "Resume", "Save state", "Load state", "Scale", "Frame skip",
            "Recompiler", "Speed overlay", "Controls", "Choose another game", "Quit" };
    static final String[][] CONTROLS = {
        { "D-PAD", "D-pad" }, { "SHUTTER", "A" }, { "C1", "B" }, { "AEL", "Start" }, { "FN", "Select" },
        { "DIAL / WHEEL", "L and R (one press per click)" }, { "TRASH (HOLD)", "Fast-forward" },
        { "PLAYBACK", "Emulator menu" }, { "MENU", "Save and quit" },
    };

    private static final String[] CARD_CANDIDATES = {
        "/sdcard", "/mnt/sdcard", "/mnt/sdcard0", "/mnt/sdcard1", "/mnt/ext_card", "/mnt/card",
        "/storage/sdcard0", "/mnt/media_rw/sdcard"
    };

    private SurfaceHolder holder;
    private Bitmap frame;
    private Thread renderThread;
    private volatile boolean running;
    private int dstX, dstY;

    private final Paint plain = new Paint();

    // State shared between the UI thread and the render thread (guarded by "this").
    private int mode = MODE_BUSY;
    private String busyText = "Starting", busyDetail;
    private String[] slotInfo = { "", "Empty", "Empty" };   // save-state slots 1, 2
    private boolean loadedDynarec;
    private int action = ACT_NONE, actionArg;
    private int listSel, listTop, menuSel, stateSlot = 1, controlsReturn = MODE_LIST;
    private String status = "";
    private String report = "";
    private int redraw = 3;              // frames to draw (the surface rotates 2-3 buffers)
    private boolean forceBars = true;
    private boolean quitting;
    private int held;                    // GBA buttons held down

    private File gbaDir;
    private Settings settings;
    private final KeyMap keys = new KeyMap();
    private final List<File> roms = new ArrayList<File>();
    private final List<String> titles = new ArrayList<String>();
    private int[] badges = new int[0];   // bit 0: battery save, bit 1: save state
    private File current;                // the game loaded in the core

    // ----------------------------------------------------------------- lifecycle

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN
                | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        SurfaceView view = new SurfaceView(this);
        holder = view.getHolder();
        holder.addCallback(this);
        holder.setFormat(PixelFormat.RGB_565);   // the panel's format: no conversion per draw
        setContentView(view);
        frame = Bitmap.createBitmap(W, H, Bitmap.Config.RGB_565);

        plain.setDither(false);
        plain.setFilterBitmap(false);
    }

    @Override
    protected void onResume() {
        super.onResume();
        broadcast("com.android.server.DAConnectionManagerService.AppInfoReceive", null, null);
        broadcast("com.android.server.DAConnectionManagerService.apo", "apo_info", "APO/NO");
        synchronized (this) {
            if (mode == MODE_GAME && current != null) Native.pause(false);
            redraw = 3;
            forceBars = true;
        }
    }

    @Override
    protected void onPause() {
        synchronized (this) {
            if (current != null && mode == MODE_GAME) Native.pause(true);   // also saves
            if (settings != null) settings.save();
        }
        broadcast("com.android.server.DAConnectionManagerService.apo", "apo_info", "APO/NORMAL");
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        running = false;
        super.onDestroy();
        // The core cannot be shut down from here safely while the process lives on, and
        // a fresh process is what the camera expects on the next start.
        if (quitting) android.os.Process.killProcess(android.os.Process.myPid());
    }

    public void surfaceCreated(SurfaceHolder h) {
        if (renderThread == null) {
            running = true;
            renderThread = new Thread(this, "render");
            renderThread.start();
        }
    }

    public void surfaceChanged(SurfaceHolder h, int fmt, int w, int hh) {
        dstX = Math.max(0, (w - W) / 2);
        dstY = Math.max(0, (hh - H) / 2);
        synchronized (this) { redraw = 3; forceBars = true; }
    }

    public void surfaceDestroyed(SurfaceHolder h) { }

    /** Registers with Sony's key router, or sets auto power off. */
    private void broadcast(String act, String key, String value) {
        try {
            Intent i = new Intent(act);
            if (key == null) {
                i.putExtra("package_name", getComponentName().getPackageName());
                i.putExtra("class_name", getComponentName().getClassName());
            } else {
                i.putExtra(key, value);
            }
            sendBroadcast(i);
        } catch (Throwable t) { Log.e(TAG, "broadcast " + act, t); }
    }

    // ------------------------------------------------------------------- setup

    private File findCard() {
        List<File> c = new ArrayList<File>();
        try { c.add(Environment.getExternalStorageDirectory()); } catch (Throwable ignored) { }
        for (int i = 0; i < CARD_CANDIDATES.length; i++) c.add(new File(CARD_CANDIDATES[i]));
        for (int i = 0; i < c.size(); i++) {
            File f = c.get(i);
            if (f != null && f.isDirectory() && f.canWrite()) return f;
        }
        return null;
    }

    // Raw Comparator on purpose: a generic one gets a synthetic bridge method, and javac 21
    // gives that a MethodParameters entry d8 2.1.7 crashes on.
    @SuppressWarnings("rawtypes")
    static final class ByName implements Comparator {
        public int compare(Object a, Object b) {
            return ((File) a).getName().compareToIgnoreCase(((File) b).getName());
        }
    }

    @SuppressWarnings("unchecked")
    private static void sortByName(List<File> l) { Collections.sort(l, new ByName()); }

    /**
     * The game's title from its header (12 characters at 0xA0). The camera sees only the
     * card's 8.3 short names (UCITY-~3.GBA), so the header is the readable name.
     */
    private static String romTitle(File f) {
        byte[] b = new byte[12];
        try {
            java.io.RandomAccessFile r = new java.io.RandomAccessFile(f, "r");
            r.seek(0xA0);
            int n = r.read(b);
            r.close();
            StringBuilder sb = new StringBuilder();
            for (int i = 0; i < n; i++) {
                int c = b[i] & 0xFF;
                if (c == 0) break;
                sb.append(c >= 32 && c < 127 ? (char) c : ' ');
            }
            String t = sb.toString().trim();
            if (t.length() > 0) return t;
        } catch (Throwable ignored) { }
        return baseName(f);
    }

    private static boolean isRom(File f) {
        String n = f.getName().toLowerCase();
        return f.isFile() && (n.endsWith(".gba") || n.endsWith(".agb")) && !isAppleDouble(f);
    }

    /** "._NAME" files macOS leaves on FAT cards; the camera sees them as _NAME~1.GBA. */
    private static boolean isAppleDouble(File f) {
        byte[] b = new byte[4];
        try {
            java.io.FileInputStream in = new java.io.FileInputStream(f);
            int n = in.read(b);
            in.close();
            return n == 4 && b[0] == 0 && b[1] == 5 && b[2] == 0x16 && b[3] == 7;
        } catch (Throwable t) { return false; }
    }

    /** Games in /GBA and one folder level below it (not the app's own folders). */
    private void scanRoms() {
        List<File> found = new ArrayList<File>();
        File[] top = gbaDir.listFiles();
        if (top != null) {
            for (int i = 0; i < top.length; i++) {
                File f = top[i];
                String n = f.getName().toLowerCase();
                if (isRom(f)) found.add(f);
                else if (f.isDirectory() && !n.equals("saves") && !n.equals("states") && !n.equals("selftest")) {
                    File[] sub = f.listFiles();
                    if (sub != null) for (int j = 0; j < sub.length; j++) if (isRom(sub[j])) found.add(sub[j]);
                }
            }
        }
        sortByName(found);
        List<String> names = new ArrayList<String>();
        int[] b = new int[found.size()];
        File saves = new File(gbaDir, "saves"), states = new File(gbaDir, "states");
        for (int i = 0; i < found.size(); i++) {
            names.add(romTitle(found.get(i)));
            String n = baseName(found.get(i));
            if (new File(saves, n + ".sav").isFile()) b[i] |= 1;
            if (new File(states, n + ".st1").isFile() || new File(states, n + ".st2").isFile()) b[i] |= 2;
        }
        synchronized (this) {
            roms.clear();
            roms.addAll(found);
            titles.clear();
            titles.addAll(names);
            badges = b;
            listSel = 0;
            for (int i = 0; i < roms.size(); i++)
                if (roms.get(i).getAbsolutePath().equals(settings.last)) listSel = i;
            listTop = Math.max(0, listSel - 5);
        }
    }

    private boolean setup() {
        File card = findCard();
        if (card == null) { setBusy("No writable memory card found."); return false; }
        gbaDir = new File(card, "GBA");
        if (!gbaDir.isDirectory() && !gbaDir.mkdirs()) { setBusy("Cannot create " + gbaDir); return false; }
        new File(gbaDir, "saves").mkdirs();
        new File(gbaDir, "states").mkdirs();
        Native.start(gbaDir.getAbsolutePath(), new File(gbaDir, "gbacam.log").getAbsolutePath());
        Native.log("=== A6K GBA start, card " + card);
        String[] p = Native.probe().split("\n");
        for (int i = 0; i < p.length; i++) Native.log("probe: " + p[i]);
        logMounts(card);
        settings = new Settings(new File(gbaDir, "gbacam.cfg"));
        settings.load();
        int k = keys.load(new File(gbaDir, "keys.cfg"));
        if (k > 0) Native.log("keys.cfg: " + k + " mappings");

        File st = new File(new File(gbaDir, "selftest"), "selftest.txt");
        if (st.isFile()) {
            setBusy("Running the self-test", "Every test ROM, interpreter and recompiler");
            String r = Native.selftest(st.getAbsolutePath());
            writeText(new File(st.getParentFile(), "result.txt"), r);
            synchronized (this) { report = r; mode = MODE_REPORT; redraw = 3; }
        }
        scanRoms();
        synchronized (this) { if (mode != MODE_REPORT) { mode = MODE_LIST; redraw = 3; } }
        return true;
    }

    /** The card's line from /proc/mounts: which filesystem driver the camera uses for it. */
    private static void logMounts(File card) {
        try {
            java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader("/proc/mounts"));
            String line;
            while ((line = r.readLine()) != null)
                if (line.indexOf("sdcard") >= 0 || line.indexOf(card.getAbsolutePath()) >= 0) Native.log("mount: " + line);
            r.close();
        } catch (Throwable ignored) { }
    }

    private static void writeText(File f, String s) {
        try {
            FileOutputStream o = new FileOutputStream(f);
            o.write(s.getBytes("UTF-8"));
            o.getFD().sync();
            o.close();
        } catch (Throwable ignored) { }
    }

    private void setBusy(String s) { setBusy(s, null); }

    /**
     * Shows a busy screen. Called on the render thread right before a call that blocks it
     * (self-test, loading, saving), so it paints at once instead of waiting for the loop.
     */
    private void setBusy(String s, String detail) {
        synchronized (this) {
            busyText = s;
            busyDetail = detail;
            mode = MODE_BUSY;
            redraw = 3;
        }
        if (Thread.currentThread() != renderThread) return;
        for (int i = 0; i < 2; i++) {             // the surface rotates its buffers
            Canvas c = holder.lockCanvas();
            if (c == null) return;
            drawScreen(c, MODE_BUSY);
            holder.unlockCanvasAndPost(c);
        }
    }

    /** "Empty", or when the slot was saved. */
    private void refreshSlots() {
        // Date and time always: the card's file times and the camera clock need not agree
        // on what "today" is.
        java.text.SimpleDateFormat when = new java.text.SimpleDateFormat("d MMM  HH:mm");
        String[] info = { "", "Empty", "Empty" };
        for (int slot = 1; slot <= 2; slot++) {
            File f = current != null ? stateFile(slot) : null;
            if (f != null && f.isFile()) info[slot] = when.format(new java.util.Date(f.lastModified()));
        }
        synchronized (this) { slotInfo = info; }
    }

    // ------------------------------------------------------------------ actions

    private synchronized void queue(int a, int arg) { action = a; actionArg = arg; }

    private static String baseName(File f) {
        String n = f.getName();
        int dot = n.lastIndexOf('.');
        return dot > 0 ? n.substring(0, dot) : n;
    }

    private File stateFile(int slot) {
        return new File(new File(gbaDir, "states"), baseName(current) + ".st" + slot);
    }

    private void runAction(int a, int arg) {
        switch (a) {
        case ACT_START_GAME: {
            File rom;
            synchronized (this) { rom = roms.get(arg); }
            String title;
            synchronized (this) { title = titles.get(arg); }
            setBusy("Loading", title);
            Native.setButtons(0);
            Native.setSkipMode(settings.skipMode());
            int r = Native.load(rom.getAbsolutePath(), settings.dynarec, "auto");
            synchronized (this) {
                if (r != 0) {
                    current = null;
                    mode = MODE_LIST;
                    status = "Could not load " + rom.getName();
                } else {
                    current = rom;
                    loadedDynarec = settings.dynarec;
                    settings.last = rom.getAbsolutePath();
                    settings.save();
                    mode = MODE_GAME;
                    status = "";
                    held = 0;
                }
                forceBars = true;
                redraw = 3;
            }
            break;
        }
        case ACT_OPEN_MENU:
            Native.pause(true);                       // also writes the battery save
            refreshSlots();
            synchronized (this) { mode = MODE_MENU; menuSel = 0; status = ""; redraw = 3; }
            break;
        case ACT_RESUME:
            synchronized (this) { held = 0; mode = MODE_GAME; forceBars = true; redraw = 3; }
            Native.setButtons(0);
            Native.pause(false);
            break;
        case ACT_STATE_SAVE: {
            int r = Native.stateSave(stateFile(arg).getAbsolutePath());
            refreshSlots();
            synchronized (this) { status = r == 0 ? "Saved to slot " + arg : "Could not save to slot " + arg; redraw = 3; }
            break;
        }
        case ACT_STATE_LOAD: {
            File f = stateFile(arg);
            int r = f.isFile() ? Native.stateLoad(f.getAbsolutePath()) : -1;
            if (r == 0) { runAction(ACT_RESUME, 0); return; }
            synchronized (this) { status = f.isFile() ? "Could not load slot " + arg : "No state in slot " + arg + " yet"; redraw = 3; }
            break;
        }
        case ACT_APPLY:
            Native.setSkipMode(settings.skipMode());
            settings.save();
            synchronized (this) { forceBars = true; redraw = 3; }
            break;
        case ACT_TO_LIST:
            setBusy("Saving", "Back to the game list");
            Native.unload();
            synchronized (this) { current = null; }
            scanRoms();
            synchronized (this) { mode = MODE_LIST; redraw = 3; }
            break;
        case ACT_QUIT:
            setBusy("Saving", "See you later");
            if (current != null) Native.unload();
            settings.save();
            Native.log("quit");
            quitting = true;
            running = false;
            finish();
            break;
        }
    }

    // -------------------------------------------------------------- render loop

    public void run() {
        try {
            if (!setup()) { drawLoopUntilQuit(); return; }
            long fpsT0 = System.currentTimeMillis();
            int shown = 0;
            float shownFps = 0;
            while (running) {
                int a, arg, m;
                boolean bars;
                synchronized (this) {
                    a = action; arg = actionArg; action = ACT_NONE;
                    m = mode; bars = forceBars; forceBars = false;
                }
                if (a != ACT_NONE) { runAction(a, arg); continue; }

                long now = System.currentTimeMillis();
                if (now - fpsT0 >= 1000) { shownFps = shown * 1000f / (now - fpsT0); shown = 0; fpsT0 = now; }

                if (m == MODE_GAME) {
                    boolean changed = Native.blit(frame, settings.scale, bars);
                    boolean again;
                    synchronized (this) { again = redraw > 0; if (again) redraw--; }
                    if (!changed && !again) { sleep(3); continue; }
                    Canvas c = holder.lockCanvas();
                    if (c == null) { sleep(20); continue; }
                    c.drawColor(Color.BLACK);
                    c.drawBitmap(frame, dstX, dstY, plain);
                    if (settings.showSpeed) drawSpeed(c, shownFps);
                    holder.unlockCanvasAndPost(c);
                    shown++;
                } else {
                    boolean draw;
                    synchronized (this) { draw = redraw > 0; if (draw) redraw--; }
                    if (!draw) { sleep(15); continue; }
                    if (m == MODE_MENU && bars) Native.blit(frame, settings.scale, true);
                    Canvas c = holder.lockCanvas();
                    if (c == null) { sleep(20); continue; }
                    drawScreen(c, m);
                    holder.unlockCanvasAndPost(c);
                }
            }
        } catch (Throwable t) {
            Native.log("render thread died: " + Log.getStackTraceString(t));
            setBusy("Error: " + t);
            drawLoopUntilQuit();
        }
    }

    private void drawLoopUntilQuit() {
        while (running) {
            boolean draw;
            synchronized (this) { draw = redraw > 0; if (draw) redraw--; }
            if (draw) {
                Canvas c = holder.lockCanvas();
                if (c != null) { drawScreen(c, MODE_BUSY); holder.unlockCanvasAndPost(c); }
            }
            sleep(50);
        }
    }

    private static void sleep(long ms) {
        try { Thread.sleep(ms); } catch (InterruptedException ignored) { }
    }

    // ----------------------------------------------------------------- drawing

    private void drawSpeed(Canvas c, float shownFps) {
        float[] s = Native.stats();
        Ui.begin(c, dstX, dstY);
        Ui.speed(c, s[0], shownFps, s[2], s[3], s[4] > 0);
        Ui.end(c);
    }

    private static final String[] SCALE_LABELS = { "Aspect", "Integer", "Stretch" };
    private static final String[] SKIP_LABELS = { "Auto", "Off", "1", "2", "3" };

    private String menuValue(int item) {
        switch (item) {
        case 1: case 2: return "Slot " + stateSlot + "  \u00B7  " + slotInfo[stateSlot];
        case 3: return SCALE_LABELS[settings.scale];
        case 4: return SKIP_LABELS[settings.skip];
        case 5: return (settings.dynarec ? "On" : "Off") + (settings.dynarec != loadedDynarec ? " (next game)" : "");
        case 6: return settings.showSpeed ? "On" : "Off";
        default: return null;
        }
    }

    private synchronized void drawScreen(Canvas c, int m) {
        c.drawColor(Color.BLACK);
        if (m == MODE_MENU) c.drawBitmap(frame, dstX, dstY, plain);
        Ui.begin(c, dstX, dstY);
        switch (m) {
        case MODE_BUSY:
            Ui.busy(c, busyText, busyDetail);
            break;
        case MODE_LIST: {
            final int rows = 6;
            if (listSel < listTop) listTop = listSel;
            if (listSel >= listTop + rows) listTop = listSel - rows + 1;
            String[] t = titles.toArray(new String[titles.size()]);
            String[] f = new String[roms.size()];
            for (int i = 0; i < f.length; i++) f[i] = roms.get(i).getName();
            Ui.gameList(c, t, f, badges, listSel, listTop, rows,
                    gbaDir != null ? gbaDir.getAbsolutePath() : "", status);
            break;
        }
        case MODE_MENU: {
            String[] values = new String[MENU_ITEMS.length];
            int[] kinds = new int[MENU_ITEMS.length];
            for (int i = 0; i < MENU_ITEMS.length; i++) {
                kinds[i] = (i >= 1 && i <= 6) ? Ui.ROW_VALUE : Ui.ROW_ACTION;
                values[i] = menuValue(i);
            }
            String game = current != null ? titleOf(current) : "";
            Ui.menu(c, game, MENU_ITEMS, values, kinds, menuSel, status);
            break;
        }
        case MODE_CONTROLS:
            Ui.controls(c, CONTROLS, null);
            break;
        case MODE_REPORT:
            Ui.report(c, report);
            break;
        }
        Ui.end(c);
    }

    private String titleOf(File rom) {
        int i = roms.indexOf(rom);
        return i >= 0 ? titles.get(i) : baseName(rom);
    }

    // -------------------------------------------------------------------- input

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int sc = e.getScanCode();
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        if (e.getAction() != KeyEvent.ACTION_DOWN && e.getAction() != KeyEvent.ACTION_UP) return true;
        synchronized (this) {
            switch (mode) {
            case MODE_GAME: gameKey(sc, down, e.getRepeatCount()); break;
            case MODE_LIST: if (down) listKey(sc); break;
            case MODE_MENU: if (down) menuKey(sc); break;
            case MODE_REPORT: if (!down) { mode = MODE_LIST; redraw = 3; } break;
            case MODE_CONTROLS: if (down) { mode = controlsReturn; redraw = 3; } break;
            default: break;
            }
        }
        return true;   // nothing reaches the camera UI
    }

    private void gameKey(int sc, boolean down, int repeat) {
        int a = keys.get(sc);
        if (a > 0) {
            if (KeyMap.isDial(sc)) { if (down) Native.pulse(a, 150); return; }
            if (down) held |= a; else held &= ~a;
            Native.setButtons(held);
        } else if (a == KeyMap.FAST) {
            Native.setFast(down);
        } else if (a == KeyMap.MENU && down && repeat == 0) {
            Native.setFast(false);
            queue(ACT_OPEN_MENU, 0);
        } else if (a == KeyMap.QUIT && !down) {
            queue(ACT_QUIT, 0);
        }
    }

    private void listKey(int sc) {
        int n = roms.size();
        if (sc == KeyMap.SC_UP && n > 0) listSel = (listSel + n - 1) % n;
        else if (sc == KeyMap.SC_DOWN && n > 0) listSel = (listSel + 1) % n;
        else if (sc == KeyMap.SC_LEFT && n > 0) listSel = Math.max(0, listSel - 12);
        else if (sc == KeyMap.SC_RIGHT && n > 0) listSel = Math.min(n - 1, listSel + 12);
        else if (KeyMap.isConfirm(sc) && n > 0) queue(ACT_START_GAME, listSel);
        else if (sc == KeyMap.SC_FN) { controlsReturn = MODE_LIST; mode = MODE_CONTROLS; }
        else if (sc == KeyMap.SC_MENU || sc == KeyMap.SC_MENU2) queue(ACT_QUIT, 0);
        redraw = 3;
    }

    private void menuKey(int sc) {
        int n = MENU_ITEMS.length;
        int dir = sc == KeyMap.SC_RIGHT ? 1 : sc == KeyMap.SC_LEFT ? -1 : 0;
        if (sc == KeyMap.SC_UP) menuSel = (menuSel + n - 1) % n;
        else if (sc == KeyMap.SC_DOWN) menuSel = (menuSel + 1) % n;
        else if (KeyMap.isBack(sc)) queue(ACT_RESUME, 0);
        else if (sc == KeyMap.SC_MENU || sc == KeyMap.SC_MENU2) queue(ACT_QUIT, 0);
        else if (KeyMap.isConfirm(sc) || dir != 0) {
            if (dir == 0) dir = 1;
            switch (menuSel) {
            case 0: if (KeyMap.isConfirm(sc)) queue(ACT_RESUME, 0); break;
            case 1: case 2:
                if (KeyMap.isConfirm(sc)) queue(menuSel == 1 ? ACT_STATE_SAVE : ACT_STATE_LOAD, stateSlot);
                else stateSlot = 3 - stateSlot;
                break;
            case 3: settings.scale = (settings.scale + 3 + dir) % 3; queue(ACT_APPLY, 0); break;
            case 4: settings.skip = (settings.skip + 5 + dir) % 5; queue(ACT_APPLY, 0); break;
            case 5: settings.dynarec = !settings.dynarec; queue(ACT_APPLY, 0); break;
            case 6: settings.showSpeed = !settings.showSpeed; queue(ACT_APPLY, 0); break;
            case 7: if (KeyMap.isConfirm(sc)) { controlsReturn = MODE_MENU; mode = MODE_CONTROLS; } break;
            case 8: if (KeyMap.isConfirm(sc)) queue(ACT_TO_LIST, 0); break;
            case 9: if (KeyMap.isConfirm(sc)) queue(ACT_QUIT, 0); break;
            }
        }
        redraw = 3;
    }
}

package com.a6kgba;

import android.util.SparseIntArray;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;

/**
 * Camera scan code -> GBA button or app action. Defaults below; <card>/GBA/keys.cfg can
 * override any line as "SCANCODE ACTION" (actions: A B L R START SELECT UP DOWN LEFT
 * RIGHT FAST MENU QUIT NONE).
 */
final class KeyMap {
    // GBA buttons, the bits the frontend expects (libretro joypad ids).
    static final int B = 1, SELECT = 1 << 2, START = 1 << 3, UP = 1 << 4, DOWN = 1 << 5,
            LEFT = 1 << 6, RIGHT = 1 << 7, A = 1 << 8, L = 1 << 10, R = 1 << 11;
    // App actions (negative so they never collide with button bits).
    static final int NONE = 0, MENU = -1, QUIT = -2, FAST = -3;

    // Scan codes (AGENTS.md).
    static final int SC_UP = 103, SC_DOWN = 108, SC_LEFT = 105, SC_RIGHT = 106, SC_CENTER = 232,
            SC_S1 = 516, SC_S1B = 517, SC_S2 = 518, SC_MENU = 514, SC_MENU2 = 229,
            SC_TRASH = 595, SC_TRASH2 = 513, SC_FN = 520, SC_AEL = 532, SC_C1 = 622,
            SC_PLAY = 207, SC_MOVIE = 515,
            SC_WHEEL_CW = 528, SC_WHEEL_CCW = 529, SC_KURU_CW = 522, SC_KURU_CCW = 523,
            SC_DIAL_A = 525, SC_DIAL_B = 526;

    private static final String[] NAMES = { "A", "B", "L", "R", "START", "SELECT", "UP", "DOWN",
            "LEFT", "RIGHT", "FAST", "MENU", "QUIT", "NONE" };
    private static final int[] VALUES = { A, B, L, R, START, SELECT, UP, DOWN, LEFT, RIGHT,
            FAST, MENU, QUIT, NONE };

    private final SparseIntArray map = new SparseIntArray();

    KeyMap() {
        map.put(SC_UP, UP);
        map.put(SC_DOWN, DOWN);
        map.put(SC_LEFT, LEFT);
        map.put(SC_RIGHT, RIGHT);
        map.put(SC_S2, A);              // shutter full press
        map.put(SC_S1, NONE);           // half press: swallowed (it also arrives with a full press)
        map.put(SC_S1B, NONE);
        map.put(SC_C1, B);
        map.put(SC_AEL, START);
        map.put(SC_FN, SELECT);
        map.put(SC_DIAL_A, L);          // top dial, one click = a short press
        map.put(SC_DIAL_B, R);
        map.put(SC_WHEEL_CCW, L);       // rear wheel
        map.put(SC_WHEEL_CW, R);
        map.put(SC_KURU_CCW, L);
        map.put(SC_KURU_CW, R);
        map.put(SC_PLAY, MENU);
        map.put(SC_TRASH, FAST);
        map.put(SC_TRASH2, FAST);
        map.put(SC_MENU, QUIT);
        map.put(SC_MENU2, QUIT);
        map.put(SC_CENTER, NONE);       // on a real camera it also reaches the camera UI
        map.put(SC_MOVIE, NONE);
    }

    /** Applies keys.cfg; returns the number of lines used. */
    int load(File f) {
        int n = 0;
        try {
            BufferedReader r = new BufferedReader(new FileReader(f));
            String line;
            while ((line = r.readLine()) != null) {
                line = line.trim();
                if (line.length() == 0 || line.startsWith("#")) continue;
                String[] p = line.split("\\s+");
                if (p.length < 2) continue;
                int sc;
                try { sc = Integer.parseInt(p[0]); } catch (NumberFormatException e) { continue; }
                for (int i = 0; i < NAMES.length; i++) {
                    if (NAMES[i].equalsIgnoreCase(p[1])) { map.put(sc, VALUES[i]); n++; break; }
                }
            }
            r.close();
        } catch (Throwable ignored) { }
        return n;
    }

    /** Button bit (> 0), action (< 0) or NONE for a scan code. */
    int get(int scanCode) { return map.get(scanCode, NONE); }

    /** Dials send a down and an up about 10 ms apart per click: they get a timed press. */
    static boolean isDial(int sc) {
        return sc == SC_WHEEL_CW || sc == SC_WHEEL_CCW || sc == SC_KURU_CW || sc == SC_KURU_CCW
                || sc == SC_DIAL_A || sc == SC_DIAL_B;
    }

    static boolean isConfirm(int sc) { return sc == SC_S2 || sc == SC_AEL || sc == SC_CENTER; }
    static boolean isBack(int sc) { return sc == SC_PLAY || sc == SC_C1; }
}

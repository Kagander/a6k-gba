package com.a6kgba;

import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;

/**
 * Everything the app draws besides the game picture.
 *
 * The panel's pixels are 4/3 as wide as they are high (the 640x480 frame fills a 16:9
 * screen), so screens are laid out in a logical 853x480 space and squeezed to 640 wide
 * (begin()/end()); text and circles then look right on the camera. The same assumption
 * is behind the "aspect" scale mode.
 *
 * Static methods and plain data only: d8 2.1.7 cannot dex inner or anonymous classes
 * compiled by javac 21 (AGENTS.md).
 */
final class Ui {
    static final float LW = 853, LH = 480;     // logical screen
    static final float SQUEEZE = 0.75f;        // logical -> panel pixels, horizontally

    // Theme.
    static final int BG_TOP = 0xFF101830, BG_BOTTOM = 0xFF0A0F1E;
    static final int PANEL = 0xF0141B30, PANEL_EDGE = 0xFF2B3557, LINE = 0xFF232C48;
    static final int TEXT = 0xFFF2F4FA, TEXT_DIM = 0xFF8C96B8, TEXT_FAINT = 0xFF5A6488;
    static final int ACCENT = 0xFFFF8A3D, ACCENT_2 = 0xFFFF5F6D;   // warm orange -> coral
    static final int GOOD = 0xFF3DD68C, WARN = 0xFFFFC94D, BAD = 0xFFFF5F6D;

    private static final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private static final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private static final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private static final RectF r = new RectF();
    private static final Path path = new Path();

    static {
        stroke.setStyle(Paint.Style.STROKE);
    }

    private Ui() { }

    // ------------------------------------------------------------------ basics

    /** Starts drawing in logical coordinates at the panel origin (ox, oy). */
    static void begin(Canvas c, float ox, float oy) {
        c.save();
        c.translate(ox, oy);
        c.scale(SQUEEZE, 1f);
    }

    static void end(Canvas c) { c.restore(); }

    /**
     * Flat colours only: a full-screen gradient shows as coloured stripes on the panel's
     * RGB565 surface, dithered or not. Gradients are kept to the small highlight bars.
     */
    static void background(Canvas c) {
        fill.setColor(BG_BOTTOM);
        c.drawRect(0, 0, LW, LH, fill);
        fill.setColor(BG_TOP);
        c.drawRect(0, 0, LW, 67, fill);
    }

    static void round(Canvas c, float x0, float y0, float x1, float y1, float rad, int color) {
        r.set(x0, y0, x1, y1);
        fill.setColor(color);
        c.drawRoundRect(r, rad, rad, fill);
    }

    static void outline(Canvas c, float x0, float y0, float x1, float y1, float rad, int color, float w) {
        r.set(x0, y0, x1, y1);
        stroke.setColor(color);
        stroke.setStrokeWidth(w);
        c.drawRoundRect(r, rad, rad, stroke);
    }

    static void accentBar(Canvas c, float x0, float y0, float x1, float y1, float rad) {
        // Dither only here: a gradient bands on the 565 surface without it, while flat
        // fills get a visible texture with it.
        fill.setDither(true);
        fill.setShader(new LinearGradient(x0, 0, x1, 0, ACCENT, ACCENT_2, Shader.TileMode.CLAMP));
        r.set(x0, y0, x1, y1);
        c.drawRoundRect(r, rad, rad, fill);
        fill.setShader(null);
        fill.setDither(false);
    }

    static float label(Canvas c, String s, float x, float y, float size, int color, boolean bold) {
        text.setTextSize(size);
        text.setColor(color);
        text.setTypeface(bold ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        text.setTextAlign(Paint.Align.LEFT);
        c.drawText(s, x, y, text);
        return text.measureText(s);
    }

    static void labelRight(Canvas c, String s, float x, float y, float size, int color, boolean bold) {
        text.setTextSize(size);
        text.setColor(color);
        text.setTypeface(bold ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        text.setTextAlign(Paint.Align.RIGHT);
        c.drawText(s, x, y, text);
        text.setTextAlign(Paint.Align.LEFT);
    }

    static void labelCenter(Canvas c, String s, float x, float y, float size, int color, boolean bold) {
        text.setTextSize(size);
        text.setColor(color);
        text.setTypeface(bold ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        text.setTextAlign(Paint.Align.CENTER);
        c.drawText(s, x, y, text);
        text.setTextAlign(Paint.Align.LEFT);
    }

    static float width(String s, float size, boolean bold) {
        text.setTextSize(size);
        text.setTypeface(bold ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        return text.measureText(s);
    }

    /** Cuts s with an ellipsis to fit max logical pixels. */
    static String fit(String s, float max, float size, boolean bold) {
        if (width(s, size, bold) <= max) return s;
        String e = "…";
        int n = s.length();
        while (n > 1 && width(s.substring(0, n) + e, size, bold) > max) n--;
        return s.substring(0, n) + e;
    }

    /** A small pill with text, e.g. a SAVE badge. Returns its width. */
    static float pill(Canvas c, String s, float x, float yMid, int color, boolean filled) {
        float w = width(s, 11, true) + 14;
        if (filled) round(c, x, yMid - 9, x + w, yMid + 9, 9, color);
        else outline(c, x + 0.5f, yMid - 8.5f, x + w - 0.5f, yMid + 8.5f, 9, color, 1.5f);
        label(c, s, x + 7, yMid + 4, 11, filled ? 0xFF0B0F1C : color, true);
        return w;
    }

    /** A keycap with a button name, followed by what it does. Returns the end x. */
    static float hint(Canvas c, String key, String what, float x, float yMid) {
        float w = width(key, 15, true) + 18;
        round(c, x, yMid - 14, x + w, yMid + 14, 7, 0xFF232C48);
        outline(c, x + 0.5f, yMid - 13.5f, x + w - 0.5f, yMid + 13.5f, 7, 0xFF3A4570, 1);
        label(c, key, x + 9, yMid + 5.5f, 15, TEXT, true);
        float tw = label(c, what, x + w + 9, yMid + 6.5f, 18, TEXT_DIM, false);
        return x + w + 9 + tw + 24;
    }

    /** A check mark (ok = true) or a cross, drawn: the camera's font has neither glyph. */
    static void mark(Canvas c, float x, float yMid, boolean ok) {
        stroke.setStrokeWidth(2.4f);
        stroke.setStrokeCap(Paint.Cap.ROUND);
        stroke.setColor(ok ? GOOD : BAD);
        if (ok) {
            c.drawLine(x, yMid, x + 4, yMid + 4, stroke);
            c.drawLine(x + 4, yMid + 4, x + 11, yMid - 4, stroke);
        } else {
            c.drawLine(x, yMid - 4, x + 8, yMid + 4, stroke);
            c.drawLine(x, yMid + 4, x + 8, yMid - 4, stroke);
        }
        stroke.setStrokeCap(Paint.Cap.BUTT);
    }

    static void triangle(Canvas c, float x, float y, float size, boolean right, int color) {
        path.reset();
        if (right) { path.moveTo(x, y - size); path.lineTo(x + size * 1.2f, y); path.lineTo(x, y + size); }
        else { path.moveTo(x + size * 1.2f, y - size); path.lineTo(x, y); path.lineTo(x + size * 1.2f, y + size); }
        path.close();
        fill.setColor(color);
        c.drawPath(path, fill);
    }

    /** The app's mark: a lens aperture around a play triangle (no console marks). */
    static void logo(Canvas c, float x, float y, float s) {
        float u = s / 56f;
        round(c, x, y, x + s, y + s, 12 * u, 0xFF2A3354);
        stroke.setStrokeCap(Paint.Cap.BUTT);
        stroke.setStrokeWidth(3 * u);
        stroke.setColor(0xFF6B7499);
        c.drawLine(x + 28 * u, y + 10 * u, x + 36 * u, y + 22 * u, stroke);
        c.drawLine(x + 46 * u, y + 28 * u, x + 34 * u, y + 36 * u, stroke);
        c.drawLine(x + 28 * u, y + 46 * u, x + 20 * u, y + 34 * u, stroke);
        c.drawLine(x + 10 * u, y + 28 * u, x + 22 * u, y + 20 * u, stroke);
        stroke.setColor(0xFFE9ECF5);
        c.drawCircle(x + 28 * u, y + 28 * u, 18 * u, stroke);
        path.reset();
        path.moveTo(x + 24 * u, y + 21 * u);
        path.lineTo(x + 36 * u, y + 28 * u);
        path.lineTo(x + 24 * u, y + 35 * u);
        path.close();
        fill.setColor(ACCENT);
        c.drawPath(path, fill);
    }

    /** A cartridge-shaped tile with the game's initial. */
    static void cartridge(Canvas c, float x, float y, String title, boolean selected) {
        int hue = 0;
        for (int i = 0; i < title.length(); i++) hue = hue * 31 + title.charAt(i);
        int[] colors = { 0xFF5A7CFF, 0xFF3DD68C, 0xFFFF8A3D, 0xFFB86BFF, 0xFFFF5F6D, 0xFF2EC4D6 };
        int col = colors[(hue & 0x7FFFFFFF) % colors.length];
        round(c, x, y, x + 34, y + 30, 6, selected ? 0x33FFFFFF : 0xFF1C2440);
        round(c, x + 4, y + 4, x + 30, y + 22, 3, col);
        fill.setColor(selected ? 0x55FFFFFF : 0xFF2B3557);
        c.drawRect(x + 6, y + 24, x + 28, y + 26, fill);
        String ini = title.length() > 0 ? title.substring(0, 1).toUpperCase() : "?";
        labelCenter(c, ini, x + 17, y + 18.5f, 15, 0xFF0B0F1C, true);
    }

    // ---------------------------------------------------------------- screens

    static void header(Canvas c, String title, String right) {
        logo(c, 28, 16, 38);
        label(c, title, 78, 45, 29, TEXT, true);
        if (right != null) labelRight(c, right, LW - 30, 43, 18, TEXT_DIM, false);
        fill.setColor(LINE);
        c.drawRect(24, 66, LW - 24, 67, fill);
    }

    /**
     * The game list. titles/files/badges are parallel arrays; badges bit 0 = battery save,
     * bit 1 = save state.
     */
    static void gameList(Canvas c, String[] titles, String[] files, int[] badges, int sel, int top,
                         int rows, String folder, String status) {
        background(c);
        header(c, "A6K GBA", titles.length == 1 ? "1 game" : titles.length + " games");
        if (titles.length == 0) {
            round(c, 176, 140, LW - 176, 330, 18, PANEL);
            outline(c, 176.5f, 140.5f, LW - 176.5f, 329.5f, 18, PANEL_EDGE, 1);
            logo(c, LW / 2 - 28, 160, 56);
            labelCenter(c, "No games on the card yet", LW / 2, 252, 22, TEXT, true);
            labelCenter(c, "Copy .gba files into the GBA folder", LW / 2, 284, 16, TEXT_DIM, false);
            labelCenter(c, "at the root of the memory card.", LW / 2, 306, 16, TEXT_DIM, false);
        }
        final float y0 = 80, rowH = 70;
        for (int i = top; i < Math.min(titles.length, top + rows); i++) {
            float y = y0 + (i - top) * rowH;
            boolean on = i == sel;
            if (on) accentBar(c, 24, y, LW - 40, y + rowH - 6, 12);
            cartridge(c, 40, y + 17, titles[i], on);
            float bx = LW - 56;
            if ((badges[i] & 2) != 0) bx -= pill(c, "STATE", bx - width("STATE", 11, true) - 14, y + 32,
                    on ? 0xFFFFFFFF : WARN, on) + 6;
            if ((badges[i] & 1) != 0) pill(c, "SAVE", bx - width("SAVE", 11, true) - 14, y + 32,
                    on ? 0xFFFFFFFF : GOOD, on);
            label(c, fit(titles[i], 520, 26, true), 92, y + 31, 26, on ? 0xFFFFFFFF : TEXT, true);
            label(c, files[i], 92, y + 53, 15, on ? 0xCCFFFFFF : TEXT_FAINT, false);
        }
        if (titles.length > rows) {                     // scrollbar
            float trackTop = y0, trackBot = y0 + rows * rowH - 6;
            round(c, LW - 30, trackTop, LW - 26, trackBot, 2, 0xFF1C2440);
            float h = (trackBot - trackTop) * rows / titles.length;
            float t = trackTop + (trackBot - trackTop - h) * top / Math.max(1, titles.length - rows);
            round(c, LW - 30, t, LW - 26, t + h, 2, TEXT_DIM);
        }
        if (status != null && status.length() > 0) toast(c, status, BAD);
        footer(c, new String[] { "▲▼", "Choose", "SHUTTER", "Play", "FN", "Controls", "MENU", "Quit" }, null);
    }

    static void footer(Canvas c, String[] pairs, String right) {
        fill.setColor(LINE);
        c.drawRect(24, LH - 50, LW - 24, LH - 49, fill);
        float x = 28;
        for (int i = 0; i + 1 < pairs.length; i += 2) x = hint(c, pairs[i], pairs[i + 1], x, LH - 25);
        if (right != null) labelRight(c, right, LW - 30, LH - 19, 15, TEXT_FAINT, false);
    }

    static void toast(Canvas c, String s, int color) {
        float w = width(s, 15, true) + 40;
        round(c, LW / 2 - w / 2, LH - 92, LW / 2 + w / 2, LH - 60, 16, 0xF01C2440);
        outline(c, LW / 2 - w / 2 + 0.5f, LH - 91.5f, LW / 2 + w / 2 - 0.5f, LH - 60.5f, 16, color, 1.5f);
        labelCenter(c, s, LW / 2, LH - 71, 15, color, true);
    }

    // Emulator menu rows: kind 0 = action, 1 = value (with arrows), 2 = section heading.
    static final int ROW_ACTION = 0, ROW_VALUE = 1, ROW_SECTION = 2;

    /**
     * The emulator menu over the dimmed game: one row per item, large type. kinds[i] is
     * ROW_ACTION or ROW_VALUE (value with arrows); values[i] may be null.
     */
    static void menu(Canvas c, String game, String[] labels, String[] values, int[] kinds, int sel, String status) {
        fill.setColor(0xD0060912);
        c.drawRect(0, 0, LW, LH, fill);
        final float x0 = 96, x1 = LW - 96, top = 8, bottom = LH - 8;
        round(c, x0, top, x1, bottom, 18, PANEL);
        outline(c, x0 + 0.5f, top + 0.5f, x1 - 0.5f, bottom - 0.5f, 18, PANEL_EDGE, 1);

        label(c, "PAUSED", x0 + 26, top + 28, 14, ACCENT, true);
        labelRight(c, fit(game, x1 - x0 - 160, 22, true), x1 - 26, top + 30, 22, TEXT, true);
        fill.setColor(LINE);
        c.drawRect(x0 + 18, top + 44, x1 - 18, top + 45, fill);

        final float rowH = 37;
        float y = top + 52;
        for (int i = 0; i < labels.length; i++) {
            boolean on = i == sel;
            if (on) accentBar(c, x0 + 12, y, x1 - 12, y + rowH - 3, 11);
            label(c, labels[i], x0 + 30, y + 25, 21, on ? 0xFFFFFFFF : TEXT, on);
            if (values[i] != null) {
                int vc = on ? 0xFFFFFFFF : TEXT_DIM;
                if (kinds[i] == ROW_VALUE) {
                    float vw = width(values[i], 19, true);
                    triangle(c, x1 - 38, y + 17, 6, true, on ? 0xFFFFFFFF : TEXT_FAINT);
                    labelRight(c, values[i], x1 - 48, y + 24, 19, vc, true);
                    triangle(c, x1 - 58 - vw - 8, y + 17, 6, false, on ? 0xFFFFFFFF : TEXT_FAINT);
                } else {
                    labelRight(c, values[i], x1 - 30, y + 24, 18, vc, false);
                }
            }
            y += rowH;
        }
        float fy = bottom - 20;
        if (status != null && status.length() > 0) {
            labelCenter(c, status, LW / 2, fy + 7, 19, status.startsWith("No ") || status.startsWith("Could")
                    ? BAD : GOOD, true);
        } else {
            float hx = x0 + 24;
            hx = hint(c, "\u25C0\u25B6", "Change", hx, fy);
            hint(c, "PLAYBACK", "Back", hx, fy);
        }
    }

    /** The controls page: rows of {camera button, what it does}. */
    static void controls(Canvas c, String[][] rows, String backKey) {
        background(c);
        header(c, "Controls", null);
        float y = 84;
        final float rowH = 37, keyX = 70, arrowX = 352, textX = 392;
        for (int i = 0; i < rows.length; i++) {
            if (i % 2 == 0) round(c, 40, y - 4, LW - 40, y + rowH - 6, 8, 0x0FFFFFFF);
            float w = width(rows[i][0], 17, true) + 22;
            round(c, keyX, y + 1, keyX + w, y + 29, 7, 0xFF232C48);
            outline(c, keyX + 0.5f, y + 1.5f, keyX + w - 0.5f, y + 28.5f, 7, 0xFF3A4570, 1);
            label(c, rows[i][0], keyX + 11, y + 21, 17, TEXT, true);
            triangle(c, arrowX, y + 15, 6, true, ACCENT);
            label(c, rows[i][1], textX, y + 23, 21, TEXT, false);
            y += rowH;
        }
        footer(c, new String[] { "ANY KEY", "Back" }, "Remap buttons in GBA/keys.cfg");
    }

    static void busy(Canvas c, String title, String detail) {
        background(c);
        logo(c, LW / 2 - 30, 150, 60);
        labelCenter(c, title, LW / 2, 256, 24, TEXT, true);
        if (detail != null) labelCenter(c, detail, LW / 2, 288, 16, TEXT_DIM, false);
        for (int i = 0; i < 3; i++) {                     // static "working" dots
            fill.setColor(i == 1 ? ACCENT : 0xFF3A4570);
            c.drawCircle(LW / 2 - 18 + i * 18, 320, 4, fill);
        }
    }

    /** The self-test report: lines "int|drc NAME ok|MISMATCH 1.23 ms" and a summary line. */
    static void report(Canvas c, String report) {
        background(c);
        String[] lines = report.split("\n");
        int ok = 0, bad = 0;
        java.util.ArrayList<String[]> rows = new java.util.ArrayList<String[]>();
        for (int i = 0; i < lines.length; i++) {
            String[] f = lines[i].trim().split("\\s+");
            if (f.length >= 4 && (f[0].equals("int") || f[0].equals("drc"))) {
                rows.add(f);
                if (f[2].equals("ok")) ok++; else bad++;
            }
        }
        header(c, "Self-test", null);
        float px = 74 + width("Self-test", 25, true) + 18;
        pill(c, ok + " OK", px, 37, GOOD, true);
        if (bad > 0) pill(c, bad + " MISMATCHED", px + width(ok + " OK", 11, true) + 22, 37, BAD, true);
        labelRight(c, "GBA/selftest/result.txt", LW - 30, 42, 13, TEXT_FAINT, false);

        // Pairs of rows (interpreter, recompiler) per ROM, in two columns.
        final float colW = (LW - 72) / 2, y0 = 92, rowH = 21;
        int perCol = 17;
        for (int i = 0; i < rows.size(); i++) {
            String[] f = rows.get(i);
            int col = i / perCol, row = i % perCol;
            if (col > 1) break;
            float x = 30 + col * (colW + 12), y = y0 + row * rowH;
            if (row % 2 == 0) round(c, x, y - 15, x + colW, y + 5, 5, 0x0FFFFFFF);
            boolean good = f[2].equals("ok");
            pill(c, f[0].equals("int") ? "INT" : "DRC", x + 8, y - 5, f[0].equals("int") ? 0xFF5AA9FF : ACCENT, false);
            label(c, f[1], x + 62, y, 14, TEXT, false);
            mark(c, x + colW - 108, y - 5, good);
            labelRight(c, f[3] + " ms", x + colW - 10, y, 14, TEXT_DIM, false);
        }
        footer(c, new String[] { "ANY KEY", "Continue" }, null);
    }

    /** The speed overlay over the game: a small pill in the top-left corner. */
    static void speed(Canvas c, float emuFps, float shownFps, float coreMs, float latePct, boolean drc) {
        String s = String.format("%.1f fps   %2.0f shown   %.1f ms   late %2.0f%%", emuFps, shownFps, coreMs, latePct);
        float w = width(s, 13, true) + 84;
        round(c, 10, 8, 10 + w, 32, 12, 0xC8070A14);
        int col = emuFps >= 58 ? GOOD : emuFps >= 50 ? WARN : BAD;
        fill.setColor(col);
        c.drawCircle(24, 20, 4, fill);
        label(c, s, 34, 25, 13, TEXT, true);
        pill(c, drc ? "DRC" : "INT", 10 + w - 44, 20, drc ? ACCENT : 0xFF5AA9FF, false);
    }
}

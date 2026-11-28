package com.a6kgba;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FileReader;

/** Settings kept in <card>/GBA/gbacam.cfg as key=value lines. */
final class Settings {
    static final String[] SCALE_NAMES = { "aspect", "integer", "stretch" };
    static final String[] SKIP_NAMES = { "auto", "0", "1", "2", "3" };   // index - 1 = mode

    String last = "";
    int scale = 0;          // index into SCALE_NAMES
    int skip = 0;           // index into SKIP_NAMES
    boolean dynarec = true;
    boolean showSpeed = false;

    private final File file;

    Settings(File file) { this.file = file; }

    int skipMode() { return skip - 1; }

    void load() {
        File src = file;
        if (!src.isFile()) src = new File(file.getParentFile(), "gbacam.tmp");
        try {
            BufferedReader r = new BufferedReader(new FileReader(src));
            String line;
            while ((line = r.readLine()) != null) {
                int eq = line.indexOf('=');
                if (eq < 0 || line.startsWith("#")) continue;
                String k = line.substring(0, eq).trim(), v = line.substring(eq + 1).trim();
                if (k.equals("last")) last = v;
                else if (k.equals("scale")) scale = indexOf(SCALE_NAMES, v, scale);
                else if (k.equals("frameskip")) skip = indexOf(SKIP_NAMES, v, skip);
                else if (k.equals("dynarec")) dynarec = v.equals("on");
                else if (k.equals("speed")) showSpeed = v.equals("on");
            }
            r.close();
        } catch (Throwable ignored) { }
    }

    void save() {
        String s = "# A6K GBA settings\n"
                + "last=" + last + "\n"
                + "scale=" + SCALE_NAMES[scale] + "\n"
                + "frameskip=" + SKIP_NAMES[skip] + "\n"
                + "dynarec=" + (dynarec ? "on" : "off") + "\n"
                + "speed=" + (showSpeed ? "on" : "off") + "\n";
        try {
            // 8.3 name: the camera mounts the card as FAT without long names.
            File tmp = new File(file.getParentFile(), "gbacam.tmp");
            FileOutputStream o = new FileOutputStream(tmp);
            o.write(s.getBytes("UTF-8"));
            o.getFD().sync();
            o.close();
            // The camera's FAT mount will not rename onto an existing file: remove it first.
            // load() falls back to gbacam.tmp if power fails in between.
            if (!tmp.renameTo(file)) {
                file.delete();
                if (!tmp.renameTo(file)) Native.log("could not rename " + tmp);
            }
        } catch (Throwable t) { Native.log("settings not saved: " + t); }
    }

    private static int indexOf(String[] names, String v, int dflt) {
        for (int i = 0; i < names.length; i++) if (names[i].equals(v)) return i;
        return dflt;
    }
}

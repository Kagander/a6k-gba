#!/usr/bin/env python3
"""Headless test harness around the A6K Emulator's engine.

Starts the app bundle's qemu-system-arm with the same arguments the app uses, on APFS
clones of a NAND and a card (never the user's working files), and talks to it over QMP.

  emu.py start [--nand FILE] [--card FILE] [--fresh]   boot (state in .emu/, ignored by Git)
  emu.py key NAME [NAME...] [--hold MS] [--gap MS]     press camera buttons (names below)
  emu.py shot OUT.png [--wide]                         LCD screendump (--wide: as the 16:9 panel shows it)
  emu.py logcat [TAG] [--all]                          Android log ring (new lines only unless --all)
  emu.py install APK                                   Sony-PMCA-RE over the virtual USB cable
  emu.py launch                                        start the first app (right after install)
  emu.py card-ls [PATH] [-R]                           list files on the card (the VM must be stopped)
  emu.py card-put FILE... [--dest GBA/x]               copy files onto the card (VM stopped)
  emu.py card-get PATH OUT                             copy a file off the card (VM stopped)
  emu.py card-rm PATH...                               delete from the card (VM stopped)
  emu.py stop

Button names: up down left right ok menu play ael fn c1 c2 half shutter wheel+ wheel-
dial+ dial- power flash movie, or any QEMU qcode.
"""
import argparse, json, os, signal, socket, struct, subprocess, sys, time, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATE = os.path.join(ROOT, ".emu")
EMU = os.environ.get("A6K_EMULATOR", os.path.expanduser("~/Documents/a6k-emulator"))
ENGINE = os.path.join(EMU, "A6K Emulator.app/Contents/Resources/Engine")
DATA = os.path.expanduser("~/Library/Application Support/A6K Emulator")
# Defaults: a NAND backup and a card no running engine has open (the user's camera.nand
# is mapped by the app's engine and must not be copied while it runs).
DEFAULT_NAND = os.path.join(DATA, "camera-before-doom-20261128-121023.nand")
DEFAULT_CARD = os.path.join(DATA, "Virtual SD 4 GB before-capture-20261127.img")
USB_PORT = 7653

KEYS = {
    "up": "up", "down": "down", "left": "left", "right": "right", "ok": "ret",
    "menu": "m", "play": "p", "ael": "a", "fn": "f", "c1": "c", "c2": "delete",
    "half": "s", "shutter": "spc", "wheel+": "bracket_right", "wheel-": "bracket_left",
    "dial+": "dot", "dial-": "comma", "power": "o", "flash": "h", "movie": "r",
}

def path(name):
    return os.path.join(STATE, name)

# ------------------------------------------------------------------------ QMP

class QMP:
    def __init__(self):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.connect(path("qmp.sock"))
        self.f = self.s.makefile("rwb")
        self._read()                       # greeting
        self.cmd("qmp_capabilities")

    def _read(self):
        while True:
            line = self.f.readline()
            if not line:
                raise RuntimeError("QMP closed")
            msg = json.loads(line)
            if "event" not in msg:
                return msg

    def cmd(self, name, **args):
        self.f.write(json.dumps({"execute": name, "arguments": args}).encode() + b"\n")
        self.f.flush()
        msg = self._read()
        if "error" in msg:
            raise RuntimeError(f"{name}: {msg['error']}")
        return msg.get("return")

    def key(self, qcode, down):
        self.cmd("input-send-event", events=[
            {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": qcode}}}])

# ---------------------------------------------------------------- subcommands

def running_pid():
    try:
        pid = int(open(path("qemu.pid")).read())
        os.kill(pid, 0)
        return pid
    except (OSError, ValueError):
        return None

def start(a):
    if running_pid():
        sys.exit("already running; emu.py stop first")
    os.makedirs(STATE, exist_ok=True)
    nand, card = path("camera.nand"), path("card.img")
    for src, dst in ((a.nand, nand), (a.card, card)):
        if a.fresh or not os.path.exists(dst):
            if os.path.exists(dst):
                os.remove(dst)
            subprocess.run(["cp", "-c", src, dst], check=True)   # APFS clone: instant, no space
            print(f"cloned {src} -> {dst}")
    for s in ("qmp.sock", "shell.sock", "logcat.last"):   # a new boot restarts log times
        if os.path.exists(path(s)):
            os.remove(path(s))
    e = lambda n: os.path.join(ENGINE, n)
    machine = (f"sony-a6000,submicro=on,warm-resume=off,mode-dial={a.mode},nand={nand},"
               f"loader={e('loader-normal.cpio')},submicro-frames={e('submicro_frames.bin')},"
               f"preload={e('handoff_80021000.bin')}@0x80021000,usb-socket=127.0.0.1:{USB_PORT}")
    args = [e("qemu-system-arm"), "-M", machine, "-name", "a6k-gba-test,debug-threads=on",
            "-m", "1G", "-kernel", e("vmlinux.bin"), "-L", e("bios"),
            "-display", "none", "-monitor", "none", "-nic", "none",
            "-serial", "null", "-serial", "null", "-serial", "file:" + path("uart.log"),
            "-drive", f"if=sd,format=raw,file={card}",
            "-qmp", f"unix:{path('qmp.sock')},server=on,wait=off"]
    env = dict(os.environ, A6K_GPU_THREADS="4")
    log = open(path("qemu.log"), "wb")
    p = subprocess.Popen(args, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                         env=env, start_new_session=True)
    open(path("qemu.pid"), "w").write(str(p.pid))
    for _ in range(100):
        if os.path.exists(path("qmp.sock")):
            break
        time.sleep(0.1)
    print(f"started pid {p.pid}; the camera needs about 20 s to show the shooting screen")

def stop(a):
    pid = running_pid()
    if not pid:
        print("not running")
        return
    try:
        QMP().cmd("quit")
    except Exception:
        os.kill(pid, signal.SIGTERM)
    for _ in range(50):
        if not running_pid():
            break
        time.sleep(0.1)
    print("stopped")

def key(a):
    q = QMP()
    for name in a.names:
        code = KEYS.get(name, name)
        q.key(code, True)
        time.sleep(a.hold / 1000)
        q.key(code, False)
        time.sleep(a.gap / 1000)

def launch(a):
    """Starts the first app in the Application List. Only valid where an install leaves
    the camera: on the shooting screen, with MENU opening on the Playback tab."""
    q = QMP()
    steps = [("m", 3.0), ("up", 1.2), ("left", 1.2), ("down", 1.2), ("ret", 8.0), ("ret", 0)]
    for code, wait in steps:
        q.key(code, True); time.sleep(0.3); q.key(code, False); time.sleep(wait)

def write_png(ppm, out, wide=False):
    data = open(ppm, "rb").read()
    parts = data.split(maxsplit=4)
    w, h, pix = int(parts[1]), int(parts[2]), parts[4]
    if wide:
        # As the panel shows it: its pixels are 4/3 as wide as they are high (640 -> 853).
        nw = w * 4 // 3
        cols = [min(w - 1, (2 * x + 1) * w // (2 * nw)) for x in range(nw)]
        pix = b"".join(b"".join(pix[(y * w + c) * 3:(y * w + c) * 3 + 3] for c in cols) for y in range(h))
        w = nw
    rows = b"".join(b"\0" + pix[y * w * 3:(y + 1) * w * 3] for y in range(h))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    open(out, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                          + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))

def shot(a):
    ppm = path("shot.ppm")
    QMP().cmd("screendump", filename=ppm, format="ppm")
    write_png(ppm, a.out, a.wide)
    print(a.out)

def logcat(a):
    dump = path("logring.bin")
    QMP().cmd("pmemsave", val=0x8345FFC0, size=0x60040, filename=dump)
    p = open(dump, "rb").read()
    last = 0
    if not a.all and os.path.exists(path("logcat.last")):
        last = int(open(path("logcat.last")).read() or 0)
    found, o, n = [], 0, len(p)
    u16 = lambda o: p[o] | p[o + 1] << 8
    u32 = lambda o: struct.unpack_from("<I", p, o)[0]
    while o + 24 < n:
        length = u16(o)
        if not (4 <= length <= 4076 and o + 20 + length <= n and u32(o + 4) < 100000
                and u32(o + 8) < 100000 and u32(o + 12) < 10**6 and u32(o + 16) < 10**9
                and 2 <= p[o + 20] <= 7):
            o += 1
            continue
        body, end = o + 21, o + 20 + length
        te = p.find(b"\0", body, end)
        if te <= body or te - body > 64 or not all(32 <= c <= 126 for c in p[body:te]):
            o += 1
            continue
        xe = p.find(b"\0", te + 1, end)
        xe = end if xe < 0 else xe
        if xe <= te + 1:                   # empty text: almost always a false match
            o += 1
            continue
        k = u32(o + 12) * 10**9 + u32(o + 16)
        tag = p[body:te].decode()
        if k > last and (not a.tag or tag == a.tag):
            text = p[te + 1:xe].decode("utf-8", "replace")
            for line in text.splitlines() or [""]:
                found.append((k, f"{u32(o + 12):6d}.{u32(o + 16) // 10**6:03d} "
                                 f"{'??VDIWEF'[p[o + 20]]}/{tag}({u32(o + 4)}): {line}"))
        o = end
    found.sort()
    for _, line in found:
        print(line)
    if found and not a.all:
        open(path("logcat.last"), "w").write(str(found[-1][0]))

def install(a):
    pmca = os.path.join(ROOT, "toolchain/Sony-PMCA-RE")
    py = os.path.join(ROOT, "toolchain/venv/bin/python")
    env = dict(os.environ, A6K_USB=f"127.0.0.1:{USB_PORT}")
    r = subprocess.run([py, "pmca-console.py", "install", "-d", "socket", "-f", os.path.abspath(a.apk)],
                       cwd=pmca, env=env)
    sys.exit(r.returncode)

def mount_card(readonly):
    if running_pid():
        sys.exit("stop the VM first: the card image is open")
    args = ["hdiutil", "attach", "-nobrowse", "-imagekey", "diskimage-class=CRawDiskImage"]
    if readonly:
        args.append("-readonly")
    out = subprocess.run(args + [path("card.img")], capture_output=True, text=True, check=True).stdout
    mount = [l.split("\t")[-1] for l in out.splitlines() if "/Volumes/" in l][0]
    return mount, out.split()[0]

def unmount_card(mount, dev, clean):
    if clean:
        # Folders and AppleDouble files macOS leaves on a FAT volume.
        for junk in (".fseventsd", ".Spotlight-V100", ".Trashes", ".TemporaryItems"):
            subprocess.run(["rm", "-rf", os.path.join(mount, junk)])
        subprocess.run(["find", mount, "-name", "._*", "-delete"])
    subprocess.run(["hdiutil", "detach", dev], capture_output=True, check=True)

def card_ls(a):
    mount, dev = mount_card(True)
    try:
        subprocess.run(["ls", "-laR" if a.recursive else "-la", os.path.join(mount, a.sub)])
    finally:
        unmount_card(mount, dev, False)

def card_put(a):
    mount, dev = mount_card(False)
    try:
        dest = os.path.join(mount, a.dest)
        os.makedirs(dest, exist_ok=True)
        for src in a.files:
            # -X: no extended attributes, so no ._ AppleDouble files on the FAT card.
            subprocess.run(["cp", "-RX", src, dest], check=True)
            print(f"{src} -> card:/{a.dest}")
    finally:
        unmount_card(mount, dev, True)

def card_get(a):
    mount, dev = mount_card(True)
    try:
        subprocess.run(["cp", "-RX", os.path.join(mount, a.src), a.out], check=True)
        print(f"card:/{a.src} -> {a.out}")
    finally:
        unmount_card(mount, dev, False)

def card_rm(a):
    mount, dev = mount_card(False)
    try:
        for p in a.paths:
            subprocess.run(["rm", "-rf", os.path.join(mount, p)], check=True)
            print(f"removed card:/{p}")
    finally:
        unmount_card(mount, dev, True)

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("start"); s.set_defaults(fn=start)
    s.add_argument("--nand", default=DEFAULT_NAND); s.add_argument("--card", default=DEFAULT_CARD)
    s.add_argument("--fresh", action="store_true", help="re-clone NAND and card")
    s.add_argument("--mode", type=int, default=3, help="mode dial position (3 = P)")
    sub.add_parser("stop").set_defaults(fn=stop)
    s = sub.add_parser("key"); s.set_defaults(fn=key); s.add_argument("names", nargs="+")
    s.add_argument("--hold", type=int, default=300); s.add_argument("--gap", type=int, default=1200)
    s = sub.add_parser("shot"); s.set_defaults(fn=shot); s.add_argument("out")
    s.add_argument("--wide", action="store_true", help="stretch to 853x480, as the panel shows it")
    sub.add_parser("launch").set_defaults(fn=launch)
    s = sub.add_parser("logcat"); s.set_defaults(fn=logcat); s.add_argument("tag", nargs="?")
    s.add_argument("--all", action="store_true")
    s = sub.add_parser("install"); s.set_defaults(fn=install); s.add_argument("apk")
    s = sub.add_parser("card-ls"); s.set_defaults(fn=card_ls); s.add_argument("sub", nargs="?", default="")
    s.add_argument("-R", dest="recursive", action="store_true")
    s = sub.add_parser("card-put"); s.set_defaults(fn=card_put)
    s.add_argument("files", nargs="+"); s.add_argument("--dest", default="GBA")
    s = sub.add_parser("card-get"); s.set_defaults(fn=card_get); s.add_argument("src"); s.add_argument("out")
    s = sub.add_parser("card-rm"); s.set_defaults(fn=card_rm); s.add_argument("paths", nargs="+")
    a = ap.parse_args()
    a.fn(a)

if __name__ == "__main__":
    main()

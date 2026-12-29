#!/usr/bin/env python3
"""simrun.py -- run a command inside NetBSD on the CMMC-68 emulator.

    simrun.py --stage DIR [--image FILE] [--timeout S] [--sim-arg A]... CMD

DIR is packed into a big-endian FFS image, attached as SCSI disk 0 and
mounted read-write at /mnt in the guest. The MRAM image named by $NBIMAGE
boots, root logs in on the console and CMD runs under sh. Console output of
CMD is copied to stdout; the exit status is CMD's.

--keys FILE sends the bytes of FILE to the console after CMD has started
(for driving a full-screen program), --raw prints the console bytes of CMD
unfiltered to stdout (binary), --out FILE saves them.
"""
import argparse, os, re, select, subprocess, sys, time, tty

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--stage", required=True)
    ap.add_argument("--image")
    ap.add_argument("--timeout", type=float, default=300)
    ap.add_argument("--sim-arg", action="append", default=[])
    ap.add_argument("--size", default=None, help="image size, e.g. 16m")
    ap.add_argument("--quiet", action="store_true")
    ap.add_argument("--out")
    ap.add_argument("cmd")
    a = ap.parse_args()

    sim = os.environ.get("SIM") or os.path.expanduser("~/git/cmmc-68/emu/cmmc-68/build/sim")
    boot = os.environ.get("NBIMAGE") or os.path.expanduser("~/git/cmmc-68-netbsd/obj/image/cmmc68-mram.bin")
    tools = os.environ.get("NBTOOLS") or os.path.expanduser("~/git/cmmc-68-netbsd/tools/bin")
    image = a.image or (a.stage.rstrip("/") + ".fs")
    if a.size is None:
        used = 0
        for root, _, files in os.walk(a.stage):
            used += sum(os.path.getsize(os.path.join(root, f)) + 4096 for f in files) + 4096
        a.size = "%dm" % max(8, (used * 3 // 2 >> 20) + 6)
    if os.path.exists(image):
        os.remove(image)
    r = subprocess.run([os.path.join(tools, "nbmakefs"), "-t", "ffs", "-B", "be",
                        "-s", a.size, image, a.stage], capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout + r.stderr)
        return 2

    p = subprocess.Popen([sim, "-pty", "-log", "none", "-scsi0", image] + a.sim_arg + [boot],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    buf = b""
    t0 = time.time()
    m = None
    while time.time() - t0 < 10 and not m:
        if select.select([p.stdout], [], [], 0.5)[0]:
            buf += os.read(p.stdout.fileno(), 4096)
            m = re.search(rb"DUART Channel A PTY: (/dev/pts/\d+)", buf)
    if not m:
        sys.stderr.write("simrun: emulator gave no console pty\n" + buf.decode(errors="replace"))
        p.kill()
        return 2
    fd = os.open(m.group(1).decode(), os.O_RDWR | os.O_NOCTTY)
    tty.setraw(fd)

    begin, end = b"GUS-RIG-BEGIN-42", rb"GUS-RIG-END-42-(\d+)"
    line = ("mount /dev/sd0c /mnt; echo GUS-RIG-BEGIN-$((40+2)); (%s); "
            "echo GUS-RIG-END-$((40+2))-$?\r" % a.cmd)
    script = [(b"login: ", b"root\r"), (b"assword:", b"root\r"), (b"# ", line.encode())]
    out = b""
    pos = 0
    shown = None
    rc = 3
    t0 = time.time()
    try:
        while time.time() - t0 < a.timeout and p.poll() is None:
            if not select.select([fd], [], [], 0.2)[0]:
                continue
            try:
                out += os.read(fd, 65536)
            except OSError:
                break
            if script and script[0][0] in out[pos:]:
                pos = len(out)
                os.write(fd, script.pop(0)[1])
            if shown is None:
                i = out.find(begin)
                if i >= 0:
                    j = out.find(b"\n", i)
                    if j >= 0:
                        shown = j + 1
            if shown is not None:
                me = re.search(end, out[shown:])
                stop = shown + me.start() if me else max(shown, len(out) - 32)
                if stop > shown and not a.quiet:
                    sys.stdout.write(out[shown:stop].decode(errors="replace").replace("\r\n", "\n"))
                    sys.stdout.flush()
                if a.out and stop > shown:
                    with open(a.out, "ab") as f:
                        f.write(out[shown:stop])
                shown = stop
                if me:
                    rc = int(me.group(1))
                    break
        else:
            sys.stderr.write("simrun: timeout or emulator exit\n")
            if shown is None:
                sys.stderr.write(out[-2000:].decode(errors="replace"))
    finally:
        p.kill()
        os.close(fd)
    return rc

if __name__ == "__main__":
    sys.exit(main())

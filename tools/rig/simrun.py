#!/usr/bin/env python3
"""simrun.py -- run a command inside NetBSD on the CMMC-68 emulator.

    simrun.py --stage DIR [--image FILE] [--timeout S] [--sim-arg A]... CMD

DIR is packed into a big-endian FFS image, attached as SCSI disk 0 and
mounted read-write at /mnt in the guest. The MRAM image named by $NBIMAGE
boots, root logs in on the console and CMD runs under sh. Console output of
CMD is copied to stdout; the exit status is CMD's.

--out FILE saves the output as it came. smoke.py uses start(), run() and
stop() of this file to drive a full-screen program.
"""
import argparse, functools, os, re, select, subprocess, sys, time, tty

def pack(stage, image, size=None):
    """Makes the FFS image of a directory. Returns 0 if it failed."""
    tools = os.environ.get("NBTOOLS") or os.path.expanduser("~/git/cmmc-68-netbsd/tools/bin")
    if size is None:
        used = 0
        for root, _, files in os.walk(stage):
            used += sum(os.path.getsize(os.path.join(root, f)) + 4096 for f in files) + 4096
        size = "%dm" % max(8, (used * 3 // 2 >> 20) + 6)
    if os.path.exists(image):
        os.remove(image)
    r = subprocess.run([os.path.join(tools, "nbmakefs"), "-t", "ffs", "-B", "be",
                        "-s", size, "-f", "400", image, stage], capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout + r.stderr)
    return r.returncode == 0

@functools.lru_cache(maxsize=None)
def lane_args(sim):
    """The option for memory cards that drive one byte lane, for a simulator that
    still knows it; later ones always work that way and refuse the word."""
    try:
        r = subprocess.run([sim, "-help"], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=20)
    except (OSError, subprocess.TimeoutExpired):
        return []
    return ["-lanefix"] if b"-lanefix" in r.stdout else []


def start(image, sim_args=()):
    """Starts the emulator. Returns its process and the console, or None."""
    sim = os.environ.get("SIM") or os.path.expanduser("~/git/cmmc-68/emu/cmmc-68/build/sim")
    boot = os.environ.get("NBIMAGE") or os.path.expanduser("~/git/cmmc-68-netbsd/obj/image/cmmc68-mram.bin")
    p = subprocess.Popen([sim, "-pty", "-log", "none"] + lane_args(sim) + ["-scsi0", image] + list(sim_args) + [boot],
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
        return None
    fd = os.open(m.group(1).decode(), os.O_RDWR | os.O_NOCTTY)
    tty.setraw(fd)
    return p, fd

def stop(guest):
    guest[0].kill()
    guest[0].wait()
    os.close(guest[1])

def run(guest, cmd, timeout, output):
    """Logs in and runs cmd. output(bytes) is called with what it writes and,
    while it is silent, with nothing about five times a second. Returns its
    exit status, 3 if it did not end in time."""
    p, fd = guest
    begin, mark = b"GUS-RIG-BEGIN-42", b"GUS-RIG-END-42-"
    end = mark + rb"(\d+)\r"
    line = ("mount /dev/sd0c /mnt; echo GUS-RIG-BEGIN-$((40+2)); (%s); "
            "echo GUS-RIG-END-$((40+2))-$?\r" % cmd)
    script = [(b"login: ", b"root\r"), (b"assword:", b"root\r"), (b"# ", line.encode())]
    out = b""
    pos = 0
    shown = None
    t0 = time.time()
    while time.time() - t0 < timeout and p.poll() is None:
        if not select.select([fd], [], [], 0.2)[0]:
            if shown is not None:
                output(b"")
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
            j = out.find(b"\n", i) if i >= 0 else -1
            if j >= 0:
                shown = j + 1
        if shown is not None:
            me = re.search(end, out[shown:])
            upto = shown + me.start() if me else len(out)
            if not me:          # what may be the start of the end mark waits
                for n in range(min(len(mark), upto - shown), 0, -1):
                    if out[:upto].endswith(mark[:n]):
                        upto -= n
                        break
                else:
                    i = out.find(mark, shown)
                    upto = i if i >= 0 else upto
            if upto > shown:
                output(out[shown:upto])
            shown = upto
            if me:
                return int(me.group(1))
    sys.stderr.write("simrun: timeout or emulator exit\n")
    if shown is None:
        sys.stderr.write(out[-2000:].decode(errors="replace"))
    return 3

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
    image = a.image or (a.stage.rstrip("/") + ".fs")

    def output(b):
        if not a.quiet:
            sys.stdout.write(b.decode(errors="replace").replace("\r\n", "\n"))
            sys.stdout.flush()
        if a.out:
            with open(a.out, "ab") as f:
                f.write(b)

    if not pack(a.stage, image, a.size):
        return 2
    guest = start(image, a.sim_arg)
    if guest is None:
        return 2
    try:
        return run(guest, a.cmd, a.timeout, output)
    finally:
        stop(guest)

if __name__ == "__main__":
    sys.exit(main())

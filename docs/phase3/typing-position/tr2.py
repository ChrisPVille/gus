#!/usr/bin/env python3
"""tr2.py: timeline from a trace. States: u<ctx> user; s<ctx>:<sysno> system call; f<ctx> fault; kt kernel thread
(context register 0, not idle, not in a process's call); idle; irq<vec> interrupt handler (until its RTE)."""
import numpy as np, bisect, collections
SYS = {3: "read", 4: "write", 5: "open", 6: "close", 95: "fsync", 209: "poll", 418: "gettimeofday", 427: "clock_gettime",
       430: "nanosleep", 54: "ioctl", 199: "lseek", 128: "rename", 201: "ftruncate", 439: "stat", 440: "fstat", 1: "exit", 93: "select", 373:"pselect", 417:"select50", 173: "pread", 174: "pwrite", 36: "sync"}
class TL:
    def __init__(self, path, t_from=0, t_to=1 << 62):
        d = np.fromfile(path, dtype=[("t", "<u8"), ("ka", "<u4"), ("b", "<u4")])
        m = (d["t"] >= t_from) & (d["t"] <= t_to)
        pre = d[d["t"] < t_from]
        d = d[m]
        T = d["t"].astype(np.int64).tolist(); K = (d["ka"] >> 24).tolist(); A = (d["ka"] & 0xFFFFFF).tolist(); B = d["b"].tolist()
        self.ev = list(zip(T, K, A, B))
        st = []     # (t, state)
        ctx = 0
        # context before the window
        for x in pre[::-1][:20000]:
            if (x["ka"] >> 24) == ord("C"): ctx = int(x["ka"]) & 0x7F; break
        base = "kt" if ctx == 0 else "u%d" % ctx      # what runs below interrupts
        stack = []  # interrupt nesting: states to return to
        cur = base
        self.ticks = []; self.keys = []; self.outs = []; self.sys = []   # sys: (t0, t1, ctx, no)
        sys_open = {}
        pend_ctx = None
        def put(t, s):
            nonlocal cur
            if s != cur:
                st.append((t, s)); cur = s
        last_sr = 0
        for t, k, a, b in self.ev:
            c = chr(k)
            if c == "X":
                last_sr = a
            elif c == "E":
                vec = a & 0xFF
                if last_sr & 0x2000:            # exception inside the kernel (a fault on a user address, say)
                    stack.append(cur)
                    put(t, cur if cur[0] in "sf" else "kx")
                else:
                    stack.append(cur)
                    if vec == 32:
                        no = a >> 8
                        put(t, "s%d:%s" % (ctx, SYS.get(no, no))); sys_open[ctx] = (t, no)
                    else:
                        put(t, "f%d" % ctx)
            elif c == "I":
                vec = a & 0xFF
                if vec == 0x50: self.ticks.append(t)
                stack.append(cur)
                put(t, "irq")
            elif c == "R":
                if a & 0x2000:
                    # back into the kernel: whatever was interrupted -- but a switch may have happened
                    prev = stack.pop() if stack else "kt"
                    if prev == "idle": prev = "kt"
                    put(t, prev if prev[0] != "u" else "kt")
                else:
                    stack.clear()
                    if ctx in sys_open:
                        t0, no = sys_open.pop(ctx); self.sys.append((t0, t, ctx, no))
                    put(t, "u%d" % ctx)
            elif c == "S":
                put(t, "idle")
            elif c == "C":
                ctx = a & 0x7F
            elif c == "K":
                self.keys.append((t, a, b))
            elif c == "T":
                self.outs.append((t, a, b))
        self.st_t = [x[0] for x in st]; self.st_s = [x[1] for x in st]
    def account(self, t0, t1):
        i = max(bisect.bisect_right(self.st_t, t0) - 1, 0); out = collections.Counter()
        while i < len(self.st_t) and self.st_t[i] < t1:
            a = max(self.st_t[i], t0); b = min(self.st_t[i + 1] if i + 1 < len(self.st_t) else t1, t1)
            out[self.st_s[i]] += b - a; i += 1
        return out
    def show(self, t0, t1, minlen=0):
        i = max(bisect.bisect_right(self.st_t, t0) - 1, 0)
        while i < len(self.st_t) and self.st_t[i] < t1:
            e = self.st_t[i + 1] if i + 1 < len(self.st_t) else t1
            if e - self.st_t[i] >= minlen:
                print("    %+9.2f %-22s %7.2f ms" % ((self.st_t[i] - t0) / 8e3, self.st_s[i], (e - self.st_t[i]) / 8e3))
            i += 1

#!/usr/bin/env python3
"""runs.py JOBS spec... -- spec: variant:offset[:shift[:tag]] ; runs the private rig in parallel."""
import os, subprocess, sys, time
W = os.path.dirname(os.path.abspath(__file__))
G2 = os.path.join(W, "rig", "tests", "gate", "g2.py")
jobs = int(sys.argv[1]); specs = sys.argv[2:]
run, t0 = {}, time.time()
def start(spec):
    p = spec.split(":"); v, off = p[0], int(p[1]); shift = p[2] if len(p) > 2 else ""; tag = p[3] if len(p) > 3 else ("s" + shift if shift else "")
    env = dict(os.environ, G2_SHORT="1", G2_TAG=tag and "-" + tag)
    if shift: env["G2_SHIFT"] = shift
    if tag.startswith("j"): env["G2_JITTER"] = str(off + 1)
    if tag.startswith("na"): env["G2_MOUNT"] = "-o noatime"
    b = os.path.join(W, "v", v)
    out = os.path.join(b, "gate2", "users%s%s" % (off or "", env["G2_TAG"]))
    if os.path.exists(os.path.join(out, "result.json")) and not os.environ.get("FORCE"):
        return None
    if os.environ.get("TRACE"):
        os.makedirs(os.path.join(b, "gate2"), exist_ok=True)
        env["G2_TRACE"] = out + ".trace"
    os.makedirs(os.path.join(b, "log"), exist_ok=True)
    return subprocess.Popen([sys.executable, G2, b, "--job", "users:cmmc:%d" % off], env=env, stdin=subprocess.DEVNULL,
                            stdout=open(os.path.join(b, "log", "u%d%s.log" % (off, env["G2_TAG"])), "w"), stderr=subprocess.STDOUT)
while specs or run:
    while specs and len(run) < jobs:
        s = specs.pop(0); p = start(s)
        if p: run[s] = p
    time.sleep(0.2)
    for s, p in list(run.items()):
        if p.poll() is not None:
            del run[s]
            if p.returncode: print("FAILED", s, p.returncode, flush=True)
print("done in %.0f s" % (time.time() - t0))

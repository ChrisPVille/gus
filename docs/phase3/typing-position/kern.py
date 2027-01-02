#!/usr/bin/env python3
"""kern.py BUILD CONFIG[,CONFIG...] [--runs N] [--first N] [--jobs N] [--seed N] [--trace]
-- the four users of gate G2 (tests/gate/g2users.py, unchanged) on several kernels.

A CONFIG is NAME=IMAGE[:SYSCTL=VALUE]...: the MRAM image to boot, and what root sets at the
console (`sysctl -w`, in this order) right after the login, before any user's session. The
same offsets and seed for every CONFIG, and the runs of the configurations take turns.
What a run leaves is in BUILD/gate2/NAME-<offset>, as the gate's own; result.json has in
addition "kernel": version, clock rate, the scheduler's settings, seconds to the login.
--trace: with the simulator of sim-trace.diff, in G2_TRACE=BUILD/gate2/NAME-<offset>.trace.
"""
import argparse, json, os, subprocess, sys, time

sys.dont_write_bytecode = True
TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
sys.path.insert(0, os.path.join(TOP, "tests", "gate"))
import g2, g2rig, g2users


def job(build, name, offset, seed, settings):
    seen = {}

    class Cmmc(g2rig.Cmmc):
        def expect(self, pat, secs):
            r = g2rig.Cmmc.expect(self, pat, secs)
            if pat == b"login: ":
                seen.setdefault("login", self.con.clock())
            return r

        def boot(self, when):
            g2rig.Cmmc.boot(self, when)
            said = [self.sh("sysctl -w %s 2>&1; echo status $?" % s) for s in settings]
            now = self.sh("sysctl kern.version kern.clockrate kern.sched")
            os.environ.pop("G2_TRACE", None)    # the second start would write over it
            if "now" not in seen:
                seen.update(said=said, now=now)
                print("\n".join(said + [now]), flush=True)
            g2rig.need(all("status 0" in s for s in said), "a setting was refused: %r" % said)
    g2users.Cmmc = Cmmc
    rc = g2users.run(build, offset, seed, True, name + "-")
    path = os.path.join(build, "gate2", "%s-%s" % (name, offset or ""), "result.json")
    with open(path) as f:
        r = json.load(f)
    r["kernel"] = seen
    with open(path, "w") as f:
        json.dump(r, f)
    return rc


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument("build")
    ap.add_argument("configs")
    ap.add_argument("--runs", type=int, default=128)
    ap.add_argument("--first", type=int, default=0)
    ap.add_argument("--jobs", type=int, default=g2.jobs_at_a_time())
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--trace", action="store_true")
    ap.add_argument("--job", type=int)
    a = ap.parse_args()
    build = os.path.abspath(a.build)
    configs = []
    for c in a.configs.split(","):
        name, rest = c.split("=", 1)
        image, *settings = rest.split(":")
        configs.append((name, os.path.abspath(image), settings, c))
    if a.job is not None:
        return min(job(build, configs[0][0], a.job, a.seed, configs[0][2]), 100)
    g2rig.shim(build)
    waiting = [(n, c) for n in range(a.first, a.first + a.runs) for c in configs]
    total, running, bad, t0 = len(waiting), {}, [], time.time()
    while waiting or running:
        while waiting and len(running) < a.jobs:
            n, c = waiting.pop(0)
            out = os.path.join(build, "gate2", "%s-%s" % (c[0], n or ""))
            env = dict(os.environ, NBIMAGE=c[1])
            os.makedirs(os.path.join(build, "gate2"), exist_ok=True)
            if a.trace:
                env["G2_TRACE"] = out + ".trace"
            log = open(out + ".log", "w")
            running[(n, c[0])] = subprocess.Popen(
                [sys.executable, os.path.abspath(__file__), build, c[3], "--seed", str(a.seed), "--job", str(n)],
                env=env, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, preexec_fn=g2rig.orphan)
        time.sleep(0.1)
        for k, p in list(running.items()):
            if p.poll() is not None:
                del running[k]
                if p.returncode:
                    bad.append(k)
                    print("FAILED", k, p.returncode, flush=True)
    print("%d runs, %d at a time, %.0f s, %d failed" % (total, a.jobs, time.time() - t0, len(bad)))
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())

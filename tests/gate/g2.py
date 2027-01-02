#!/usr/bin/env python3
"""g2.py BUILDDIR [--target host|cmmc|dos|users|power]... [--day N]... [--vignette N]...
-- gate G2.

One user does a week of normal work on each target (g2week.py, g2days.py), and
four users share one CMMC-68 (target users, g2users.py). Target power stops the
machine between "Saved" and the finished file (g2power.py). The vignettes
(g2vig.py) are short pieces of work with the features that the week leaves out,
each on a machine of its own. What a day leaves is kept, so a day can be
repeated alone, and a vignette always can:

    tests/gate/g2.sh build/g2 --target cmmc --day 3
    tests/gate/g2.sh build/g2 --target host --day 1 --step Calc --show
    tests/gate/g2.sh build/g2 --target dos --vignette 3
    tests/gate/g2.sh build/g2 --target users --no-vignettes --runs 32
    tests/gate/g2.sh build/g2 --target users --no-vignettes --offset 5

The four users are run --runs times, each on a machine of its own, and their typing is
judged by the mean (g2users.py); only the first of these runs makes the checks that are
not about typing. To compare two builds: g2cmp.py.

All of these are jobs that do not depend on one another. G2_JOBS of them run at a
time (default: half of the processors); the results are the same with G2_JOBS=1.

BUILDDIR/gate2/<target> gets the screen of each step that failed (dayN-failNN.txt),
all that was sent to the terminal (dayN.tty), the state after each day and
resultN.json, from which --report prints the tables of a report (g2report.py). What
the gate is and what it found: docs/phase0/g2-report.md.
The exit status is 1 if a step failed, or the typing of four users is over its budget
by more than twice the error. Other missed budgets are shown and do not fail the gate.
"""
import faulthandler, signal
import argparse, json, os, subprocess, sys, time

sys.dont_write_bytecode = True          # nothing beside the sources
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import g2data, g2rig, g2week


RUNS = 16       # of four users, in the gate


def run_target(build, target, days, step, show):
    out = os.path.join(build, "gate2", target)
    os.makedirs(out, exist_ok=True)
    m = {"host": g2rig.Host, "dos": g2rig.Dos, "cmmc": g2rig.Cmmc}[target](build, os.path.join(out, "work"))
    w = g2week.Week(m, out, show)
    w.TERMS = {"host": {3: "xterm"}, "cmmc": {3: "xterm"}}.get(target, {})
    first = m.term
    failed = 0
    t0 = time.time()
    for day in days:
        kept = os.path.join(out, "after%d" % (day - 1))
        m.term = first
        if day == 1:
            m.make(dict(g2data.files(), **g2data.ini(target)))
            w.state = {}
        elif os.path.exists(kept):
            m.load(kept)
            with open(kept + ".json") as f:
                w.state = json.load(f)
        else:
            sys.exit("%s: day %d has to be run before day %d" % (target, day - 1, day))
        t1 = time.time()
        try:
            failed += g2week.run_day(w, day, step)
        finally:
            m.shut()
        if not step:
            m.save(os.path.join(out, "after%d" % day))
            with open(os.path.join(out, "after%d.json" % day), "w") as f:
                json.dump(w.state, f)
            keep(out, day, w, time.time() - t1)
    print("%-5s %d steps failed, %d s" % (target, failed, time.time() - t0), flush=True)
    return failed


def keep(out, day, w, secs):
    """What the report is made from."""
    path = os.path.join(out, "result%d.json" % day)
    with open(path, "w") as f:
        json.dump(dict(secs=secs, term=w.m.term, results=[r for r in w.results if r["day"] == day], values=w.values,
                       notes=w.notes, waits=sorted((x for x in w.waits if x[1] == day), reverse=True)[:40],
                       echo=sorted(w.echo), bursts=sorted(w.bursts), sessions=[x for x in w.sessions if x[0] == day]), f, indent=1)
    w.values.clear()
    w.echo.clear()
    w.bursts.clear()
    del w.notes[:]


def jobs_at_a_time():
    """G2_JOBS, else half of the processors: a simulator or emulator each takes one."""
    n = os.environ.get("G2_JOBS")
    return max(1, int(n)) if n else max(1, (os.cpu_count() or 2) // 2)


def one_job(build, a):
    """In a process of its own. Returns the number of failures."""
    kind, target, n = a.job.split(":")
    if kind == "vig":
        import g2vig
        return g2vig.run(build, target, int(n), a.step, a.show)
    if kind in ("users", "typing", "cmp"):          # with the other checks; without; for g2cmp.py
        import g2users
        return g2users.run(build, int(n), a.seed, kind != "users", "cmp" if kind == "cmp" else "users")
    if kind == "power":
        import g2power
        return g2power.run(build, (target,), n)
    return run_target(build, target, a.day or range(1, 6), a.step, a.show)


def run_jobs(jobs, limit, extra, tell=None):
    """Runs each job in a process, limit at a time. Returns job -> (failures, seconds).
    A job is a text for --job, or a pair of a build and such a text.
    tell(n) is called when n jobs are done."""
    waiting, running, done = list(jobs), {}, {}
    try:
        while waiting or running:
            while waiting and len(running) < limit:
                j = waiting.pop(0)
                b, job = (extra[0], j) if isinstance(j, str) else j
                running[j] = (subprocess.Popen([sys.executable, os.path.abspath(__file__), b, "--job", job]
                                               + extra[1:], stdin=subprocess.DEVNULL, preexec_fn=g2rig.orphan),
                              time.time())
            time.sleep(0.1)
            for j, (p, t0) in list(running.items()):
                if p.poll() is not None:
                    done[j] = (p.returncode, time.time() - t0)
                    del running[j]
                    if tell:
                        tell(len(done))
    finally:
        for p, _ in running.values():
            p.kill()
    return done


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument("build")
    ap.add_argument("--target", action="append", choices=("host", "cmmc", "dos", "users", "power"))
    ap.add_argument("--day", action="append", type=int, choices=range(1, 6))
    ap.add_argument("--vignette", action="append", type=int, help="only this vignette; 0: all of them")
    ap.add_argument("--offset", action="append", type=int, help="users: only the run with this number, for each N "
                    "given (g2users.py)")
    ap.add_argument("--runs", type=int, default=RUNS, help="users: so many runs, numbers 0 and up (default %d)" % RUNS)
    ap.add_argument("--seed", type=int, default=1, help="users: other typists (default 1)")
    ap.add_argument("--no-vignettes", action="store_true")
    ap.add_argument("--step", help="only the steps with this in their name; nothing is kept")
    ap.add_argument("--show", action="store_true", help="print the screen after each step")
    ap.add_argument("--report", action="store_true", help="only write the tables from what the last run left")
    ap.add_argument("--job", help=argparse.SUPPRESS)
    a = ap.parse_args()
    build = os.path.abspath(a.build)
    if a.report:
        import g2report
        return g2report.write(build, sys.stdout)
    if a.job:
        faulthandler.register(signal.SIGUSR1)       # where does it stand?
        return min(one_job(build, a), 100)
    import g2users, g2vig
    targets = a.target or ["users", "dos", "power", "cmmc", "host"]
    broken = g2vig.BROKEN if not a.vignette or 0 in a.vignette else {}
    numbers = list(g2vig.VIGS) if not a.vignette or 0 in a.vignette else a.vignette
    offsets = a.offset or range(max(a.runs, 1))
    jobs = []                                       # the long ones first
    if a.vignette is None:
        for t in targets:
            jobs += ["power:%s:%s" % (x, k) for x in ("dos", "cmmc") for k in ("write", "calc")] \
                if t == "power" else ["%s:cmmc:%d" % ("typing" if i else "users", n) for i, n in enumerate(offsets)] if t == "users" else ["week:%s:0" % t]
    if a.day is None and not a.no_vignettes:
        jobs += ["vig:%s:%d" % (t, n) for t in ("dos", "cmmc", "host") if t in targets for n in numbers]
    g2rig.shim(build)
    limit, t0 = jobs_at_a_time(), time.time()
    done = run_jobs(jobs, limit, [build, "--seed=%d" % a.seed] + ["--day=%d" % d for d in a.day or ()]
                    + (["--step", a.step] if a.step else []) + (["--show"] if a.show else []))
    print()
    over = g2users.judge(build, offsets) if "users:cmmc:%d" % offsets[0] in done else 0
    for kind in ("week", "vig", "users", "typing", "power"):
        for t in ("host", "cmmc", "dos"):
            mine = {j: r for j, r in done.items() if j.startswith("%s:%s:" % (kind, t))}
            if mine:
                bad = ["%s %s" % (j.split(":")[2], n if n > 0 else "crashed") for j, (n, _) in mine.items() if n]
                print("G2 %-5s %-4s %s; %d jobs, %.0f s of work, the longest %.0f s" % (
                    kind, t, "failed: " + ", ".join(bad) if bad else "passed", len(mine),
                    sum(s for _, s in mine.values()), max(s for _, s in mine.values())))
    for name, why in broken.items():
        print("G2 vig   %s.py was not run: %s" % (name, why))
    bad = bool(broken or over) or any(n for n, _ in done.values())
    print("G2: %s, %d jobs, %d at a time, %.0f s" % (
        "FAILED" if bad else "passed", len(done), limit, time.time() - t0))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

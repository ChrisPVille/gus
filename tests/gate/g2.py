#!/usr/bin/env python3
"""g2.py BUILDDIR [--target host|cmmc|dos|users|power]... [--day N]... -- gate G2.

One user does a week of normal work on each target (g2week.py, g2days.py), and
four users share one CMMC-68 (target users, g2users.py). Target power stops the
machine between "Saved" and the finished file (g2power.py). What a day leaves is
kept, so a day can be repeated alone:

    tests/gate/g2.sh build/g2 --target cmmc --day 3
    tests/gate/g2.sh build/g2 --target host --day 1 --step Calc --show

BUILDDIR/gate2/<target> gets the screen of each step that failed (dayN-failNN.txt),
all that was sent to the terminal (dayN.tty), the state after each day and
resultN.json, from which --report writes the tables of docs/phase0/g2-report.md
(g2report.py).
The exit status is 1 if a step failed. A missed budget is shown and does not fail
the gate.
"""
import faulthandler, signal
import argparse, json, os, shutil, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import g2data, g2rig, g2week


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
            m.make(g2data.files())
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


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument("build")
    ap.add_argument("--target", action="append", choices=("host", "cmmc", "dos", "users", "power"))
    ap.add_argument("--day", action="append", type=int, choices=range(1, 6))
    ap.add_argument("--step", help="only the steps with this in their name; nothing is kept")
    ap.add_argument("--show", action="store_true", help="print the screen after each step")
    ap.add_argument("--report", action="store_true", help="only write the tables from what the last run left")
    a = ap.parse_args()
    build = os.path.abspath(a.build)
    if a.report:
        import g2report
        return g2report.write(build, sys.stdout)
    targets = a.target or ["host", "dos", "cmmc", "users", "power"]
    failed = {}

    def one(t):
        failed[t] = 1
        if t == "users":
            import g2users
            failed[t] = g2users.run(build)
        elif t == "power":
            import g2power
            failed[t] = g2power.run(build)
        else:
            failed[t] = run_target(build, t, a.day or range(1, 6), a.step, a.show)

    faulthandler.register(signal.SIGUSR1)       # where does it stand?
    g2rig.shim(build)
    ts = [threading.Thread(target=one, args=(t,)) for t in targets]
    for t in ts:
        t.start()
    for t in ts:
        t.join()
    print("\nG2: %s" % ", ".join("%s %s" % (t, "%d failed" % n if n else "passed")
                                 for t, n in failed.items()))
    return 1 if any(failed.values()) else 0


if __name__ == "__main__":
    sys.exit(main())

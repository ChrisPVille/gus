#!/usr/bin/env python3
"""g2cmp.py BEFORE AFTER [--runs N] [--jobs N] [--seed N] [--show]
-- is typing with four users on one CMMC-68 slower after a change?

BEFORE and AFTER are two build directories with the program for the CMMC-68 and for
this host (make B=... host cmmc). `make cmp-users BEFORE=build/before` sets the paths
of the tools that this needs. Each is run N times (default 128) as gate G2 runs its
four users (g2users.py), run by run with the same offset and seed in both, and the runs
of the two builds take turns, so that a busy host disturbs both alike. Printed are for
each phase the median and the 95th percentile of both, the difference, and its standard
error taken over the N pairs of runs. A difference below two of its errors says nothing.
One below three, among the two dozen figures of the table, is no proof either: run it again with
another seed.

What the runs leave is in BEFORE/gate2/cmp* and AFTER/gate2/cmp*; --show prints the
table from there again. The exit status is 1 if a run failed, never for a difference.
"""
import argparse, os, sys, time

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import g2, g2rig, g2users


def write_time(r):
    """Seconds of processor time of Write while all typed."""
    ann = [next(p["cpu"] for p in m["procs"] if p["uid"] == g2users.USERS[0][1]) for m in r["memory"][-2:]]
    return ann[1] - ann[0]


def row(name, kind, a, b, form="%.0f"):
    """One line: a and b are the figures of the pairs of runs."""
    d, e = g2users.mean([y - x for x, y in zip(a, b)])
    sigma = "-" if not e else "%+.1f" % (d / e)
    print("%-45s %-9s %8s %8s %8s %8s %8s%s" % (
        name, kind, form % g2users.mean(a)[0], form % g2users.mean(b)[0], form.replace("%", "%+") % d,
        "-" if e is None else (form.replace("0f", "1f") % e), sigma,
        "" if not e or abs(d) < 2 * e else "  " + ("SLOWER" if d > 0 else "faster") + ("" if abs(d) >= 3 * e else "?")))


def table(before, after, offsets):
    a, b = (g2users.results(x, offsets, "cmp") for x in (before, after))
    both = sorted(set(a) & set(b))
    print("\nbefore: %s\nafter:  %s\n%d pairs of runs; milliseconds, means" % (before, after, len(both)))
    if len(both) < 2:
        print("too few runs to compare")
        return 1
    print("%-45s %-9s %8s %8s %8s %8s %8s" % ("", "", "before", "after", "differ.", "error", "errors"))
    for name in a[both[0]]["echo"]:
        for kind, title in (("median", "median"), ("p95", "95%")):
            row(name, title, *([r[n]["echo"][name][kind] * 1e3 for n in both] for r in (a, b)))
    row("keys over 100 ms at 5 characters a second", "of a run",
        *([r[n]["echo"][g2users.BUDGETED]["slow"] for n in both] for r in (a, b)), form="%.1f")
    row("processor time of Write, seconds", "of a run", *([write_time(r[n]) for n in both] for r in (a, b)), form="%.1f")
    return 0


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument("before")
    ap.add_argument("after")
    ap.add_argument("--runs", type=int, default=128)
    ap.add_argument("--jobs", type=int, default=g2.jobs_at_a_time(), help="at a time (default: as G2_JOBS)")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--show", action="store_true", help="only the table, from the runs that are there")
    a = ap.parse_args()
    builds = [os.path.abspath(x) for x in (a.before, a.after)]
    if os.path.realpath(builds[0]) == os.path.realpath(builds[1]):
        ap.error("this is the same build twice")
    offsets, failed = range(a.runs), 0
    if not a.show:
        for b in builds:
            for f in ("cmmc/gus", "host/bin/gus", "gen/gus.hlp", "gen/english.gsd"):
                if not os.path.exists(os.path.join(b, f)):
                    ap.error("%s has no %s: make B=%s host cmmc" % (b, f, b))
            g2rig.shim(b)
        t0 = time.time()
        done = g2.run_jobs([(b, "cmp:cmmc:%d" % n) for n in offsets for b in builds], a.jobs,
                           ["", "--seed=%d" % a.seed],
                           lambda n: n % 32 or print("%d of %d runs, %.0f s" % (n, 2 * a.runs, time.time() - t0),
                                                     flush=True))
        bad = ["%s %s" % j for j, (n, _) in done.items() if n]
        failed = len(bad)
        print("%d runs, %d at a time, %.0f s%s" % (len(done), a.jobs, time.time() - t0,
                                                    "; FAILED: " + ", ".join(bad) if bad else ""))
    return 1 if table(builds[0], builds[1], offsets) or failed else 0


if __name__ == "__main__":
    sys.exit(main())

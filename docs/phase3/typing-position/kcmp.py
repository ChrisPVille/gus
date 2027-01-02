#!/usr/bin/env python3
"""kcmp.py BUILD FIRST,NAME,... [RUNS] -- the tables of section 10 from what kern.py left.

Times in ms. Means over the runs; +- is the standard error between the runs. The difference
to FIRST is taken run by run (the same offset in both), with its standard error over the pairs."""
import json, math, os, sys

build, names = sys.argv[1], sys.argv[2].split(",")
runs = int(sys.argv[3]) if len(sys.argv) > 3 else 128
SLOW = "Write, all four at 5 characters a second"


def mean(v):
    m = sum(v) / len(v)
    return m, math.sqrt(sum((x - m) ** 2 for x in v) / (len(v) - 1) / len(v))


got = {}
for n in names:
    got[n] = {}
    for i in range(runs):
        try:
            r = json.load(open(os.path.join(build, "gate2", "%s-%s" % (n, i or ""), "result.json")))
        except OSError:
            continue
        if "Notes, all four typing" in r["echo"]:
            got[n][i] = r
both = sorted(set.intersection(*(set(g) for g in got.values())))
for n in names:
    k = got[n][both[0]]["kernel"]
    print(n, len(got[n]), "runs;", k["now"].split("\n")[0], "; login after %.2f s;" % k["login"], " ".join(s.split("\n")[0] for s in k["said"]))
print(len(both), "offsets that all have\n")


def line(title, f, form="%.0f"):
    v = {n: [f(got[n][i]) for i in both] for n in names}
    out = "| %s |" % title
    for n in names:
        m, e = mean(v[n])
        out += (" " + form + " ± " + ("%.1f" if form == "%.0f" else "%.2f") + " ") % (m, e)
        if n != names[0]:
            d, de = mean([b - a for a, b in zip(v[names[0]], v[n])])
            out += "(%+.1f ± %.1f: %+.1f) " % (d, de, d / de if de else 0)
        out += "|"
    print(out)


print("| | " + " | ".join(names) + " |")
for name in got[names[0]][both[0]]["echo"]:
    for k in ("median", "p95", "longest"):
        line("%s, %s" % (name, k), lambda r: r["echo"][name][k] * 1e3)
for k in ("median", "p95"):
    line("menu, " + k, lambda r: r["menu"][k] * 1e3)
print("\nall keys of all runs: number, over 50, 100, 150, 200, 300, 500 ms (per cent); 99th, 99.9th percentile, longest")
for name in got[names[0]][both[0]]["echo"]:
    for n in names:
        e = [got[n][i]["echo"][name] for i in both]
        if "keys" not in e[0]:
            continue
        v = sorted(w * 1e3 for x in e for _, w in x["keys"])
        print("| %s | %s | %d | %s | %.0f | %.0f | %.0f |" % (name, n, len(v), " | ".join("%d (%.2f)" % (
            sum(w > s for w in v), 100 * sum(w > s for w in v) / len(v)) for s in (50, 100, 150, 200, 300, 500)),
            v[int(len(v) * .99)], v[int(len(v) * .999)], v[-1]))
for s in (.1, .15, .2):
    line("keys over %d ms in a run, 5 characters a second" % (s * 1e3),
         lambda r: sum(w > s for _, w in r["echo"][SLOW]["keys"]), "%.2f")
line("runs over the budget of 165 ms (share)", lambda r: r["echo"][SLOW]["p95"] > .165, "%.2f")
print("\nprocessor time from the sample at rest to the one at the end of the typing, s")
for who in ("gus", "g2pty", "system"):
    line(who, lambda r: r["cpu"].get(who, 0), "%.1f")
for uid, who in ((1001, "Write"), (1003, "Plan"), (1004, "Notes"), (1002, "Calc")):
    line(who, lambda r: [next(p["cpu"] for p in m["procs"] if p["uid"] == uid) for m in r["memory"][-2:]][1]
         - [next(p["cpu"] for p in m["procs"] if p["uid"] == uid) for m in r["memory"][-2:]][0], "%.1f")
line("free memory with four typing, MB", lambda r: r["memory"][-1]["free"] / 1048576, "%.1f")

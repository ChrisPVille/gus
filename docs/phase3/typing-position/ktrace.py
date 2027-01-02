#!/usr/bin/env python3
"""ktrace.py BUILD NAME,... OFFSETS -- the traced runs of kern.py: where the processor was, and
what happened to the keys of Write (the method of preempt.py, for any kernel).

Write is the context with the most user time while only Write's user types; the two helpers
are those that call gettimeofday most. OFFSETS: 0-15."""
import bisect, collections, json, os, sys
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tr2 import TL

ALONE, FIVE, FULL = ("Write, the others at rest", "Write, all four at 5 characters a second", "Write, all four typing")
NOPAUSE, IDLE = "Write, all four typing, Calc without a pause", "Write, three sessions idle for minutes"
C = 8e6


def who(s):
    return "kernel" if s in ("irq", "kt", "kx") else "idle" if s == "idle" else int(s[1:].split(":")[0])


def cut(tl, a, b):
    """The pieces from a to b: (who, cycles), neighbours of the same kind joined."""
    i, seq = max(bisect.bisect_right(tl.st_t, a) - 1, 0), []
    while i < len(tl.st_t) and tl.st_t[i] < b:
        n = min(tl.st_t[i + 1] if i + 1 < len(tl.st_t) else b, b) - max(tl.st_t[i], a)
        w = who(tl.st_s[i])
        if seq and seq[-1][0] == w:
            seq[-1][1] += n
        else:
            seq.append([w, n])
        i += 1
    return seq


def share(seq):
    t = collections.Counter()
    for w, n in seq:
        t[w] += n
    return t


def one(job):
    build, name, off = job
    base = os.path.join(build, "gate2", "%s-%s" % (name, off or ""))
    echo = json.load(open(os.path.join(base, "result.json")))["echo"]
    keys = {p: [(int(round(t * C)), int(round((t + d) * C))) for t, d in echo[p]["keys"]] for p in (ALONE, FIVE, FULL, NOPAUSE, IDLE)}
    load = lambda a, b: TL(base + ".trace", a, b)
    span = lambda p: (keys[p][0][0], keys[p][-1][0])
    a, b = span(ALONE)
    t = share(cut(load(a, b), a, b))
    write = max((w for w in t if isinstance(w, int)), key=lambda w: t[w])
    out = dict(name=name, off=off, phases={}, keys=[])
    a = keys[IDLE][0][0]
    tl = load(int(a - 28 * C), int(a - C))
    out["rest"] = {str(k): v / (27 * C) for k, v in share(cut(tl, int(a - 28 * C), int(a - C))).items()}
    out["hz"] = len(tl.ticks) / 27
    for p in (FIVE, FULL, NOPAUSE):
        a, b = span(p)
        tl = load(int(a - C), int(keys[p][-1][1] + C))
        calls = collections.Counter(c for _, _, c, n in tl.sys if n == 418)
        helpers = {c for c, _ in calls.most_common(2) if c != write}
        t = share(cut(tl, a, b))
        kind = collections.Counter()
        for k, v in t.items():
            kind["Write" if k == write else "helpers" if k in helpers else k if isinstance(k, str) else "others"] += v / (b - a)
        switches = sum(x[0] != y[0] for x, y in zip(*(lambda s: (s, s[1:]))([x for x in cut(tl, a, b) if isinstance(x[0], int)])))
        out["phases"][p] = dict(kind, switches=switches / ((b - a) / C))
        for x, y in keys[p]:
            began, before, mid, first, longest = False, 0, collections.Counter(), None, 0
            gone = 0
            for w, n in cut(tl, x, y):
                if w == write:
                    began, gone = True, 0
                elif isinstance(w, int):
                    if began:
                        first = first or ("helper" if w in helpers else "session")
                        mid["helpers" if w in helpers else "sessions"] += n
                    else:
                        before += n
                if w != write:
                    gone += n
                    longest = max(longest, gone)
            m = sum(mid.values())
            out["keys"].append((p, (y - x) / 8e3, "interrupted" if m > 4000 else "waited" if before > 4000 else "alone", first,
                                before / 8e3, m / 8e3, longest / 8e3))
    return out


def main():
    lo, hi = map(int, sys.argv[3].split("-"))
    names = sys.argv[2].split(",")
    with Pool(10) as pool:
        got = pool.map(one, [(sys.argv[1], n, o) for n in names for o in range(lo, hi + 1)], 1)
    mean = lambda v: sum(v) / max(len(v), 1)
    for n in names:
        g = [x for x in got if x["name"] == n]
        print("\n%s: %d runs, %.1f ticks a second; at rest idle %.1f %%, kernel %.1f %%, processes %.1f %%" % (
            n, len(g), mean([x["hz"] for x in g]), 100 * mean([x["rest"].get("idle", 0) for x in g]), 100 * mean([x["rest"].get("kernel", 0) for x in g]),
            100 * mean([sum(v for k, v in x["rest"].items() if k not in ("idle", "kernel")) for x in g])))
        for p in (FIVE, FULL, NOPAUSE):
            print("  %s: %s, %.0f switches/s" % (p, ", ".join("%s %.1f %%" % (k, 100 * mean([x["phases"][p].get(k, 0) for x in g])) for k in (
                "idle", "kernel", "Write", "helpers", "others")), mean([x["phases"][p]["switches"] for x in g])))
            ks = [k for x in g for k in x["keys"] if k[0] == p]
            for kind in ("alone", "waited", "interrupted"):
                v = [k for k in ks if k[2] == kind]
                print("    %-11s %5d keys (%4.1f %%), mean %4.0f ms, longest %5.0f; others ran before %4.0f ms, after it began %4.0f; first to run "
                      "a helper in %d; over 100 ms: %d" % (kind, len(v), 100 * len(v) / len(ks), mean([k[1] for k in v]), max([k[1] for k in v] or [0]),
                                         mean([k[4] for k in v]), mean([k[5] for k in v]), sum(k[3] == "helper" for k in v), sum(k[1] > 100 for k in v)))
            print("    Write away for over 500 ms at a stretch: %d keys, over 1 s: %d" % (sum(k[6] > 500 for k in ks), sum(k[6] > 1000 for k in ks)))


if __name__ == "__main__":
    main()

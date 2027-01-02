#!/usr/bin/env python3
"""stat.py [-t TAG] variant... : mean over offsets of each statistic, per variant."""
import json, sys, glob, math, os, re
W = os.path.dirname(os.path.abspath(__file__))
KEYS = ["Write, the others at rest", "Write, all four at 5 characters a second", "Write, with Plan and Notes typing",
        "Write, all four typing", "Write, all four typing, Calc without a pause", "Write, three sessions idle for minutes"]
def load(v, tag=""):
    r = {}
    for f in glob.glob(os.path.join(W, "v", v, "gate2", "users*", "result.json")):
        m = re.match(r"users(\d*)(?:-(.*))?$", f.split("/")[-2])
        if (m.group(2) or "") != tag: continue
        try: d = json.load(open(f))
        except Exception: continue
        if "Write, three sessions idle for minutes" in d["echo"]: r[int(m.group(1) or 0)] = d
    return r
def ms(v):
    m = sum(v) / len(v); s = math.sqrt(sum((x - m) ** 2 for x in v) / (len(v) - 1)) if len(v) > 1 else 0
    return m, s / math.sqrt(len(v))
if __name__ == "__main__":
    a = sys.argv[1:]; tags = [""]
    if a[0] == "-t": tags = a[1].split(","); a = a[2:]
    R = [(v + (t and "-" + t), load(v, t)) for v in a for t in tags]
    off = sorted(set.intersection(*[set(r) for _, r in R])); print(len(off), "offsets", " ".join(n for n, _ in R))
    for k in KEYS:
        for st in ("median", "p95", "longest"):
            line = []
            for _, r in R:
                v = [r[o]["echo"][k][st] * 1e3 for o in off]; m, e = ms(v); line.append("%5.0f±%-3.0f" % (m, e))
            print("%-44s %-7s %s" % (k[:44], st, " ".join(line)))
    print("cpu Write", " ".join("%5.1f" % ms([[p["cpu"] for p in r[o]["memory"][-1]["procs"] if p["uid"] == 1001][0] - [p["cpu"] for p in r[o]["memory"][-2]["procs"] if p["uid"] == 1001][0] for o in off])[0] for _, r in R))

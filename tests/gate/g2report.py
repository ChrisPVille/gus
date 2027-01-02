"""g2report.py -- the tables of docs/phase0/g2-report.md, made from what the last
run of the gate left in BUILDDIR/gate2 (g2.py BUILDDIR --report)."""
import glob, json, os, re

import g2users

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(os.path.dirname(HERE))
WEEK = ("host", "cmmc", "dos")
DAYS = ("Monday", "Tuesday", "Wednesday", "Thursday", "Friday")

# What the week leaves out of a requirement that it exercises. A vignette that
# exercises the row closes the gap, except where STILL says what remains.
STILL = {
}
PART = {
    "CA-2": "no names and no references across sheets",
    "CA-3": "of about 100 functions only the ten of the budget and the proofs",
    "CA-5": "currency, percent, date and time formats not used",
    "CA-7": "sorting and go to; no find and replace",
    "CA-10": "no TSV",
    "CL-7": "only the week page; no month, day or agenda page",
    "CD-7": "a list and labels",
    "CL-3": "weekly with an exception; no other rules",
    "PL-7": "filters by text and by the box; no tag",
    "PL-12": "list and board; no chart",
    "SH-7": "title, bullets, chart",
    "WR-12": "no named version, no compare",
    "PR-12": "4 slides to a page and labels",
    "SY-6": "see WR-12",
    "DK-12": "no stale lock",
    "SH-9": "a chart from a range; by hand, not by the dialog",
    "LT-15": "Write, Show, Cal, Cards, Plan",
    "NT-10": "the notebook as Markdown, from the shell",
}
# Requirements of the four-user and power legs, by the names of their checks.
OTHER = {"SY-3": "a second session opens", "DK-12": "a second session opens"}


def load(path):
    try:
        with open(path) as f:
            return json.load(f)
    except OSError:
        return None


def rows():
    """The Phase 2 rows of the catalogue: id, whether only the full edition has
    it (DOS has not), status with its note."""
    for l in open(os.path.join(TOP, "docs", "phase0", "catalogue.md")):
        c = [x.strip() for x in l.split("|")]
        if len(c) > 9 and c[6] == "2" and re.match(r"[A-Z]{2}-\d+$", c[1]):
            yield c[1], c[4] == "Full", c[9]


def table(out, head, body):
    out.write("| %s |\n|%s\n" % (" | ".join(head), " --- |" * len(head)))
    for r in body:
        out.write("| %s |\n" % " | ".join(str(x).replace("|", "/").replace("\n", " ") for x in r))
    out.write("\n")


def seconds(v):
    return "%.0f ms" % (v * 1e3) if v < 1 else "%.1f s" % v


def write(build, out):
    gate = os.path.join(build, "gate2")
    days = {t: {d: load(os.path.join(gate, t, "result%d.json" % d)) for d in range(1, 6)} for t in WEEK}
    steps = [(t, r) for t in WEEK for d in range(1, 6) if days[t][d] for r in days[t][d]["results"]]

    vigs = {}       # number -> target -> what g2vig.py saved
    for t in WEEK:
        for f in glob.glob(os.path.join(gate, t, "vig*.json")):
            vigs.setdefault(int(re.search(r"(\d+)\.json$", f).group(1)), {})[t] = load(f)
    played = [(t, r) for n in sorted(vigs) for t in WEEK if t in vigs[n] for r in vigs[n][t]["results"]]

    out.write("### The week: steps passed / failed / not exercised\n\n")
    body = []
    for t in WEEK:
        line, secs = [t], 0
        for d in range(1, 6):
            x = days[t][d]
            if not x:
                line.append("not run")
                continue
            n = [sum(1 for r in x["results"] if r["ok"] is k) for k in (True, False, None)]
            line.append("%d / %d / %d" % tuple(n))
            secs += x.get("secs", 0)
        body.append(line + ["%.0f min" % (secs / 60)])
    table(out, ("Target",) + DAYS + ("Run time",), body)

    bad = [(t, r) for t, r in steps if r["ok"] is False]
    if bad:
        out.write("Failed:\n\n")
        for t, r in bad:
            out.write("- %s, %s, %s: %s\n" % (t, DAYS[r["day"] - 1], r["step"], r["text"].split("\n")[0][:300]))
        out.write("\n")
    out.write("Not exercised:\n\n")
    for t, r in steps:
        if r["ok"] is None:
            out.write("- %s, %s: %s\n" % (t, r["step"], r["text"].replace("not exercised: ", "")))
    out.write("\n")

    if vigs:
        out.write("### Vignettes: steps passed / failed / not exercised, and seconds\n\n")
        body = []
        for n in sorted(vigs):
            line = [n, next(iter(vigs[n].values()))["title"]]
            for t in WEEK:
                x = vigs[n].get(t)
                line.append("%d / %d / %d, %.0f s" % (tuple(sum(1 for r in x["results"] if r["ok"] is k)
                                                            for k in (True, False, None)) + (x["secs"],))
                            if x else "not run")
            ids = {i for x in vigs[n].values() for r in x["results"] if r["ok"] for i in r["reqs"]}
            body.append(line + [" ".join(sorted(ids, key=lambda i: (i[:3], int(i[3:]))))])
        table(out, ("No", "Vignette") + WEEK + ("Rows",), body)
        for mark, title in ((False, "Failed"), (None, "Not exercised")):
            lines = {}
            for n in sorted(vigs):
                for t in WEEK:
                    for r in vigs[n].get(t, {"results": []})["results"]:
                        if r["ok"] is mark:
                            what = r["text"].split("\n")[0][:300].replace("not exercised: ", "")
                            lines.setdefault((n, r["step"], what), []).append(t)
            if lines:
                out.write(title + ":\n\n")
                for (n, step, what), on in lines.items():
                    out.write("- %d, %s (%s): %s\n" % (n, step, ", ".join(on), what))
                out.write("\n")

    out.write("### Measurements of the week\n\n")
    names = []
    for t in ("cmmc", "dos"):
        for d in range(1, 6):
            names += [n for n in (days[t][d] or {"values": {}})["values"] if n not in names]
    body = []
    for n in names:
        line = [n]
        for t in ("cmmc", "dos"):
            v = [x["values"][n] for x in days[t].values() if x and n in x["values"]]
            line.append("" if not v else seconds(max(a[0] for a in v)) if v[0][1] == "s"
                        else "%s %s" % ("{:,}".format(int((min if "free" in n else max)(a[0] for a in v))), v[0][1]))
        body.append(line)
    table(out, ("Largest of the week", "CMMC-68", "DOS (emu2)"), body)

    out.write("### Waits and traffic\n\n")
    body = []
    for t in ("cmmc", "dos"):
        for d in range(1, 6):
            x = days[t][d]
            if not x:
                continue
            e = x["echo"]
            s = max(x["sessions"], key=lambda s: s[1]) if x["sessions"] else None
            total = sum(s[1] for s in x["sessions"])
            w = x["waits"][0] if x["waits"] else (0, d, "-")
            body.append((t, DAYS[d - 1], x["term"], "{:,}".format(total),
                         "%.0f" % (s[1] / s[2]) if s else "",
                         "{:,}, {:,}".format(x["bursts"][int(len(x["bursts"]) * .95)], x["bursts"][-1])
                         if x.get("bursts") else "", "%s after %s" % (seconds(w[0]), w[2]),
                         "%s, %s" % (seconds(e[len(e) // 2]), seconds(e[int(len(e) * .95)])) if e else ""))
    table(out, ("Target", "Day", "Terminal", "Bytes sent", "Bytes a second", "Bytes for one key: 95%, most",
                "Longest wait",
                "Echo of a character: median, 95%"), body)
    for t in WEEK:
        for d in range(1, 6):
            for n in (days[t][d] or {"notes": []})["notes"]:
                out.write("- %s: %s\n" % (t, n))
    out.write("\n")

    out.write("### Power cut between Saved and the finished file\n\n")
    for t in ("cmmc", "dos"):
        for k in ("write", "calc"):
            x = load(os.path.join(gate, "power", "%s-%s.json" % (t, k)))
            if x:
                table(out, ("%s, %s: when" % (t, k), "Check", "Result", "Seen"),
                      [(r["place"], r["check"], {True: "ok", False: "FAILED", None: "note"}[r["ok"]], r["text"])
                       for r in x])

    u = load(os.path.join(gate, "users", "result.json"))
    typing = load(os.path.join(gate, "typing.json"))
    if u:
        out.write("### Four users on one CMMC-68 of 64 MB\n\n")
        table(out, ("Check", "Result", "Seen"),
              [(c["check"], {True: "ok", False: "FAILED", None: "note"}[c["ok"]], c["text"]) for c in u["checks"]])
        mb = lambda n: "%.2f" % (n / 1048576)
        table(out, ("Memory, MB", "Free", "Anonymous", "File pages", "Swap", "Resident, virtual per process"),
              [(r["label"], mb(r["free"]), mb(r["anon"]), mb(r["file"]), mb(r["swap"]),
                "; ".join("%s, %s" % (mb(p["rss"]), mb(p["vsz"])) for p in r["procs"])) for r in u["memory"]])
    if typing:
        out.write("%s: %s.\n\n" % (typing["check"][:1].upper() + typing["check"][1:], typing["text"]))
        cell = lambda v: "%.0f, %s, %.0f to %.0f" % (g2users.mean(v)[0], "-" if len(v) < 2 else "%.0f"
                                                     % g2users.mean(v)[1], min(v), max(v))
        table(out, ("Mean of %d runs, its standard error, range; ms" % typing["runs"], "Median", "95%",
                    "Keys over 100 ms in a run"),
              [(name, cell(x["median"]), cell(x["p95"]), "%.1f of %.0f" % (g2users.mean(x["slow"])[0],
                g2users.mean(x["n"])[0])) for name, x in typing["table"].items()])

    out.write("### Audit of the Phase 2 requirements\n\n")
    count, body, unbuilt = {}, [], []
    for i, full, status in rows():
        if status.startswith("planned"):
            verdict, why = "not built", ""
            unbuilt.append(i)
        else:
            mine = [(t, r) for t, r in steps + played if i in r["reqs"] and not (full and t == "dos")]
            u_ = [c for c in (u or {"checks": []})["checks"] if i in OTHER and c["check"].startswith(OTHER[i])]
            wrong = sorted({t for t, r in mine if r["ok"] is False} | {"cmmc" for c in u_ if c["ok"] is False})
            right = sorted({t for t, r in mine if r["ok"]} | {"cmmc" for c in u_ if c["ok"]})
            why = "; ".join(sorted({r["step"].replace("files: ", "") for _, r in mine if r["ok"] is not None}))
            if wrong:
                verdict = "exercised and failed (%s)" % ", ".join(wrong)
            elif right:
                part = dict(PART, **{x: "" for _, r in played if r["ok"] for x in r["reqs"]})
                part.update(STILL)
                verdict = "verified by gate" if not part.get(i) and not status.startswith("partly") else \
                    "verified in part"
                lacks = [part[i]] if part.get(i) else []
                if status.startswith("partly"):
                    lacks.append("catalogue: " + status.split(":", 1)[-1].strip())
                why += (". Limits: " + "; ".join(lacks)) if lacks else ""
                if len(right) < 3:
                    why += " (%s only)" % ", ".join(right)
            else:
                verdict = "not exercised"
        count[re.sub(r" \(.*", "", verdict)] = count.get(re.sub(r" \(.*", "", verdict), 0) + 1
        if verdict != "not built":
            body.append((i, verdict, why))
    table(out, ("Verdict", "Rows"), sorted(count.items()))
    table(out, ("Row", "Verdict", "By what, and what is missing"), body)
    out.write("Not built: %s.\n" % ", ".join(unbuilt))
    return 0

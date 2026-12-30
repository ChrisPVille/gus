#!/usr/bin/env python3
"""g2try.py -- for writing vignettes of gate G2: does some of the steps of one, then
the lines of Python that come on standard input, with w (the user), s (his session),
m (the machine) and p(), which prints the screen.

    python3 tests/gate/g2try.py build/x VIGNETTE host|cmmc|dos STEPS < lines

STEPS: the numbers of steps to do first, such as 0,1,3 (0 is the first), "all" or
"none". Waits end after 10 s (60 on the CMMC-68), or G2_LIMIT. KEEP=1 leaves the
files in build/x/gate2/try-*. An exception prints the screen.
"""
import os, sys, traceback
sys.dont_write_bytecode = True          # nothing beside the sources
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import g2vig
from g2vig import *

build = os.path.abspath(sys.argv[1])
n, target, steps = int(sys.argv[2]), sys.argv[3], sys.argv[4]
v = VIGS[n]
out = os.path.join(build, "gate2", "try-%s-%d-%d" % (target, n, os.getpid()))
os.makedirs(out)
m = machine(target, build, os.path.join(out, "work"))
m.term = v.terms.get(target, m.term)
w = Vig(m, out, v)
limit = float(os.environ.get("G2_LIMIT", "10" if target != "cmmc" else "60"))
Session.limit = limit
def p(a=0, b=99):
    """The screen, or its rows a to b, without the empty ones."""
    c = w.s.screen
    print("\n".join("%2d %s" % (y, c.row(y)) for y in range(a, min(b + 1, c.rows)) if c.row(y).strip(" ^#v|")),
          "\n-- cursor", c.x, c.y, flush=True)
try:
    m.make(v.files(build, target) if callable(v.files) else v.files)
    w.step_name, w.step_reqs = "start", []
    w.begin(when(v.day)); w.first()
    for i, (name, reqs, f, full) in enumerate(v.steps):
        if steps == "all" or str(i) in steps.split(","):
            if full and target == "dos": continue
            w.step_name = name
            f(w); print("done", name, flush=True)
    s = w.s
    exec(sys.stdin.read())
except BaseException:
    traceback.print_exc()
    if w.s: p()
finally:
    for x in [m] + w.others: x.shut()
    if not os.environ.get("KEEP"): rmtree(out)

#!/usr/bin/env python3
"""dict_test.py GENDIR DIR -- checks tools/mkdict.py: the dictionaries built
into GENDIR hold exactly the words of their lists, damage is noticed, and a
small list with every kind of entry goes there and back. Run by "make test";
DIR is a scratch directory."""
import os, re, subprocess, sys

sys.dont_write_bytecode = True
TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MKDICT = os.path.join(TOP, "tools", "mkdict.py")
LISTS = os.path.join(TOP, "src", "res", "dict")
gen, tmp = sys.argv[1:3]
os.makedirs(tmp, exist_ok=True)
checks = fails = 0


def check(ok, what):
    global checks, fails
    checks += 1
    if not ok:
        fails += 1
        print("FAIL dict_test.py: " + what)


def run(*args):
    return subprocess.run([sys.executable, MKDICT] + list(args), capture_output=True, text=True)


def dump(path):
    r = run("--dump", path)
    check(r.returncode == 0, "--dump %s: %s" % (path, r.stderr))
    return r.stdout.split("\n")[:-1]


def order(word):
    """Alphabetical without regard to case. No two words of the test list
    differ only in case."""
    return word.rstrip("!").lower()


# The test list, read here without mkdict.py.
with open(os.path.join(LISTS, "test.txt")) as f:
    want = sorted((l.strip() for l in f if not l.startswith("#")), key=order)
check(dump(os.path.join(gen, "spelltst.gsd")) == want, "spelltst.gsd is not the sorted test.txt")
with open(os.path.join(gen, "spelltst.txt")) as f:
    check(f.read().split("\n")[:-1] == want, "spelltst.txt is not the sorted test.txt")

# The big one: every plain entry of the Hunspell list is there.
words = dump(os.path.join(gen, "english.gsd"))
have = {w.rstrip("!") for w in words}
folded = {w.lower() for w in have}
check(len(words) > 100000, "english.gsd is small")
check([order(w) for w in words] == sorted(order(w) for w in words), "english.gsd is not sorted")
with open(os.path.join(LISTS, "en_US-large.dic"), encoding="utf-8") as f:
    roots = [l.strip().split("/")[0] for l in f][1:]
roots = [r for r in roots if re.fullmatch("[A-Za-z]+('[A-Za-z]+)*", r) and 1 < len(r) <= 40]
missing = [r for r in roots if r not in have and r.lower() not in folded]
check(not missing, "not in english.gsd: %s" % missing[:10])
for w in "stopped stopping happier happiest tries quickly unmade rebuilt London NASA McDonald".split():
    check(w in have, w + " is not in english.gsd")
check(20 < sum(w.endswith("!") for w in words) < 200, "taboo words are not marked")

# Every kind of entry, odd lengths, words that need no entry of their own.
lines = ["b", "Bee", "BEE", "bee", "Mac", "MAC", "mcx", "McX", "kB", "Kb", "x" * 40, "x" * 41,
         "x" * 20 + "y", "o'clock", "'tis", "caf\u00e9", "one2", "rude!", "US", "a-b", "", "  pad  # note"]
path = os.path.join(tmp, "odd.txt")
with open(path, "w", encoding="utf-8") as f:
    f.write("\n".join(lines))
odd = os.path.join(tmp, "odd.gsd")
check(run("-o", odd, path).returncode == 0, "odd.txt")
check(dump(odd) == ["bee", "Kb", "kB", "Mac", "mcx", "McX", "o'clock", "pad", "rude!", "US",
                    "x" * 40, "x" * 20 + "y"], "odd.gsd: %s" % dump(odd))

# Limits, and damaged files.
r = run("--words", "--max-words", "3", "--common", path, os.path.join(LISTS, "test.txt"))
check(r.returncode == 0 and len(r.stdout.split()) == 3, "--max-words")
check(run("-o", odd, os.devnull).returncode != 0, "an empty list is refused")
with open(os.path.join(gen, "spelltst.gsd"), "rb") as f:
    data = f.read()
for at in (0, 4, 8, 12, 17, 40, 1100, len(data) - 1030):
    bad = bytearray(data)
    bad[at] ^= 1
    with open(odd, "wb") as f:
        f.write(bad)
    r = run("--dump", odd)
    check(r.returncode != 0 and "Traceback" not in r.stderr, "damage at %d: %s" % (at, r.stderr))
with open(odd, "wb") as f:
    f.write(data[:-1])
check(run("--dump", odd).returncode != 0, "a truncated file is refused")

print("%s dict_test.py (%d checks, %d failed)" % ("FAIL" if fails else "PASS", checks, fails))
sys.exit(1 if fails else 0)

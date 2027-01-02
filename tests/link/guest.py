"""guest.py -- gusd and two clients inside NetBSD on the CMMC-68 emulator, for link.py:
one short session of each type, what it took and what gusd needed of the processor."""
import os, re, shutil, sys
import simrun

MHZ = 8                         # the processor of the CMMC-68; the emulator keeps time
# Type, its file, and the clients of each program: of a workbook all are in one, as
# programs do not know each other's numbers for names and sheets.
RUNS = [("write", "one.gw", ["0 0", "1 1"], 60), ("calc", "book.gc", ["0 1"], 40),
        ("records", "set.grf", ["0 0", "1 1"], 60)]

SCRIPT = """
GUSLIB=/mnt/lib; HOME=/mnt/run; TMPDIR=/mnt/run; export GUSLIB HOME TMPDIR
cd /mnt/run
S=/mnt/run/s
printf 'pw\\npw\\n' | gusd init -d $S || exit 1
linkbot users $S ann:pw-ann bob:pw-bob || exit 1
%s
"""
ONE = """
linkbot base {kind} 7 $S/lib/{name} || exit 1
gusd run -f -d $S > {kind}.log 2>&1 & G=$!
n=0; while ! grep -q serves {kind}.log && [ $n -lt 60 ]; do sleep 1; n=$((n+1)); done
echo "SIZE {kind} `ps -o rss= -o time= -p $G`"
a=`date +%s`
{start}
wait {pids} || echo "FAILED a linkbot"
echo "TOOK {kind} $((`date +%s` - a))"
echo "SIZE {kind} `ps -o rss= -o time= -p $G`"
kill -TERM $G; wait $G || echo "FAILED gusd"
cat {kind}.*.out
echo "LOG {kind}"; cat {kind}.log
echo "SUM {kind} `linkbot sum {kind} $S/lib/{name}`"
rm $S/lib/{name}
"""

# gusd dies while they work and is started again: nobody needs a new copy. The document
# has the name of the one that ONE has removed: it begins with epoch 2.
AGAIN = """
linkbot base {kind} 8 $S/lib/{name} || exit 1
test {kind} = records && rm -f $S/lib/.{name}.gj
gusd run -f -d $S > {kind}.log 2>&1 & G=$!
n=0; while ! grep -q serves {kind}.log && [ $n -lt 60 ]; do sleep 1; n=$((n+1)); done
mkdir -p {kind}8
( cd {kind}8; exec linkbot keep $S {name} {kind} 8 0 1 40 1 ) > {kind}.8.out 2>&1 & p=$!
sleep 9; kill -KILL $G; sleep 1
gusd run -f -d $S >> {kind}.log 2>&1 & G=$!
wait $p || echo "FAILED a linkbot"
kill -TERM $G; wait $G || echo "FAILED gusd"
echo "AGAIN {kind}"; cat {kind}.8.out {kind}.log
echo "SUM8 {kind} `linkbot sum {kind} $S/lib/{name}`"
echo "ENDED {kind}"
"""

# Two stores whose gusd has died on the host, after about 100 and 1,000 batches: how
# long it takes to load each document, and then once more after gusd has ended well.
LOAD = """
for s in old100 old1000; do
  for t in 1 2; do
    gusd run -f -d /mnt/run/$s > $s.log 2>&1 & G=$!
    n=0; while ! grep -q serves $s.log && [ $n -lt 60 ]; do sleep 1; n=$((n+1)); done
    for k in write:one.gw calc:book.gc records:set.grf; do
      linkbot keep /mnt/run/$s ${k#*:} ${k%%:*} 1 4 4 0 0 > l.out 2>&1 || { echo "FAILED a linkbot"; cat l.out; }
      echo "LOAD $s $t ${k%%:*} `grep BACK l.out`"
    done
    kill -TERM $G; wait $G || echo "FAILED gusd"
    cat $s.log
  done
done
"""


def old_store(build, secs, to):
    """Four people at each of three documents, and gusd is killed."""
    import signal, link, vpty
    vpty.shim(build)
    leg = link.Leg(build, "old%d" % secs)
    # The account that gusd has in the guest: a journal that somebody else has begun is
    # read from its beginning at every opening.
    leg.env.update(G2_LOGIN="root")
    try:
        for kind, name, _, _ in RUNS:
            leg.base(kind, 7, name)
            journal = os.path.join(leg.store, "lib", "." + name + ".gj")
            if os.path.exists(journal):
                os.remove(journal)      # gusd begins it, as for a document that is shared
        leg.start()
        for kind, name, _, _ in RUNS:
            leg.bot("keep", leg.store, name, kind, 7, 0, 3, 100000, 1)
        leg.server.pump(secs)
        leg.stop(signal.SIGKILL)
    finally:
        leg.close()
    shutil.copytree(leg.store, to, ignore=lambda d, names: [n for n in names if n in ("sock", "gusd.pid")])
    for _, name, _, _ in RUNS:
        # The lock says which process on which machine; as if that had ended.
        with open(os.path.join(to, "lib", "." + name + ".gj"), "r+b") as f:
            at = f.read(200).index(b"gus-lock")
            f.seek(at)
            f.write(bytes(104))


# What a batch costs: words of two people, first a few and then many, so that logins
# and first copies can be taken off.
FEW, MANY = 5, 105
WORDS = """
linkbot base write 9 $S/lib/words.gw || exit 1
gusd run -f -d $S > words.log 2>&1 & G=$!
n=0; while ! grep -q serves words.log && [ $n -lt 60 ]; do sleep 1; n=$((n+1)); done
echo "CPU `ps -o time= -p $G`"
for n in {few} {many}; do
  linkbot mark $S words.gw 0 $n 300 > w0.out 2>&1 & p0=$!
  linkbot mark $S words.gw 1 $n 300 > w1.out 2>&1 & p1=$!
  wait $p0 || echo "FAILED a linkbot"; wait $p1 || echo "FAILED a linkbot"
  echo "CPU `ps -o time= -p $G`"
  echo "KEPT `cat w0.out w1.out | grep -c KEPT`"
done
kill -TERM $G; wait $G || echo "FAILED gusd"
""".format(few=FEW, many=MANY)


def main(build, args):
    build = os.path.abspath(build)
    stage = os.path.join(build, "link", "guest")
    shutil.rmtree(stage, ignore_errors=True)
    for d in "bin", "run", "lib":
        os.makedirs(os.path.join(stage, d))
    for p in "gusd", "linkbot":
        shutil.copy(os.path.join(build, "cmmc", p), os.path.join(stage, "bin", p))
    text = ""
    for kind, name, bots, changes in RUNS:
        start, pids = "", ""
        for i, who in enumerate(bots):
            start += "mkdir -p %s%d; ( cd %s%d; exec linkbot free $S %s %s 7 %s %d ) > %s.%d.out 2>&1 & p%d=$!\n" % (
                kind, i, kind, i, name, kind, who, changes, kind, i, i)
            pids += " $p%d" % i
        text += ONE.format(kind=kind, name=name, start=start, pids=pids)
    for kind, name, _, _ in RUNS:
        text += AGAIN.format(kind=kind, name=name)
    old_store(build, 6, os.path.join(stage, "run", "old100"))
    old_store(build, 76, os.path.join(stage, "run", "old1000"))
    with open(os.path.join(stage, "run.sh"), "w") as f:
        f.write("PATH=/mnt/bin:$PATH; export PATH" + SCRIPT % (text + LOAD + WORDS))
    image = stage + ".fs"
    if not simrun.pack(stage, image, "24m"):
        return 1
    guest = simrun.start(image, ["-fpu", "68881"])
    if guest is None:
        return 1
    got = []
    try:
        rc = simrun.run(guest, "sh /mnt/run.sh", 1800, got.append)
    finally:
        simrun.stop(guest)
    out = b"".join(got).decode("utf-8", "replace").replace("\r", "")
    bad = rc != 0 or "FAILED" in out or "FAIL " in out
    for kind, _, bots, changes in RUNS:
        part = out.split("TOOK %s " % kind)[-1].split("SUM %s " % kind)
        end = re.findall(r"^END .*revision (\d+).*checksum (\w+)", part[0], re.M)
        took = re.match(r"\d+", part[0])
        saved = re.search(r"checksum (\w+)", part[-1].split("\n")[0]) if len(part) > 1 else None
        if len(end) != 2 or len(set(end)) != 1 or not saved or saved.group(1) != end[0][1]:
            bad = True
            print("FAIL %s on the CMMC-68" % kind)
            continue
        n = int(end[0][0])
        # Before the clients and after them: resident KB, processor time.
        size = re.findall(r"^SIZE %s +(\d+) +(\d+):([\d.]+)" % kind, out, re.M)
        cpu = [60 * int(m) + float(x) for _, m, x in size]
        print("PASS %s on the CMMC-68: %s s, %d batches; gusd %.2f s of the processor, %d,000 cycles a batch "
              "with logins and first copies; before the clients %.2f s; resident %s KB" %
              (kind, took.group(0), n, cpu[1] - cpu[0], (cpu[1] - cpu[0]) * MHZ * 1000 / n, cpu[0], size[1][0]))
    for kind, name, _, _ in RUNS:
        part = out.split("AGAIN %s\n" % kind)[-1].split("ENDED %s\n" % kind)[0]
        end = set(re.findall(r"^END \w+ .*checksum (\w+)", part, re.M))
        last = re.search(r"SUM8 .*checksum (\w+)", part)
        if len(end) != 1 or not last or {last.group(1)} != end or part.count(" known epoch 3 ") < 2 or "ASIDE" in part:
            bad = True
            print("FAIL %s, gusd killed and started again, on the CMMC-68" % kind)
        else:
            print("PASS %s, gusd killed and started again, on the CMMC-68: loaded in %s ms" %
                  (kind, ", ".join(re.findall(r"loaded in (\d+) ms", part))))
    for store in "old100", "old1000":
        for kind, name, _, _ in RUNS:
            part = out.split("LOAD %s 1 write" % store)[-1].split("LOAD %s 2 records" % store)
            was = re.findall(r"%s: loaded in (\d+) ms, others waited (\d+) ms at most, revision (\d+)" % re.escape(name), part[0] + part[-1][:3000])
            if len(was) < 2:
                bad = True
                print("FAIL loading %s of %s on the CMMC-68: %s" % (name, store, was))
            else:
                print("PASS %s after %s batches on the CMMC-68: loaded in %s ms, others waited %s ms; after a good end %s and %s ms" %
                      (kind, was[0][2], was[0][0], was[0][1], was[1][0], was[1][1]))
    cpu = [60 * int(m) + float(x) for m, x in re.findall(r"^CPU +(\d+):([\d.]+)", out, re.M)]
    if len(cpu) != 3 or re.findall(r"^KEPT +(\d+)", out, re.M) != [str(2 * FEW), str(2 * MANY)]:
        bad = True
        print("FAIL words on the CMMC-68")
    else:
        each = (cpu[2] - 2 * cpu[1] + cpu[0]) * MHZ * 1000 / (2 * (MANY - FEW))
        print("PASS words on the CMMC-68: a batch of one word with two people costs gusd %d,000 cycles, "
              "two logins with first copies %.2f s" % (each, cpu[1] - cpu[0] - 2 * FEW * each / MHZ / 1000))
    if bad or "-v" in args:
        print(out[-16000:])
    return 1 if bad else 0

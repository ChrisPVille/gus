"""g2power.py -- power failures between "Saved" and the finished file (DR-18),
target "power" of gate G2.

A save is on the disk when "Saved" shows: in the old file and the journal
together. The file itself is rewritten while the user pauses. For each kind of
document this cuts the power at several places of that window, and then, always
from a copy of the disk as the failure left it, tries what a user may do next.
On DOS (and the host) the place is exact, as g2shim.c stops the program at it. On
the CMMC-68 the cut is so many seconds after "Saved", and the disk tells what it hit;
the delays are halved until each place was hit or six more cuts did not hit it.
"""
import json, os, re, time

import g2data as D
from g2rig import Bad, Cmmc, Died, Dos, Gone, Host, Stuck, boxed, need
from g2week import message, tool, when

SAVED, TAIL = "Savedwords", "Tailwords"
IDLE = 60                       # seconds a user may have to wait for the file

PLACES = ("just after Saved", "in the middle of the rewrite", "between the end of the temporary file "
          "and the rename", "just after the rename")


def base_write():
    return ("%gus write 1\n" + "".join("@p %s\n" % D.paragraph(i) for i in range(1, 121))).encode()


def base_calc(build):
    rows = "".join(",".join("%d" % (r * 13 + c * 7) for c in range(8)) + "\n" for r in range(400))
    rc, out = tool([os.path.join(build, "host", "bin", "gus"), "calc", "--import", "csv", "--export", "gc"],
                   rows.encode())
    need(rc == 0, "the sheet cannot be made: " + out)
    return out.encode()


class Kind:
    def __init__(self, module, name, base, export):
        self.module, self.name, self.base, self.export = module, name, base, export

    def edit(self, s, text):
        """One change at the beginning, so that it shows when the file is opened."""
        if self.module == "write":
            s.key("Ctrl+Home")
            s.settle()
            s.type(text + " ")
        elif self.module == "calc":
            s.type(text)
            s.key("Enter")
        s.wait(text, changed)
        s.settle()

    def temp(self, dos):
        """The name of the file being written (docs/formats/gj.md)."""
        stem, ext = self.name.split(".")
        return "%s.%st" % (stem, ext[:2]) if dos else ".%s.gjt" % self.name


STATUS = r"(Saved|Read only|Saving|Not saved)$"


def changed(scr):
    return re.search(r"Changed$", scr.row(scr.rows - 1)) is not None


def saved(scr):
    """The message, which has the whole line, or the state after it."""
    return re.search(r"^ ?Saved |" + STATUS, scr.row(scr.rows - 1)) is not None


def complete(scr):
    m = re.search(STATUS, scr.row(scr.rows - 1))
    return m is not None and m.group(1) in ("Saved", "Read only")


class Power:
    def __init__(self, target, build, kind):
        self.target, self.build, self.kind = target, build, kind
        self.out = os.path.join(build, "gate2", "power", "%s-%s" % (target, kind.module))
        os.makedirs(self.out, exist_ok=True)
        self.m = {"host": Host, "dos": Dos, "cmmc": Cmmc}[target](build, os.path.join(self.out, "work"))
        self.m.size = "16m"
        self.lines = []
        self.last = None
        self.t = when(1)
        self.start = os.path.join(self.out, "start")

    def line(self, place, check, ok, text):
        """ok: True, False (a defect), None (a finding or not exercised)."""
        self.lines.append(dict(target=self.target, module=self.kind.module, place=place, check=check, ok=ok,
                               text=text))
        print("power %-4s %-5s %s %s | %s: %s" % (
            self.target, self.kind.module, {True: "ok  ", False: "FAIL", None: "note"}[ok], place, check,
            " ".join(text.split())[:300]), flush=True)

    # ---- the machine ----
    def look(self, state):
        """The files of a kept state."""
        self.m.load(state)
        return self.look_now()

    def look_now(self):
        if self.target == "cmmc":
            if self.m.sim is None:
                self.m.boot(self.t)
            self.m.halt()
        return self.m.files()

    def session(self, args=None):
        self.t += 60
        with open(os.path.join(self.out, "last.tty"), "wb"):
            pass
        s = self.m.login(self.t, [self.kind.module, self.kind.name] if args is None else args)
        self.last = s
        return s

    def opened(self, s, want=None):
        """Waits for the document, answers what GUS says about a recovery and
        returns that."""
        said = ""
        s.wait(lambda scr: self.kind.name in scr.row(1).lower() and re.search(
            STATUS + r"|Changed$", scr.row(scr.rows - 1)) or boxed(scr), secs=120, what="open")
        self.shown = s.line.clock()
        s.settle(1.0)
        while s.sees(boxed):
            said += message(s.screen) or " ".join(s.text().split())
            s.key("Enter")
            s.settle(1.0)
        if want:
            s.wait(want)
        return said

    def cut_after(self, delay=0.0, die=None, tail=None):
        """Opens, changes, saves; the power fails delay seconds after Saved, or
        at the place die. Keeps the disk and returns its name."""
        self.m.load(self.start)
        self.m.die = die
        s = self.session()
        try:
            self.opened(s)
            self.kind.edit(s, SAVED)
            s.key("Save")
            s.wait(saved, secs=60)
            if tail:
                self.kind.edit(s, tail)
            if die:
                try:
                    s.wait(lambda scr: False, secs=IDLE)
                except Stuck:
                    raise Bad("the program did not come to %s in %d s:\n%s" % (die, IDLE, s.screen))
                except Died:
                    pass
            elif delay:
                t0 = s.line.clock()
                while s.line.clock() - t0 < delay:
                    s.pump(s.line.step)
        finally:
            self.m.die = None
            if self.m.line:
                self.m.cut_power()
        name = os.path.join(self.out, "cut")
        self.m.save(name)
        return name

    # ---- once ----
    def prepare(self):
        """The document; the same saved in one piece by Save As; how long the
        rewrite takes."""
        k = self.kind
        self.old = k.base
        self.m.make({k.name: k.base})
        self.m.save(self.start)
        s = self.session()
        self.opened(s)
        k.edit(s, SAVED)
        s.key("Save")
        s.wait(saved, secs=60)
        staged = not complete(s.screen)
        t0 = s.line.clock()
        s.wait(complete, secs=120)
        self.took = s.line.clock() - t0
        s.settle(1.0)
        s.menu("f", "a")
        s.wait("Save As", "File name")
        s.settle()
        s.type("ref" + k.name[k.name.index("."):])
        s.key("Enter")
        s.wait(Gone("File name"), "ref.", secs=120)
        s.settle(2.0)
        s.key("Alt+x")
        try:
            s.wait(lambda scr: False, secs=60)
        except Died:
            pass
        self.m.leave()
        files = self.look_now()
        self.new = files[k.name]
        ref = files["ref" + k.name[k.name.index("."):]]
        strip = lambda d: re.sub(rb"(?m)^%rev.*\r?\n", b"", d)
        self.line("no failure", "file rewritten in slices equals one saved in one piece",
                  strip(ref) == strip(self.new) and SAVED.encode() in ref,
                  "%d bytes, %.1f s after Saved" % (len(ref), self.took) if strip(ref) == strip(self.new)
                  else "they differ: %d and %d bytes" % (len(self.new), len(ref)))
        self.m.make({k.name: ref})
        rc, self.exported = self.export()
        self.m.shut()
        need(rc == 0 and SAVED in self.exported, "the reference cannot be exported: " + self.exported[-300:])
        return staged

    def place(self, files):
        """Where the failure hit, as the disk tells."""
        doc, temp = files.get(self.kind.name), files.get(self.kind.temp(self.target == "dos"))
        if doc == self.new:
            return 3
        if doc is None and temp == self.new:
            return 2            # DOS renames the old file, then the new one
        need(doc == self.old_on_disk, "the document on the disk is neither the old nor the new one")
        if temp is None:
            return 0            # else it is there, though perhaps still empty
        return 2 if temp == self.new else 1

    def cuts(self):
        """Yields (place, state on the disk, how it was cut)."""
        k = self.kind
        self.old_on_disk = self.look(self.start)[k.name]
        if self.target != "cmmc":
            temp, done = k.temp(self.target == "dos"), k.name
            for i, die in enumerate((None, "write:%s:%d" % (temp, len(self.new) // 2), "rename:" + done,
                                     "renamed:" + done)):
                state = self.cut_after(die=die)
                files = self.look(state)
                got = self.place(files)
                need(got == i, "the cut at %s left a disk %s" % (die or "Saved", PLACES[got]))
                yield i, state, "exact" if die else "at once"
            return
        # The CMMC-68: by time, and what was hit is seen afterwards.
        hit = {}
        delays = [0.0] + [self.took * x for x in (0.5, 0.8, 1.0)]
        tried = {}
        for n in range(12):
            if not delays:
                lo = max([d for d, p in tried.items() if p <= 1] or [0])
                hi = min([d for d, p in tried.items() if p == 3] or [self.took * 1.5])
                if 2 in hit or n >= 10:
                    break
                delays.append((lo + hi) / 2)
            d = delays.pop(0)
            state = self.cut_after(d)
            p = self.place(self.look(state))
            tried[d] = p
            if p not in hit:
                hit[p] = True
                yield p, state, "%.2f s after Saved" % d
        for p in range(4):
            if p not in hit:
                self.line(PLACES[p], "cut", None, "not exercised: none of the cuts at %s s hit it" % ", ".join(
                    "%.2f" % d for d in sorted(tried)))

    # ---- what the user does next ----
    def guard(self, place, check, f, *args):
        try:
            f(place, *args)
        except (Bad, OSError, KeyError, ValueError) as e:
            self.line(place, check, False, "%s: %s" % (type(e).__name__, e))
        finally:
            self.m.shut()

    def fresh(self, data):
        """Whether contents are the saved ones; says it."""
        if data is None:
            return "no file"
        if data == self.new:
            return "current"

        def plain(d):                   # without the marks of blocks and revisions
            return [l for l in d.split(b"\n") if l[:1] != b"%"]
        if plain(data) == plain(self.new):
            return "current (only the marks of its blocks differ)"
        return "STALE, the old file" if data == self.old_on_disk else "neither old nor saved"

    def reopen(self, place, state):
        """1: the next opening. The document as saved, and the file by itself."""
        k = self.kind
        files_old = not place.startswith(PLACES[3])
        self.m.load(state)
        s = self.session()
        said = self.opened(s, SAVED)
        t0, took = self.shown, None
        if self.target == "cmmc":
            s.wait(complete, secs=IDLE)
            took = max(s.last_out - t0, 0)
            s.settle(1.0)
        else:
            while s.line.clock() - t0 < IDLE:
                if self.m.files().get(k.name) == self.new:
                    took = s.line.clock() - t0
                    break
                s.pump(0.05)
        status = s.screen.row(s.screen.rows - 1)[-12:].strip()
        self.m.cut_power()      # not by leaving, which would complete it
        again = os.path.join(self.out, "again")
        self.m.save(again)
        files = self.look(again)
        self.line(place, "1 the next opening shows what was saved", True, "the saved words are on the screen")
        if files_old:
            self.line(place, "1 GUS says what it recovered", bool(said), "it said: %s" % (said or "nothing"))
        got = self.fresh(files.get(k.name))
        self.line(place, "1 the file gets current by itself", got[:7] == "current",
                  "%s, %s; status %r" % (got, "after %.1f s of idling" % took if took is not None
                                         else "after %d s of idling" % IDLE, status))
        left = self.leftovers(files)
        self.line(place, "1 nothing is left over", not left, "files left: " + (" ".join(left) or "none"))
        self.m.load(again)
        rc, out = self.export()
        self.line(place, "1 batch export in a new session", rc == 0 and out == self.exported,
                  "status %d, %s" % (rc, self.compare(out)))

    def compare(self, out):
        """An export against that of the reference."""
        if out == self.exported:
            return "the same text as from the file saved in one piece"
        return "the saved words are there, but other text differs" if SAVED in out else "without what was saved"

    def export(self):
        self.t += 60
        return self.m.batch(self.t, [self.kind.module, "--export", self.kind.export, self.kind.name])

    def by_batch(self, place, state):
        self.m.load(state)
        rc, out = self.export()
        good = out == self.exported
        gone = "not found" in out     # says that the document does not exist
        self.line(place, "2 batch export before reopening", good or (rc != 0 and not gone),
                  "status %d, %s" % (rc, self.compare(out) if good or SAVED in out else
                                     "STALE contents without a warning" if rc == 0 else "refused: " + out[-200:]))

    def in_files(self, s):
        """The file manager with the document highlighted."""
        self.home(s)
        s.key("Alt+a")
        s.wait("File Manager", "7 Dir")
        s.settle()
        # A file without its name gets it when Desk has read the directory.
        t0 = s.line.clock()
        while self.kind.name not in s.text().lower() and s.line.clock() - t0 < 10:
            s.pump(0.05)
        s.settle()
        if not re.search(r"(?i)\b%s " % re.escape(self.kind.name), s.text()):
            return False
        s.type(self.kind.name[:4])
        s.settle()
        return True

    def home(self, s):
        s.wait("Recent documents", "Due soon", secs=120)
        s.settle(1.0)

    def missing(self, place, check, s):
        temp = self.kind.temp(self.target == "dos")
        self.line(place, check, False, "Desk shows no %s%s: to the user the document is gone until he opens it "
                  "by typing its name" % (self.kind.name, ", only " + temp.upper() if s.sees(temp) else ""))
        self.m.cut_power()

    def by_desk(self, place, state):
        self.m.load(state)
        s = self.session([])
        if not self.in_files(s):
            return self.missing(place, "2 copied with Desk before reopening", s)
        s.key("F5")
        s.wait("Copy %s to" % self.kind.name)
        s.settle()
        s.type("copied" + self.kind.name[4:])
        s.key("Enter")
        # The document is completed and written in silence: 4 s for a workbook.
        ask = "Copy %s to" % self.kind.name
        s.wait(lambda scr: not scr.shows(ask), secs=60)
        s.settle()              # until its button is gone, too
        s.wait(lambda scr: scr.shows("Copied: ") or boxed(scr) or scr.shows("Yes"), secs=60, error=True)
        s.settle(3.0)
        said = message(s.screen) if s.sees(boxed) or s.sees("Yes") else ""
        shown = s.text()
        self.m.cut_power()
        files = self.look_now() if self.target != "cmmc" else self.look_kept()
        copy = files.get("copied" + self.kind.name[4:])
        got = self.fresh(copy)
        ok = got[:7] == "current" or (copy is None and bool(said))
        self.line(place, "2 copied with Desk before reopening", ok, "the copy: %s%s" % (
            got, "; Desk said: " + said if said else "" if ok else "; no message\n" + shown))

    def leftovers(self, files):
        """Files of the replacement that nobody needs any more."""
        stem = self.kind.name.split(".")[0]
        return sorted(n for n in files if n.lower().startswith(stem) and re.search(r"\.g[wc][^jl]$", n.lower()) or
                      n.endswith(".gjt"))

    def look_kept(self):
        kept = os.path.join(self.out, "kept")
        self.m.save(kept)
        return self.look(kept)

    def by_viewer(self, place, state):
        self.m.load(state)
        s = self.session([])
        if not self.in_files(s):
            return self.missing(place, "2 looked at in the viewer before reopening", s)
        s.key("F3")
        s.wait(Gone("7 Dir"))
        s.settle(2.0)
        text = s.text()
        warned = re.search(r"not complete|still being|open it once|stopped before|as saved", text, re.I)
        good = SAVED in text
        self.line(place, "2 looked at in the viewer before reopening", good or bool(warned),
                  "the saved contents" if good else "a warning: " + warned.group(0) if warned
                  else "STALE contents without a warning; row 2: " + s.screen.row(4))

    def read_only(self, place, state):
        self.m.load(state)
        if self.target == "cmmc":
            self.line(place, "2 opened read-only before reopening", None,
                      "not exercised: the only user is root, who may write to every file")
            return
        path = [os.path.join(self.m.home, n) for n in os.listdir(self.m.home) if n.lower() == self.kind.name]
        if not path:
            self.line(place, "2 opened read-only before reopening", None, "not possible: there is no file")
            return
        os.chmod(path[0], 0o444)
        s = self.session()
        said = self.opened(s)
        good = s.sees(SAVED)
        ro = re.search(r"\bRO\b|read.only", s.text())
        self.line(place, "2 opened read-only before reopening", good, "%s%s%s" % (
            "the saved contents" if good else "STALE contents", ", marked as read-only" if ro else
            ", NOT marked as read-only", "; GUS said: " + said if said else ""))

    def not_opened(self, place, state):
        """3: GUS runs for a minute, the document stays closed."""
        self.m.load(state)
        s = self.session([])
        self.home(s)
        t0 = s.line.clock()
        while s.line.clock() - t0 < 60:
            s.pump(s.line.step)
        s.key("Alt+x")
        try:
            s.wait(lambda scr: False, secs=30)
        except Died:
            pass
        self.m.leave()
        got = self.fresh(self.look_now().get(self.kind.name))
        self.line(place, "3 GUS idles a minute and is left, the document not opened",
                  got[:7] == "current",
                  "there is still no file of this name" if got == "no file" else "the file is " + got)

    def tails(self):
        """4: typed after Saved, then the failure."""
        for delay in (0.0, 1.0, 5.0):
            place = "typed on after Saved, cut %.0f s later" % delay
            self.guard(place, "4 typed after the save", self.tail, delay)

    def tail(self, place, delay):
        k = self.kind
        state = self.cut_after(delay, tail=TAIL)
        files = self.look(state)
        got = self.fresh(files[k.name])
        self.line(place, "4 nothing typed later is in the file", TAIL.encode() not in files[k.name] and
                  got[0] != "n", "the file is " + got)
        self.m.load(state)
        s = self.session()
        said = self.opened(s, SAVED)
        kept = s.sees(TAIL)
        self.line(place, "4 the saved words are there, at most the tail is lost", True,
                  "the words typed later: %s; GUS said: %s" % ("restored" if kept else "lost", said or "nothing"))
        t0 = s.line.clock()
        while s.line.clock() - t0 < 40:         # slices run 30 s after the save at the latest
            s.pump(s.line.step)
        self.m.cut_power()
        files = self.look_kept()
        got = self.fresh(files[k.name])
        self.line(place, "4 after 40 s of idling the file is as saved, without the tail", got[:7] == "current",
                  "the file is " + got)

    def run(self):
        try:
            if not self.prepare():
                # Write and Calc both rewrite in slices. Seeing none is a fault of the save or
                # of its message, and nothing below would have been tried.
                self.line("-", "two-stage save", False, "%s showed no rewrite after Saved: "
                          "the cuts were not tried" % self.kind.module)
                return self.lines
        except (Bad, KeyError) as e:
            self.line("no failure", "preparation", False, "%s\n%s" % (e, s.screen if (s := self.last) else ""))
            return self.lines
        finally:
            self.m.shut()
        try:
            for p, state, how in self.cuts():
                place = "%s (%s)" % (PLACES[p], how)
                self.guard(place, "1 the next opening", self.reopen, state)
                if p == 3:
                    continue
                self.guard(place, "2 batch export", self.by_batch, state)
                self.guard(place, "2 copied with Desk", self.by_desk, state)
                self.guard(place, "2 looked at in the viewer", self.by_viewer, state)
                self.guard(place, "2 opened read-only", self.read_only, state)
                self.guard(place, "3 not opened", self.not_opened, state)
        except (Bad, KeyError) as e:
            self.line("cuts", "power failure", False, str(e))
        finally:
            self.m.shut()
        self.tails()
        return self.lines


def kinds(build):
    return [Kind("write", "case.gw", base_write(), "txt"),
            Kind("calc", "case.gc", base_calc(build), "csv")]


def run(build, targets=("cmmc", "dos"), only=None):
    failed = 0
    for t in targets:
        for k in kinds(build):
            if only and only != k.module:
                continue
            p = Power(t, build, k)
            lines = p.run()
            failed += sum(1 for x in lines if x["ok"] is False)
            with open(os.path.join(build, "gate2", "power", "%s-%s.json" % (t, k.module)), "w") as f:
                json.dump(lines, f, indent=1)
    return failed

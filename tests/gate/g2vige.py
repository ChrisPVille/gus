"""g2vige.py -- vignettes 11 to 13 of gate G2: two machines, history, and
looking after it all."""
import contextlib, types
from g2vig import *


# ---------------------------------------------------------------- another machine

@contextlib.contextmanager
def second(w, name, files=None, secs=0):
    """One more machine, with a user at it: this host, whatever the target is, so
    what goes from one to the other goes between two kinds of machines, too. It
    stays as it was left from one step to the next. Gives the user, who has a
    session; it ends when the block does."""
    h = w.state.get("other " + name)
    if h is None:
        out = os.path.join(w.out, name)
        m = Host(w.m.build, os.path.join(out, "work"))
        w.others.append(m)
        m.make(files or {})
        h = w.state["other " + name] = Vig(m, out, w.v)
        h.step_name, h.step_reqs = w.step_name, w.step_reqs
    h.begin(when(w.v.day) + secs)
    try:
        h.first()
        yield h
        h.end()
    except ERRORS as e:
        text = "on the machine %s: %s\n%s" % (name, e, h.s.screen if h.s else "")
        h.m.shut()
        h.s = None
        raise Bad(text)


def full(w, name):
    """The whole path of a file of the user's: dialogs begin where the last one was."""
    return {"host": w.m.home, "dos": "C:", "cmmc": "/mnt/home"}[w.m.name] + "/" + name


def own(w, name):
    """That of a document in the directory for documents."""
    return full(w, w.m.docs + name)


def files_in(w, path=None):
    """The file manager, in a directory."""
    s = w.s
    w.home()
    s.palette("desk.files", "File Manager")
    s.settle()
    if path:
        s.key("Ctrl+G")
        s.wait("Go to Directory")
        s.settle()
        s.type(path)
        s.key("Enter")
        s.wait(Gone("Go to Directory"))
        s.settle()


def on(w, name):
    """The highlight to a file, by its first letters."""
    w.s.settle(1.5)                     # else they go on with the last name typed
    w.s.type(name)
    w.s.settle()


def tag(w, *names):
    for n in names:
        on(w, n)
        w.s.key("Space")
        w.s.settle()


def summary(w):
    """The lines of the summary of a packet; leaves it."""
    d = w.dlg("DLG_SY_SUMMARY", secs=300)
    got = [r for r in d.shown("ID_SY_LIST") if r]
    d.ok()
    return got


def says(got, *want):
    for t in want:
        need(any(t.lower() in r.lower() for r in got), "%r is not in the summary: %r" % (t, got))


def packet(w, peer, name, *docs):
    """Changes for Another Machine: these documents of the directory shown. No
    peer: the name that stands there."""
    s = w.s
    tag(w, *docs)
    s.menu("f", "p", "c")
    s.wait("For which machine")
    s.settle()
    if peer:
        s.type(peer)
    s.key("Enter")
    w.file_dialog(name)
    return summary(w)


def merge(w, name):
    """Opens a packet as any document."""
    s = w.s
    w.home()
    s.key("Ctrl+O")
    w.file_dialog(name, "New documents go to:")
    s.key("Enter")
    return summary(w)


# ================================================================ 11

PEOPLE = """Last name,First name,Company,Phone,Street,City,Postcode,E-mail
Abbott,Alice,,555-1001,1 Mill Road,Ashford,12001,alice@club.example
Baker,Bruno,,555-1002,2 High Street,Camden,12002,bruno@club.example
Carter,Clara,,555-1003,3 Station Road,Ashford,12003,clara@club.example
Dixon,David,,555-1004,4 Church Lane,Dalton,12004,david@club.example
""".replace("\n", "\r\n").encode()
OFFER = b"# Offer for the pump\n\nThe pump is delivered in March.\n\nThe price holds until May.\n"
PRICES = b"Item,Price\r\nPump,1200\r\nPipe,35\r\nValve,80\r\n"


def manual():
    """A text larger than the memory of a PC: 1 MB."""
    return [D.paragraph(n, 8).encode() for n in range(1, 1601)]


def two_files(build, target):
    docs = "gusdata/" if target == "dos" else "gus/"
    got = settings(target, "print.driver=pdf")
    got[docs + "cards.grf"] = gus(build, ["cards", "--import", "csv", "cards.grf"], PEOPLE, keep="cards.grf")
    got[docs + "offer.gw"] = gus(build, ["write", "--import", "md", "--export", "gw"], OFFER)
    got[docs + "prices.gc"] = gus(build, ["calc", "--import", "csv", "--export", "gc"], PRICES)
    if target == "dos":
        got["manual.gw"] = gus(build, ["write", "--import", "md", "--export", "gw"], b"\n\n".join(manual()))
    else:
        got.update(MTOOLS, **{"floppy/read.me": b"from home\n"})
    return got


V11 = Vignette(11, "Two machines: the office and the laptop at home", two_files)


@V11.step("the office packs what the laptop needs", "SY-8 LT-10")
def _(w):
    files_in(w, own(w, "").rstrip("/"))
    says(packet(w, "home", "home.gsp", "cards.grf", "offer.gw", "prices.gc"),
         "cards.grf", "offer.gw is in the packet", "prices.gc is in the packet")


MTOOLS = {
    # The floppy is the directory $FLOPPY: neither the host nor NetBSD's image has mtools.
    "bin/mdir": b"""#!/bin/sh
cd "$FLOPPY" && for f in *; do [ -e "$f" ] && echo "a:/$f"; done
exit 0
""",
    "bin/mcopy": b"""#!/bin/sh
shift
for f; do to=$f; done
case $to in a:) to=$FLOPPY;; esac
for f; do case $f in a:/*) cp "$FLOPPY/${f#a:/}" "$to";; a:);; .);; *) [ "$f" = "$to" ] || cp "$f" "$to";; esac; done
"""}


def floppy_drive(w):
    """A machine with a floppy drive: A: of DOS is a directory outside of C:, on
    Unix the mtools are two scripts."""
    m = w.m
    if m.name == "dos":
        w.floppy = os.path.join(m.work, "floppy")
        os.makedirs(w.floppy, exist_ok=True)
        env = m.env
        m.env = lambda when: dict(env(when), EMU2_DRIVE_A=w.floppy)
    else:
        home = m.home if m.name == "host" else "/mnt/home"
        path = os.environ["PATH"] if m.name == "host" else "$PATH"
        m.envs.update(PATH="%s/bin:%s" % (home, path), FLOPPY=home + "/floppy")


def from_floppy(w, name):
    """Our side of the floppy. emu2 writes names in small letters."""
    for n in os.listdir(w.floppy):
        if n.lower() == name:
            with open(os.path.join(w.floppy, n), "rb") as f:
                return f.read()
    raise Bad("%s is not on the floppy, but %r" % (name, os.listdir(w.floppy)))


@V11.step("the packet on a floppy", "LT-10 DK-16")
def _(w):
    floppy_drive(w)
    w.later_on(300)
    s = w.s
    files_in(w, own(w, "").rstrip("/"))
    on(w, "home")
    if w.m.name == "dos":
        s.key("F5")
        s.wait("Copy home.gsp to")
        s.settle()
        s.type("A:\\")
        s.key("Enter")
        s.wait(Gone("Copy home.gsp to"))
        s.settle()
        w.packet = from_floppy(w, "home.gsp")
        return
    s.menu("f", "p", "f")
    d = w.dlg("DLG_PK_FLOPPY")
    s.wait("read.me")
    d.press("ID_PK_PUT", "home.gsp")
    d.line("ID_PK_LIST", "read.me")
    d.press("ID_PK_ONE", "Exported ")
    if d.up(s.screen):
        d.close()
    s.wait("read.me")

    def check(files):
        need(files["floppy/home.gsp"] == files["gus/home.gsp"], "the packet on the floppy is another one")
        need(files["gus/read.me"] == b"from home\n", "read.me did not come from the floppy")
    w.evening(check)


def telephone(w):
    """Term, connected with the other machine, whose file transfer is that of
    tools/rig/term.py: it sends far.offer and keeps what comes in far.taken."""
    s = w.s
    far = w.fars[0] if w.fars else w.far()

    def online(self, word):
        if word in ("send", "recv"):
            self.binary = True
            if word == "send":
                self.notes.append("sent %s" % self.send(*self.offer))
            else:
                self.taken = self.receive()
            self.binary = False
            self.put(b"\r\nready\r\n% ")
            return True
        return term.Far.online(self, word)
    far.online = types.MethodType(online, far)
    s.palette("term.open")
    d = w.dlg("DLG_TM_LIST")
    if not any("Laptop" in r for r in d.shown("ID_TM_LIST")):
        d.press("ID_TM_NEW", "Connection", "Flow control:")
        c = w.dlg("DLG_TM_CONN")
        c.fill("ID_TM_NAME", "Laptop")
        c.fill("ID_TM_LINE", far.name_of_line)
        c.mark("ID_TM_ISMODEM")
        c.fill("ID_TM_INIT", "ATZ")
        c.fill("ID_TM_PHONE", "555-1234")
        c.press("IDOK", Gone("Flow control:"), "Laptop")
    d.line("ID_TM_LIST", "Laptop")
    d.press("IDOK", d.down, "9600 8N1")
    w.bar("l", "d")
    s.wait("Welcome to the far side")
    s.settle()
    return far


def hang_up(w):
    """Ends the call and leaves Term."""
    s = w.s
    s.type("bye")
    s.key("Enter")
    s.wait("NO CARRIER")
    s.settle()
    w.bar("f", "d")
    s.wait("Not connected")
    w.bar("f", "l")
    s.wait(Gone("Not connected"))
    s.settle()


def sent(w, name):
    """A file that goes to the other machine by telephone, as it arrives there."""
    s = w.s
    far = telephone(w)
    s.type("recv")
    s.key("Enter")
    s.wait("% recv")
    s.settle()
    w.bar("f", "s")
    w.file_dialog(own(w, name), "YMODEM")
    d = w.dlg("DLG_TM_XFER")
    d.radio("ID_TM_Y")
    d.press("IDOK", d.down, secs=20)
    s.wait("ready", secs=300)
    s.settle()
    hang_up(w)
    need(far.taken[0] == name, "the name that came is %r" % far.taken[0])
    return far.taken[1]


@V11.step("the packet by telephone, with YMODEM", "LT-11 DK-16")
def _(w):
    if w.m.name == "dos":
        raise Skip("emu2 knows no serial port")
    w.packet = sent(w, "home.gsp")


def contact(w, name, phone):
    """Another number for a contact."""
    s = w.s
    s.palette("cards.open", "Last name")
    s.palette("cards.find")
    s.wait("Argument:")
    s.type(name)
    s.key("Enter")
    s.wait("1 of")
    s.settle()
    s.key("Enter")
    s.wait("Job title")
    s.settle()
    w.tab(4)
    s.type(phone)
    s.wait(phone)
    s.settle()
    s.key("Enter")
    s.wait(Gone("Job title"), phone)
    s.settle()
    s.palette("cards.all")


def price(w, a, text):
    w.open(own(w, "prices.gc"), "READY")
    cell(w, a)
    entry(w, text)
    w.save(what="prices.gc")


def add_line(w, name, text):
    """A paragraph more at the end of a text."""
    s = w.s
    w.open(own(w, name))
    s.key("Ctrl+End")
    s.settle()
    s.key("Enter")
    s.type(text)
    s.wait(text[-12:])
    w.save(what=name)


@V11.step("at home it is merged, changed, and packed again", "SY-8 LT-10")
def _(w):
    with second(w, "laptop", {"home.gsp": w.packet, **settings("host")}) as h:
        got = merge(h, full(h, "home.gsp"))
        says(got, "cards.grf: 4 records added", "offer.gw is new", "prices.gc is new")
        contact(h, "Abbott", "555-2001")
        contact(h, "Baker", "555-2002")
        h.s.palette("cards.add", "Job title")
        h.s.settle()
        h.s.type("Evans")
        h.s.key("Enter")
        h.s.wait(Gone("Job title"), "Evans")
        h.s.key("Save")
        h.s.wait(saved)
        price(h, "B3", "36")
        add_line(h, "offer.gw", "We order two pumps.")
        files_in(h, own(h, "").rstrip("/"))
        # The name of the office is that in its packet.
        says(packet(h, None, "back.gsp", "cards.grf", "offer.gw", "prices.gc"), "cards.grf", "offer.gw", "prices.gc")
    w.packet = h.m.files()["gus/back.gsp"]


@V11.step("the office changes things, too", "")
def _(w):
    contact(w, "Baker", "555-3002")
    contact(w, "Carter", "555-3003")
    w.s.key("Save")
    w.s.wait(saved)
    price(w, "B3", "37")


def comes(w, name):
    """The packet arrives: by telephone, or on DOS by floppy."""
    s = w.s
    if w.m.name == "dos":
        with open(os.path.join(w.floppy, name.upper()), "wb") as f:
            f.write(w.packet)
        return "A:/" + name
    far = telephone(w)
    far.offer = name, w.packet
    s.type("send")
    s.key("Enter")
    s.wait("% send")
    s.settle()
    w.bar("f", "r")
    d = w.dlg("DLG_TM_XFER")
    d.radio("ID_TM_Y")
    d.press("IDOK", "1 received", secs=300)
    s.settle()
    w.ok()
    hang_up(w)
    need(far.notes[-1] == "sent all" or "sent all" in far.notes, "not all was sent: %r" % far.notes)
    return own(w, name)


@V11.step("the packet from home is merged at the office", "SY-8 LT-10")
def _(w):
    s, path = w.s, comes(w, "back.gsp")
    says(merge(w, path), "cards.grf is open", "prices.gc is open", "offer.gw was replaced")
    s.palette("cards.open", "Last name")
    s.key("Ctrl+F4")
    s.wait(Gone("Last name"))
    w.open(own(w, "prices.gc"), "READY")
    s.key("Ctrl+F4")
    s.wait(Gone("READY"))
    s.settle()
    got = merge(w, path)
    says(got, "cards.grf: 1 record added", "cards.grf: 1 record changed", "cards-1.grf: 1 record that was changed on both",
         "offer.gw: this packet was merged before", "their version is prices-1.gc")

    def check(files):
        docs = w.m.docs
        got = {r["name"]: r.get("phone", "") for r in grf_read(files[docs + "cards.grf"])}
        need(got == {"Abbott": "555-2001", "Baker": "555-3002", "Carter": "555-3003", "Dixon": "555-1004", "Evans": ""},
             "the address book has %r" % got)
        theirs = [(r["name"], r.get("phone", "")) for r in grf_read(files[docs + "cards-1.grf"])]
        need(theirs == [("Baker", "555-2002")], "their version of the contact is %r" % theirs)
        need(b"We order two pumps." in files[docs + "offer.gw"], "the text is not that of the laptop")
        need(any(n.startswith(docs + "trash/offer") and b"two pumps" not in files[n] for n in files),
             "the old text is not in the trash")
        for name, want in (("prices.gc", "37"), ("prices-1.gc", "36")):
            need(want in "%r" % gc_read(w, files[docs + name]), "%s is not with %s" % (name, want))
    w.evening(check)


@V11.step("the last packet makes both the same", "SY-8 LT-10")
def _(w):
    s = w.s
    files_in(w, own(w, "").rstrip("/"))
    packet(w, "home", "last.gsp", "cards.grf", "offer.gw", "prices.gc")
    if w.m.name == "dos":
        files_in(w, own(w, "").rstrip("/"))
        on(w, "last")
        s.key("F5")
        s.wait("Copy last.gsp to")
        s.settle()
        s.type("A:\\")
        s.key("Enter")
        s.wait(Gone("Copy last.gsp to"))
        s.settle()
        data = from_floppy(w, "last.gsp")
    else:
        data = sent(w, "last.gsp")
    with second(w, "laptop", secs=7200) as h:
        with open(full(h, "last.gsp"), "wb") as f:
            f.write(data)
        got = merge(h, full(h, "last.gsp"))
        says(got, "cards.grf: 2 records changed", "offer.gw: nothing new", "prices.gc was replaced")
    w.laptop = h.m.files()

    def check(files):
        a, b = ({r["name"]: r.get("phone", "") for r in grf_read(x)} for x in (files[w.m.docs + "cards.grf"], w.laptop["gus/cards.grf"]))
        need(a == b and len(a) == 5, "the address books differ: %r, %r" % (a, b))
        for n in ("offer.gw", "prices.gc"):
            need(files[w.m.docs + n].replace(b"\r", b"") == w.laptop["gus/" + n], "%s is not the same" % n)
    w.evening(check)


@V11.step("the old packets go into an archive", "DK-16", full="archives")
def _(w):
    s = w.s
    arch = "packets.tgz" if w.m.name == "host" else "packets.tar"       # the image has no gzip
    files_in(w, own(w, "").rstrip("/"))
    tag(w, "back.gsp", "home.gsp", "last.gsp", "trash")
    s.menu("f", "p", "p")
    s.wait("Name (.tar, or .tgz to compress):")
    s.settle()
    s.type(arch)
    s.key("Enter")
    s.wait("Exported " + arch, secs=120, what="archive")
    s.settle()
    on(w, arch)
    s.key("Enter")
    d = w.dlg("DLG_PK_ARCHIVE", secs=120)
    need(any("trash/" in r for r in d.shown("ID_PK_LIST")), "the directory is not in the archive:\n%s" % s.screen)
    d.line("ID_PK_LIST", "last.gsp")
    d.press("ID_PK_ONE", "is there already. Nothing was written.", secs=120)
    s.settle()
    s.key("Enter")
    s.wait(Gone("is there already"))
    s.settle()
    d.fill("ID_PK_DEST", full(w, "floppy"))
    d.press("ID_PK_ONE", "Exported ", secs=120)
    if d.up(s.screen):
        d.close()

    def check(files):
        need(files["floppy/last.gsp"] == files["gus/last.gsp"], "what was extracted is not what was packed")
        rc, names = with_file(files["gus/" + arch], ".tgz", lambda n: tool(["tar", "-tf", n]))
        need(rc == 0 and {"home.gsp", "back.gsp", "last.gsp"} <= {os.path.basename(x) for x in names.split()} and
             "trash/" in names, "tar finds: %s" % names)
        need(files["floppy/home.gsp"] == files["gus/home.gsp"], "a file on the floppy was changed")
    w.evening(check)


@V11.step("a text of 1 MB, larger than the memory", "LT-9")
def _(w):
    if w.m.name != "dos":
        raise Skip("only DOS swaps documents to a file; Unix does that for all programs")
    s = w.s
    w.open(full(w, "manual.gw"), "Point 1.")
    add = "This is the end of a long book."
    s.key("Ctrl+End")
    s.wait("Par 1600", secs=120)
    s.settle()
    s.key("Enter")
    s.type(add)
    s.wait(add)
    w.find("Point 800.")
    s.wait("Point 800.", secs=120)
    s.key("Bksp")
    s.type("Chapter 800.")
    s.wait("Chapter 800.")
    w.save(what="manual.gw")
    s.key("Ctrl+Home")
    s.wait("Point 1.")
    s.settle()
    with open(w.m.trace + "-dos.0.log", "rb") as f:
        log = f.read()
    need(b"GUSSWAP" in log.upper(), "it all had room: there was no swap file")

    def check(files):
        want = [x.decode() for x in manual()] + [add]
        want[799] = want[799].replace("Point 800.", "Chapter 800.")
        differ([t for _, t in gw_read(files["manual.gw"])], want, "paragraphs")
        need(not [n for n in files if "gusswap" in n], "the swap file was left")
    w.evening(check)


# ================================================================ 12

RULES = ("The club meets every first Monday.", "Each member has one vote.", "The dues are ten euros a year.",
         "Guests are welcome at all meetings.")
V12 = Vignette(12, "The club rules and their history", lambda build, target: settings(target))


def versions(w):
    w.s.menu("f", "d", "v")
    return w.dlg("DLG_WR_VERSIONS")


def someone(w, name, secs):
    """Another person sits down: changes are signed with the name in the settings."""
    w.later_on(secs)
    w.other, w.who = getattr(w, "who", ""), name
    w.s.palette("desk.settings")
    d = w.dlg("DLG_SETTINGS")
    d.fill("ID_SET_NAME", name)
    d.press("IDOK")


@V12.step("written and saved four times; the draft gets a name", "WR-12")
def _(w):
    someone(w, "ann", 60)
    s = w.s
    w.new("Write", "INS")
    for i, text in enumerate(RULES):
        if i:
            s.key("Ctrl+End")
            s.key("Enter")
        s.type(text)
        s.wait(text[-14:])
        w.save("rules.gw" if i == 0 else None, "rules.gw")
    d = versions(w)
    need(len([r for r in d.shown("ID_WR_V_LIST") if r]) == 4, "not four versions:\n%s" % s.screen)
    d.press("ID_WR_V_SAVE", "Comment:")
    s.type("First draft")
    s.key("Enter")
    s.wait(d.down, Gone("Comment:"))
    s.settle()
    d = versions(w)
    s.wait("First draft")
    need(all(w.who in r for r in d.shown("ID_WR_V_LIST") if r), "it was not %s:\n%s" % (w.who, s.screen))
    d.close()


@V12.step("the next day somebody else changes a rule and adds one", "")
def _(w):
    someone(w, "bruno", 86400)
    s = w.s
    w.open("rules.gw")
    w.find("ten")
    s.type("twelve")
    s.wait("twelve euros")
    s.key("Ctrl+End")
    s.key("Enter")
    s.type("Dogs stay outside.")
    s.wait("stay outside.")
    w.save(what="rules.gw")


@V12.step("what has changed since the draft, and who did it", "WR-12 SY-6")
def _(w):
    someone(w, "ann", 2 * 86400)
    s = w.s
    w.open("rules.gw")
    d = versions(w)
    d.line("ID_WR_V_LIST", "First draft")
    d.press("ID_WR_V_COMPARE", d.down, "rules.gw since 2027-01-04")
    s.key("Ctrl+Home")
    s.settle()
    for change in ('Delete "ten"', "Dogs"):
        s.palette("note.next")
        try:                    # it comes once the keys have paused
            s.wait(lambda scr: change in scr.row(scr.rows - 1), secs=20, what=False)
        except Stuck:
            pass
        row = s.screen.row(s.screen.rows - 1)
        need(change in row and w.other in row and "2027-01-05" in row, "it does not say %s, who and when: %s" % (change, row))
    s.key("Ctrl+F4")
    s.wait(w.titled("rules.gw"), Gone("since 2027"))
    s.settle()


@V12.step("the draft is looked at, restored, and that undone", "WR-12 SY-6")
def _(w):
    s = w.s
    if not w.titled("rules.gw")(s.screen):
        w.open("rules.gw")
    d = versions(w)
    d.line("ID_WR_V_LIST", "First draft")
    d.press("IDOK", d.down, "rules.gw of 2027-01-04", "ten euros", Gone("Dogs"))
    s.menu("f", "a")
    w.file_dialog("draft.gw", w.titled("draft.gw"))
    s.key("Ctrl+F4")
    s.wait("twelve euros", Gone("rules.gw of 2027"))
    s.settle()
    d = versions(w)
    d.line("ID_WR_V_LIST", "First draft")
    d.press("ID_WR_V_RESTORE", d.down, "Restored: the version of", "ten euros", Gone("Dogs"))
    s.key("Ctrl+Z")
    s.wait("twelve euros", "Dogs stay outside.")
    s.settle()

    def check(files):
        got = [t for _, t in gw_read(files["rules.gw"])]
        need("Dogs stay outside." in got and "The dues are twelve euros a year." in got, "the rules are %r" % got)
    w.evening(check)


@V12.step("the versions side by side in Desk, and two files", "DK-11", full="comparing in Desk")
def _(w):
    s = w.s

    def differences(left):
        s.wait("2 differences", secs=120)
        s.settle()
        y = s.screen.find("ten euros")
        need(re.search(r"ten euros a year. +\* The dues are twelve euros", s.screen.row(y)) and
             re.search(r"^ *> Dogs stay outside", s.screen.row(y + 2).strip("|")) and
             left in s.screen.row(2), "the two are not side by side:\n%s" % s.screen)
        s.key("n", "n")
        need(s.screen.y == y + 2, "N does not go to the second difference:\n%s" % s.screen)
        s.key("d")
        s.wait(Gone("Guests are welcome"))
        s.settle()
        s.key("q")
        s.wait("File Manager")
        s.settle()
    files_in(w, full(w, "").rstrip("/"))
    on(w, "rules.gw")
    s.menu("t", "v")
    d = w.dlg("DLG_DC_VERSIONS")
    d.line("ID_DC_LIST", "First draft")
    d.press("IDOK", d.down)
    differences("2027-01-04")
    tag(w, "draft.gw", "rules.gw")
    s.menu("t", "e")
    differences("draft.gw")


@V12.step("who did what in these days", "DK-15", full="the activity view")
def _(w):
    s = w.s
    w.home()
    s.menu("v", "a")
    s.wait("Activity", "1 changed document below", Gone("Reading"), secs=120)
    s.settle()
    row = next((r for r in s.text().split("\n") if "2027-01-05" in r), "")
    need(w.other in row and "rules.gw" in row and "saved 1 time" in row and "times" not in row, "the day of %s is not there:\n%s" % (w.other, s.screen))
    while "2027-01-05" not in s.screen.row(s.screen.y):
        y = s.screen.y
        s.key("Down")
        s.settle()
        need(s.screen.y != y, "the line cannot be reached:\n%s" % s.screen)
    s.key("Enter")
    s.wait("The last changes first", "First draft")
    s.settle()
    s.key("Enter")
    s.wait(w.titled("rules.gw"), "twelve euros")
    w.home()


@V12.step("old versions are thinned out", "SY-19")
def _(w):
    s = w.s
    s.palette("desk.keep")
    d = w.dlg("DLG_KEEP")
    d.fill("ID_DK_HOURLY", "1")
    d.fill("ID_DK_DAILY", "3")
    d.fill("ID_DK_KB", "2")
    d.press("IDOK")
    for day in (4, 5, 12):
        w.later_on(day * 86400)
        s = w.s
        w.open("rules.gw")
        # The user reads for a while: the history is made smaller in such a pause.
        s.settle(30 if w.m.name == "cmmc" else 2)
        for n in (1, 2, 3):
            s.key("Ctrl+End")
            s.key("Enter")
            s.type("Note %d of day %d." % (n, day))
            s.wait("of day %d." % day)
            w.save(what="rules.gw")
    d = versions(w)
    rows = [r for r in d.shown("ID_WR_V_LIST") if r]
    count = {day: sum(day in r for r in rows) for day in ("2027-01-08", "2027-01-09", "2027-01-16")}
    # The first of the day; of the last session before the newest, too; today's all.
    need(count == {"2027-01-08": 1, "2027-01-09": 2, "2027-01-16": 3}, "%r stay:\n%s" % (count, s.screen))
    need(sum("2027-01-04" in r for r in rows) == 2 and any("First draft" in r for r in rows) and
         any("2027-01-05" in r for r in rows), "of the first days other versions stay:\n%s" % s.screen)
    need(d.shown("ID_WR_V_LIMIT").strip("[]_ ") == "2", "the limit of the settings is not shown:\n%s" % s.screen)
    d.line("ID_WR_V_LIST", "2027-01-08")
    d.press("IDOK", d.down, "rules.gw of 2027-01-08", "Note 1 of day 4.", Gone("Note 2 of day 4"))
    s.key("Ctrl+F4")
    s.wait("Note 3 of day 12.")
    s.settle()
    d = versions(w)
    d.line("ID_WR_V_LIST", "First draft")
    d.press("IDOK", d.down, "rules.gw of 2027-01-04", "ten euros", Gone("Note 1"), Gone("Dogs"))
    s.key("Ctrl+F4")
    s.wait("Note 3 of day 12.")
    s.settle()


# ================================================================ 13

MONTHS = ("January February March April May June July August September October November December").split()
SUMS = b"Item,Amount\r\nHall,120\r\nCoffee,35\r\nStamps,14\r\n"


def club(build, target):
    """The computer of the club: a letter for each month, sums, addresses."""
    docs = "GUSDATA/" if target == "dos" else "gus/"
    got = settings(target)
    for i, m in enumerate(MONTHS):
        got["%sletter%02d.gw" % (docs, i + 1)] = (
            "%%gus write 1\n@p Dear members,\n@p this is the letter for %s.\n@p %s\n" % (m, D.paragraph(i + 1, 3))).encode()
    got[docs + "sums.gc"] = gus(build, ["calc", "--import", "csv", "--export", "gc"], SUMS)
    got[docs + "cards.grf"] = gus(build, ["cards", "--import", "csv", "cards.grf"], PEOPLE, keep="cards.grf")
    return got


V13 = Vignette(13, "The administrator of the club's computer", club)


def search(w, word):
    """Find in Files; leaves the list of what was found on the screen."""
    s = w.s
    w.home()
    s.key("Alt+\\")
    s.wait("Find in Files", "Changed:")
    s.settle()
    s.type(word)
    s.key("Enter")
    s.wait("Found: ", lambda scr: re.search(r" files? read", screen_text(scr)), Gone("Searching"), secs=300, what="find in files")
    s.settle(1.0)


def clock(w):
    """The time now. On this host g2shim.c shifts the times of the files by as much as
    the clock, and the index compares them: all sessions need the same shift."""
    if w.m.name != "host":
        w.state["night"] = w.state.get("night", w.t0) + 3600
        return w.state["night"]
    while time.time() % 1 > 0.5:
        time.sleep(0.05)
    return when(w.v.day) + int(time.time()) - w.state.setdefault("shift", int(time.time()))


def job(w, *args):
    """What cron runs in the night: gus without a screen. The user has gone home."""
    if w.s:
        w.end()
    return w.m.batch(clock(w), list(args))


def back(w):
    if not w.s:
        w.begin(clock(w))
        w.first()


def shell(w, cmd):
    """The administrator at the shell, in the home directory; nobody uses GUS."""
    if w.m.name == "cmmc":
        return w.m.sh("cd /mnt/home; %s; cd /" % cmd)
    r = subprocess.run(["sh", "-c", cmd], cwd=w.m.home, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    need(r.returncode == 0, "%s: %s" % (cmd, r.stdout))
    return r.stdout.decode()


def found(w, count, read, spared, name=""):
    head = "%d found, %d file%s read" % (count, read, "s" * (read != 1)) + (", %d left out by the index" % spared if spared else "")
    need(w.s.sees(head, *([name] if name else [])), "not %r with %s:\n%s" % (head, name, w.s.screen))


@V13.step("an index for Find in Files", "DK-17", full="the search index")
def _(w):
    # The letters are a day old.
    if w.m.name == "host":
        for root, _, names in os.walk(w.m.home):
            for n in names:
                os.utime(os.path.join(root, n), (time.time() - 86400,) * 2)
    w.end()
    w.state["shift"] = int(time.time())
    back(w)
    s = w.s
    search(w, "February")
    found(w, 1, 14, 0, "letter02.gw")
    w.home()
    s.menu("t", "x")
    s.wait("There is no index yet", "Bring it up to date now?")
    s.settle()
    s.key("Enter")
    s.wait("14 files, 14 of them read", secs=120, what="search index")
    s.settle()
    s.key("Enter")
    s.wait(Gone("of them read"))
    search(w, "February")
    found(w, 1, 1, 13, "letter02.gw")
    s.key("Enter")
    s.wait(w.titled("letter02.gw"), "letter for February")
    s.settle()
    s.key("Ctrl+F4")
    s.settle()


@V13.step("changed letters are found, and the index is renewed in the night", "DK-17", full="the search index")
def _(w):
    s = w.s
    w.open(own(w, "letter07.gw"))
    s.key("Ctrl+End")
    s.type("The heron is back at the pond.")
    s.wait("at the pond.")
    w.save(what="letter07.gw")
    search(w, "heron")
    found(w, 1, 1, 13, "letter07.gw")
    w.end()
    shell(w, "sleep 5")                 # what is newer than 3 seconds is always read
    rc, out = job(w, "index", "--quiet")
    need(rc == 0 and not out.strip(), "gus index --quiet: %r, %r" % (rc, out))
    back(w)
    w.home()
    w.s.menu("t", "x")
    w.s.wait("The index is of 2027-01-04", "has 14 files", "Bring it up to date now?")
    w.esc()
    search(w, "heron")
    found(w, 1, 1, 13, "letter07.gw")
    search(w, "walrus")
    found(w, 0, 0, 14)


@V13.step("what is used most is counted, unless the user does not want it", "AD-8", full="usage statistics")
def _(w):
    s = w.s
    w.home()
    s.menu("t", "u")
    d = w.dlg("DLG_AD_STATS")
    need(d.shown("ID_AD_ON").startswith("[X]"), "it is not on by itself:\n%s" % s.screen)
    d.press("ID_AD_RESET", "Forget everything")
    s.key("y")
    s.wait("1 session", Gone("Forget everything"))
    d.press("IDOK")                     # Enter is for Reset, which has the focus
    for n in ("letter03.gw", "letter04.gw"):
        w.open(own(w, n))
        s.key("Ctrl+F4")
        s.settle()
    w.open(own(w, "sums.gc"), "Coffee")
    s.key("Ctrl+F4")
    rc, out = job(w, "admin", "stats")
    need(rc == 0 and re.search(r"Since 2027-01-04: 1 session,", out) and re.search(r"write +below 4 KB +2 ", out) and
         re.search(r"calc +below 4 KB +1 ", out) and re.search(r" 3  file\.open", out), "gus admin stats: %d\n%s" % (rc, out))
    back(w)
    s = w.s
    s.menu("t", "u")
    d = w.dlg("DLG_AD_STATS")
    need(any("Since 2027-01-04" in r for r in d.shown("ID_AD_LIST")), "the dialog does not show them:\n%s" % s.screen)
    d.mark("ID_AD_ON", False)
    d.ok()
    # From now on nothing is counted, in this session and in the next one.
    w.open(own(w, "letter05.gw"))
    s.key("Ctrl+F4")
    rc, off = job(w, "admin", "stats")
    need(rc == 0 and re.search(r"Since 2027-01-04: 2 sessions,", off) and re.search(r"write +below 4 KB +2 ", off) and
         re.search(r" 3  file\.open", off), "after it was turned off: %d\n%s" % (rc, off))
    back(w)
    s = w.s
    w.open(own(w, "letter05.gw"))
    s.key("Ctrl+F4")
    w.home()
    s.menu("t", "u")
    d = w.dlg("DLG_AD_STATS")
    need(d.shown("ID_AD_ON").startswith("[ ]"), "it is on again:\n%s" % s.screen)
    d.close()
    rc, out = job(w, "admin", "stats")
    need(rc == 0 and out == off, "something was written while it is off: %d\n%s\nbefore:\n%s" % (rc, out, off))
    back(w)

    def check(files):
        got = files[".gus/stats.txt"]
        need(b"letter" not in got and b"sums" not in got, "the statistics have names of documents: %r" % got)
        w.stats = got
    w.evening(check)


@V13.step("a look at the health of the files, in the night", "AD-7 AD-3", full="gus admin check and gus journal")
def _(w):
    s = w.s
    w.open(own(w, "sums.gc"), "Coffee")
    cell(w, "B3")
    entry(w, "42")
    w.save(what="sums.gc")
    w.new("Write", "INS")
    s.type("To be thrown away")
    w.save(own(w, "old.gw"), "old.gw")
    rc, out = job(w, "admin", "check")
    need(rc == 0 and not out.strip(), "all is well, but gus admin check says %d %r" % (rc, out))
    # The disk had a bad day; somebody removed a file by hand.
    shell(w, "cd gus; printf 'xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx' >> .sums.gc.gj; rm old.gw; printf 'no packet' > bad.gsp")
    rc, out = job(w, "journal", own(w, ""))
    need(rc == 1 and "sums.gc" in out and "DAMAGED at the end" in out, "gus journal: %d %r" % (rc, out))
    rc, out = job(w, "admin", "check")
    for name, what in (("sums.gc", "damaged journal: the end cannot be read"), ("old.gw", "journal without its document"),
                       ("bad.gsp", "damaged packet")):
        need(any(name in r and what in r for r in out.split("\n")), "%s is not found (%s):\n%s" % (name, what, out))
    need(rc == 1, "gus admin check ends with %d" % rc)
    rc, out = job(w, "admin", "check", "--repair")
    need(rc == 1 and out.count("  repaired") == 2 and "3 things found, 2 repaired" in out, "the repair: %d\n%s" % (rc, out))
    shell(w, "rm gus/bad.gsp")
    rc, out = job(w, "admin", "check")
    need(rc == 0 and not out.strip(), "after the repair gus admin check says %d %r" % (rc, out))
    back(w)
    s = w.s
    w.open(own(w, "sums.gc"), "Coffee", "42")
    s.menu("f", "d", "v")
    d = w.dlg("DLG_CA_VERSIONS")
    need(len([r for r in d.shown("ID_CA_H_LIST") if r]) == 2, "the version is lost:\n%s" % s.screen)
    d.close()
    s.key("Ctrl+F4")
    s.settle()

    def check(files):
        need(any(n.startswith("gus/trash/") and "old" in n for n in files), "the journal is not in the trash: %r" % sorted(files))
    w.evening(check)


@V13.step("a backup, a disaster, and all is back with its history", "", full="archives")
def _(w):
    s = w.s
    files_in(w, full(w, "").rstrip("/"))
    on(w, "gus")
    s.menu("f", "p", "p")
    s.wait("Name (.tar, or .tgz to compress):")
    s.settle()
    s.type("backup.tar")
    s.key("Enter")
    s.wait("Exported backup.tar", secs=300, what="backup")
    w.end()
    lost = shell(w, "cat gus/letter07.gw gus/.sums.gc.gj | cksum")
    shell(w, "rm -r gus; mkdir gus")
    back(w)
    s = w.s
    files_in(w, full(w, "").rstrip("/"))
    on(w, "backup.tar")
    s.key("Enter")
    d = w.dlg("DLG_PK_ARCHIVE", secs=120)
    d.fill("ID_PK_DEST", full(w, "").rstrip("/"))
    d.press("ID_PK_ALL", "Exported ", secs=300)
    if d.up(s.screen):
        d.close()
    w.end()
    got = shell(w, "cat gus/letter07.gw gus/.sums.gc.gj | cksum")
    need(got == lost, "the files are not the same: %r, %r" % (got, lost))
    back(w)
    s = w.s
    w.open(own(w, "sums.gc"), "Coffee", "42")
    s.menu("f", "d", "v")
    d = w.dlg("DLG_CA_VERSIONS")
    need(len([r for r in d.shown("ID_CA_H_LIST") if r]) == 2, "the versions are lost:\n%s" % s.screen)
    d.close()
    s.key("Ctrl+F4")


@V13.step("the sums and a note as PDF", "LT-15")
def _(w):
    s = w.s
    w.open(own(w, "sums.gc"), "Coffee")
    s.menu("f", "e")
    w.file_dialog(own(w, "sums.pdf"), "sums.pdf")
    s.key("Ctrl+F4")
    s.settle()
    # The note as a document of Write, and that as PDF.
    s.palette("notes.open")
    s.settle(1.0)
    s.palette("notes.new")
    s.wait("Cancel")
    s.settle()
    s.type("Keys of the hall")
    s.key("Enter")
    s.wait(Gone("Cancel >"), "KEYS OF THE HALL")
    s.settle()
    s.type("Bruno has two of them.")
    s.wait("two of them.")
    s.menu("f", "e")
    w.file_dialog(own(w, "keys.gw"))
    s.settle()
    w.open(own(w, "keys.gw"), "two of them.")
    w.export(own(w, "keys.pdf"), "keys.pdf")
    s.key("Ctrl+F4")

    def check(files):
        for name, want in (("sums.pdf", ("Hall", "120", "Coffee", "Stamps")), ("keys.pdf", ("Bruno has two of them.",))):
            data = files[w.m.docs + name]
            need(pdf_pages(data) == 1, "%s has %r pages" % (name, pdf_pages(data)))
            text = " ".join(pdf_text(data).split())
            need(all(x in text for x in want), "%s says %r" % (name, text))
    w.evening(check)


def hear(w, keys, *want):
    """Keys, or a text, and what a screen reader then gets: lines, one below the
    other, without a single control sequence."""
    s = w.s
    since = s.nout
    if isinstance(keys, str):
        s.type(keys)
    else:
        s.key(*keys)

    def got():
        n = s.nout - since
        return s.keep[-n:].decode("latin-1") if n else ""
    try:
        s.wait(lambda scr: all(t in got() for t in want), secs=120)
    except Stuck:
        raise Bad("after %r these are not heard: %r, but %r" % (keys, want, got()))
    s.settle()
    need("\x1b" not in got(), "a control sequence in linear mode: %r" % got())
    return got()


@V13.step("a member who reads with a braille display", "TK-15")
def _(w):
    if w.s:
        w.end()
    w.begin(clock(w), ["--linear"])
    s = w.s
    s.wait("Window: GUS Desk", secs=120)
    s.settle(1.0)
    hear(w, ["Ctrl+O"], "Dialog: Open", "File name:")
    s.type(own(w, "sums.gc"))
    s.settle()
    hear(w, ["Enter"], "Window: sums.gc", "A1: Item")
    hear(w, ["Down"], "A2: Hall")
    got = hear(w, ["Right"], "B2: 120")
    need(got.count("120") == 1 and "Hall" not in got, "more than the cell is read: %r" % got)
    hear(w, ["Ctrl+^"], "Column B: Amount", "Row 2: Hall", "B2: 120")
    hear(w, "130", "130")
    hear(w, ["Enter"], "B3: ")
    hear(w, ["Up"], "B2: 130")
    hear(w, ["Save"], "Saved sums.gc")
    hear(w, ["Ctrl+O"], "File name:")
    s.type(own(w, "letter05.gw"))
    s.settle()
    hear(w, ["Enter"], "Window: letter05.gw", "Dear members,")
    hear(w, ["Down"], "this is the letter for May.")
    hear(w, ["Ctrl+End"], ".")
    hear(w, " Bring a cup.", "Bring a cup.")
    hear(w, ["Save"], "Saved letter05.gw")
    hear(w, ["Ctrl+O"], "File name:")
    s.type(own(w, "cards.grf"))
    s.settle()
    hear(w, ["Enter"], "Window: cards.grf", "Abbott, Alice")
    hear(w, ["Down"], "Baker, Bruno")
    hear(w, ["Ctrl+^"], "Card 2 of 4")
    hear(w, ["Ctrl+^"], "Last name: Baker", "Phone: 555-1002", "City: Camden")

    def check(files):
        need(any("Bring a cup." in x for _, x in gw_read(files[w.m.docs + "letter05.gw"])), "the letter was not saved")
        need(b"130" in files[w.m.docs + "sums.gc"], "the sums were not saved")
    w.evening(check)

"""g2viga.py -- vignettes 1 to 6 of gate G2: letters, books and sheets."""
from g2vig import *

MEMBERS = """Last name,First name,Company,Phone,Street,City,Postcode,E-mail,Categories
Abbott,Alice,,555-1001,1 Mill Road,Ashford,12001,alice@club.example,member
Baker,Bruno,,555-1002,2 High Street,Camden,12002,bruno@club.example,member
Carter,Clara,,555-1003,3 Station Road,Ashford,12003,clara@club.example,member
Dixon,David,,555-1004,4 Church Lane,Dalton,12004,david@club.example,member
Dixon,David,Dixon Works,555-1004,,,,dave@works.example,supplier
Ellis,Emma,,555-1005,5 Park Avenue,Camden,12005,emma@club.example,member
Foster,Frank,,555-1006,6 Mill Road,Ashford,12006,frank@club.example,member
""".replace("\n", "\r\n").encode()

# ================================================================ 1

V1 = Vignette(1, "The club secretary puts the address book in order",
              lambda build, target: dict(settings(target), **{"members.csv": MEMBERS}))


def find_card(w, text, n):
    """Ctrl+F and a part of the card; Enter goes back to the list, on the first one."""
    w.s.palette("cards.find")
    w.s.wait("Argument:")
    w.s.type(text)
    w.s.key("Enter")
    w.s.wait(n)
    w.s.settle()


@V1.step("the members are imported", "CD-1 CD-4")
def _(w):
    w.new("Cards", "0 of 0")
    w.s.menu("f", "i")
    w.file_dialog("members.csv", "7 of 7")
    if w.s.sees(boxed):
        w.ok()


@V1.step("a field of their own: member since", "CD-8")
def _(w):
    s = w.s
    s.palette("cards.fields", "New Field...")
    s.settle()
    s.key("Enter")
    d = w.dlg("DLG_CD_FIELD")
    d.fill("ID_CD_FLD_LABEL", "Since")
    d.choose("ID_CD_FLD_KIND", "Whole number", 2)
    d.ok("New Field...")
    w.esc()
    s.wait(Gone("New Field"))
    for name, year in (("Abbott", "1998"), ("Carter", "2011")):
        find_card(w, name, "1 of 7")
        s.key("Enter")
        s.wait("Job title")
        s.settle()
        w.form("Since", year)
        s.key("Enter")
        s.wait(Gone("Job title"), year)
        s.settle()
        s.palette("cards.all", "7 of 7")
    find_card(w, "since: 1998", "1 of 7")
    need(s.sees("Abbott", Gone("Carter")), "the field cannot be searched:\n%s" % s.screen)
    s.palette("cards.all", "7 of 7")

    def check(files):
        got = {r["name"]: r for r in grf_read(files[w.m.docs + "cards.grf"])}
        field = [k for k in got["Abbott"] if got["Abbott"][k] == "1998"]
        need(len(field) == 1 and got["Carter"][field[0]] == "2011", "the field is not in the file: %r" % got["Abbott"])
    w.evening(check)


@V1.step("somebody is there twice", "CD-6", full="finding duplicates")
def _(w):
    s = w.s
    s.palette("cards.open", "Last name")
    s.palette("cards.merge")
    d = w.dlg("DLG_CD_MERGE")
    need("Dixon Works" in s.text() and "dave@works.example" in s.text(), "the two are not shown:\n%s" % s.screen)
    d.press("IDOK", "Merged: 1 contact")
    s.wait("6 of 6")

    def check(files):
        got = [r for r in grf_read(files[w.m.docs + "cards.grf"]) if r["name"] == "Dixon"]
        need(len(got) == 1, "%d contacts Dixon" % len(got))
        r = got[0]
        need((r["org"], r["phone"], r["city"]) == ("Dixon Works", "555-1004", "Dalton") and
             "david@club.example" in "%r" % r and "dave@works.example" in "%r" % r and
             set(r["cat"].split(",")) == {"member", "supplier"}, "what was merged is not all there: %r" % r)
    w.evening(check)


@V1.step("a group: the committee", "CD-5", full="groups")
def _(w):
    s = w.s
    s.palette("cards.open", "Last name")
    s.palette("cards.addgroup")
    d = w.dlg("DLG_CD_GROUP")
    d.fill("ID_CD_GRP_NAME", "Committee")
    for name in ("Baker", "Ellis"):
        d.press("ID_CD_GRP_ADD", "Choose a Contact")
        p = w.dlg("DLG_CD_PICK")
        p.fill("ID_CD_PICK_FIND", name)
        s.wait(lambda scr: any(name in r for r in p.shown("ID_CD_PICK_LIST")))
        s.key("Enter")
        s.wait(Gone("Choose a Contact"), name)
        s.settle()
    d.press("IDOK")
    find_card(w, "Frank", "1 of")
    s.palette("cards.togroup")
    s.settle(1.0)
    if s.sees(boxed):
        s.key("Enter")
    s.wait("Added to the group Committee")
    s.palette("cards.all")
    find_card(w, "Committee", "1 of")
    s.wait("members: 3", "Baker, Bruno", "Ellis, Emma", "Foster, Frank")
    s.palette("cards.all")

    def check(files):
        rows = grf_read(files[w.m.docs + "cards.grf"])
        g = [r for r in rows if r.get("kind") == "group"]
        name = {r["id"]: r["name"] for r in rows}
        need(len(g) == 1 and g[0]["name"] == "Committee" and
             sorted(name[i] for i in g[0]["members"].split(",")) == ["Baker", "Ellis", "Foster"],
             "the group is %r" % g)
    w.evening(check)


@V1.step("envelopes for them, with the sender", "CD-7 PR-12")
def _(w):
    s = w.s
    s.palette("cards.open", "Last name")
    find_card(w, "Abbott", "1 of")
    s.palette("cards.me", "is the sender on envelopes")
    s.palette("cards.all")
    find_card(w, "Ashford", "3 of")
    s.menu("f", "p")
    d = w.dlg("DLG_REC_PRINT")
    d.radio("ID_REC_ENVELOPES")
    d.fill("ID_REC_FILE", "env.pdf")
    d.press("IDOK")
    s.wait("Exported env.pdf", what=False, secs=300)
    s.palette("cards.all")

    def check(files):
        need(pdf_pages(files["env.pdf"]) == 3, "%d envelopes, not 3" % pdf_pages(files["env.pdf"]))
        text = pdf_text(files["env.pdf"])
        need("Clara Carter" in text and "3 Station Road" in text and text.count("1 Mill Road") >= 3,
             "sender or addresses are missing:\n" + text)
    w.evening(check)


@V1.step("the suppliers get a book of their own", "CD-2")
def _(w):
    s = w.s
    s.palette("cards.open", "Last name")
    s.key("Save")
    s.wait(saved)
    s.menu("f", "n")
    w.file_dialog("supply.grf", "supply.grf", "0 of 0")
    s.key("F7") if s.term != "vt100" else s.key("Alt+7")
    s.wait("Job title")
    s.settle()
    s.type("Quill")
    w.tab(2)
    s.type("Quill Paper")
    w.form("E-mail", "sales@quill.example")
    s.key("Enter")
    s.wait(Gone("Job title"), "1 of 1", "Quill Paper")
    s.settle()
    s.key("Save")
    s.wait(saved)
    s.palette("cards.open", "Abbott", "cards.grf")
    need(not s.sees("Quill"), "the two books are mixed:\n%s" % s.screen)

    def check(files):
        for name, who, other in ((w.m.docs + "supply.grf", "Quill", "Abbott"), (w.m.docs + "cards.grf", "Abbott", "Quill")):
            got = [r["name"] for r in grf_read(files[name])]
            need(who in got and other not in got, "%s has %r" % (name, got))
    w.evening(check)


@V1.step("the suppliers are looked up, too, as a shared book", "CD-2", full="attendees, where contacts are asked for, take groups")
def _(w):
    s = w.s
    s.palette("cards.open", "Last name")
    s.palette("cards.books", "Add a Book...")
    s.settle()
    s.key("Enter")
    w.file_dialog("supply.grf")         # it begins where the last file was
    s.settle()
    w.esc()
    s.palette("cal.open", "January 2027")
    s.key("F7") if s.term != "vt100" else s.key("Alt+7")
    d = w.dlg("DLG_CL_EVENT", title="New Event")
    d.fill("ID_CL_TITLE", "New paper")
    d.fill("ID_CL_START", "2027-01-08")
    d.fill("ID_CL_START_T", "10:00")
    d.press("ID_CL_PEOPLE", "Organizer:")
    p = w.dlg("DLG_CL_PEOPLE")
    p.press("ID_CL_P_CARDS", "Choose a Contact")
    c = w.dlg("DLG_CD_PICK")
    c.fill("ID_CD_PICK_FIND", "Quill")
    s.wait(lambda scr: any("Quill" in r for r in c.shown("ID_CD_PICK_LIST")))
    s.key("Enter")
    s.wait(c.down, "Quill")
    s.settle()
    p.press("IDOK")
    d.press("IDOK")
    s.key("Save")
    s.wait(saved)

    def check(files):
        r = grf_read(files[w.m.docs + "cal.grf"])
        need("Quill" in "%r" % r[0], "the supplier is not in the event: %r" % r)
    w.evening(check)


@V1.step("a member is called with the modem", "CD-12 LT-11", full="dialling")
def _(w):
    s = w.s
    far = w.far()
    s.palette("term.open")
    d = w.dlg("DLG_TM_LIST")
    d.press("ID_TM_NEW", "Connection", "Flow control:")
    c = w.dlg("DLG_TM_CONN")
    c.fill("ID_TM_NAME", "Office line")
    c.fill("ID_TM_LINE", far.name_of_line)
    c.mark("ID_TM_ISMODEM")
    c.fill("ID_TM_INIT", "ATZ")
    c.press("IDOK", Gone("Flow control:"), "Office line")
    if s.sees("Modem "):                # on Unix only if its line is there
        d.line("ID_TM_LIST", "Modem")
        d.press("ID_TM_DELETE", "Delete the connection")
        s.key("y")
        s.wait(Gone("Delete the connection"))
    s.settle()
    d.close()
    s.palette("cards.open", "Abbott")
    find_card(w, "Carter", "1 of")
    w.call(True)
    s.key("Ctrl+T")
    s.wait("The modem has dialled", secs=60)
    w.call(False)
    s.key("Enter")
    s.wait(Gone("The modem has dialled"))
    need("ATZ" in far.notes and "ATDT5551003;" in far.notes, "the modem was told: %r" % far.notes)

# ================================================================ 2

ACCOUNTS = b"Item,2025,2026\r\nFees,1240,1310\r\nSpring fair,860,\r\nHall,-900,-930\r\n"


def letter_files(build, target):
    book = gus(build, ["calc", "--import", "csv", "--export", "gc"], ACCOUNTS)
    d = gus(build, ["cards", "--import", "csv", "friends.grf"], MEMBERS, keep="friends.grf")
    return dict(settings(target), **{"members.csv": MEMBERS, "accounts.gc": book, "friends.grf": d})


V2 = Vignette(2, "A letter to all members, from a template", letter_files)


def put(w, old, new):
    """Finds a text and writes over it, or puts a merge field there."""
    s = w.s
    w.find(old)
    s.key("Bksp")
    s.settle()
    for part in new if isinstance(new, tuple) else (new,):
        if part.startswith("<"):
            s.palette("insert.merge")
            s.key("Enter")
            s.wait("Merge Field")
            w.pick("Merge Field", part[1:-1])
        else:
            s.type(part)
            s.settle()


def letter(w):
    """Whether the letter is in front; step by step it is also begun from its file."""
    if not w.titled("letter.gw")(w.s.screen):
        w.open("letter.gw")


@V2.step("New from Template: a letter", "WR-19")
def _(w):
    s = w.s
    w.home()
    s.palette("file.template")          # Write has not been used yet
    s.wait("Argument:")
    s.settle()
    s.key("Enter")
    w.pick("New from Template", "Letter")
    s.wait("Ann Miller", "2027-01-04", "Dear [Name],")      # filled in, as the help says
    for old, new in (("[Street]", "The Club House"),
                     ("[Postcode and town]", "12000 Ashford"), ("[Telephone, e-mail]", "555-1000"),
                     ("[What the letter is about]", "The accounts of the club"),
                     ("[The first paragraph says why you write.]",
                      "At this point in time the the accounts are ready. They were checked by Bruno."),
                     ("[The next ones give what the reader needs to know, one matter to a paragraph.]", "[Table]"),
                     ("[The last one says what you would like to happen, and by when.]",
                      "Many of you help us at the fair. Please come again."),
                     ("[none]", "none")):
        put(w, old, new)
    w.save("letter.gw")

    def check(files):
        got = [t for _, t in gw_all(files["letter.gw"])]
        need(all(t in got for t in ("The accounts of the club", "Ann Miller", "Yours sincerely,", "Enclosures: none")) and
             any("2027-01-04" in t for t in got) and got.count("Ann Miller") == 2, "the letter is %r" % got)
    w.evening(check)


@V2.step("the letterhead becomes a template of their own", "WR-19", full="templates of one's own")
def _(w):
    s = w.s
    letter(w)
    s.menu("f", "d", "m")
    s.wait("Name of the template:")
    s.settle()
    s.type("Club letter")
    s.key("Enter")
    s.wait('Added to New from Template: Club letter')
    s.settle()
    s.menu("f", "t")
    w.pick("New from Template", "Club letter")
    s.wait("Untitled", "The Club House", "12000 Ashford")
    s.settle()
    s.key("Ctrl+F4")
    s.settle()
    if s.sees("Save the changes"):
        s.key("n")
    s.wait(w.titled("letter.gw"))


@V2.step("the merge fields", "WR-26", full="mail merge")
def _(w):
    s = w.s
    letter(w)
    w.bar("l", "d", "m")
    d = w.dlg("DLG_WR_MERGE")
    d.press("ID_WR_M_FILE", "File name")
    w.file_dialog("members.csv", "7 of 7 records")
    d.close()
    put(w, "[Name]", ("<First name>", " ", "<Last name>"))
    put(w, "[Company]", ("<Company>",))
    put(w, "[Street]", ("<Street>",))
    put(w, "[Postcode and town]", ("<Postcode>", " ", "<City>"))
    put(w, "[Name]", ("<First name>",))
    w.save(what="letter.gw")


@V2.step("a table that follows the accounts", "WR-27", full="linked tables and charts")
def _(w):
    s = w.s
    letter(w)
    w.find("[Table]")
    s.key("Bksp")
    s.palette("insert.link")
    d = w.dlg("DLG_WR_LINK")
    d.fill("ID_WR_L_FILE", "accounts.gc")
    d.fill("ID_WR_L_RANGE", "A1:C4")
    d.ok()
    s.wait("Item", "Fees")
    w.save(what="letter.gw")
    # The treasurer has the last number.
    w.open("accounts.gc", "READY")
    cell(w, "C3")
    entry(w, "905")
    w.save(what="accounts.gc")
    w.open("letter.gw")
    w.bar("l", "d", "r")
    s.settle()
    w.find("Spring fair")
    s.wait("905")
    w.save(what="letter.gw")

    def check(files):
        got = [t for _, t in gw_read(files["letter.gw"])]
        need("Spring fair\t860\t905" in got and "Fees\t1240\t1310" in got, "the table is not there: %r" % got)
    w.evening(check)


@V2.step("a better word, and shorter phrases", "WR-28", full="thesaurus and style checker")
def _(w):
    s = w.s
    letter(w)
    w.find("help")
    w.bar("l", "h")
    d = w.dlg("DLG_WR_THES")
    need("support" in s.text() and "hinder" in s.text(), "help has no other words, or no opposite:\n%s" % s.screen)
    d.line("ID_WR_TH_WORDS", "support")
    d.press("IDOK")
    s.wait("support")
    s.key("Ctrl+Home")
    w.bar("l", "y")
    d = w.dlg("DLG_WR_CHECKER")
    s.wait("Kincaid (school years)", "Flesch")
    s.key("Enter")
    s.wait('"At this point in time": shorter is "now"')
    r = w.dlg("DLG_WR_REMARK")
    r.press("ID_WR_ST_CHANGE", "the word is there twice")
    r.press("ID_WR_ST_CHANGE", "is a passive")
    r.close()
    w.save(what="letter.gw")

    def check(files):
        got = [t for _, t in gw_read(files["letter.gw"])]
        need("Now the accounts are ready. They were checked by Bruno." in got, "not improved: %r" % got)
        need("Many of you support us at the fair. Please come again." in got, "the word was not replaced: %r" % got)
    w.evening(check)


@V2.step("the letters for Ashford, and envelopes for all", "WR-26 PR-12", full="mail merge")
def _(w):
    s = w.s
    letter(w)
    w.bar("l", "d", "m")
    d = w.dlg("DLG_WR_MERGE")
    d.choose("ID_WR_M_WHERE", "City", 6)
    d.fill("ID_WR_M_TEXT", "Ashford")
    s.wait("3 of 7 records")
    d.press("IDOK", "Record 1 of 3", "Alice Abbott")
    p = w.dlg("DLG_WR_MLOOK")
    p.press("IDOK", "Record 2 of 3", "Dear Clara,")
    s.key("Esc")
    s.wait(Gone("Record 2 of 3"), "3 of 7 records")
    s.settle()
    d.press("ID_WR_M_TOFILE", "File name")
    w.file_dialog("letters.pdf", "Exported letters.pdf", secs=300)
    # The envelopes come from an address book.
    w.new("Write", "INS")
    w.bar("l", "d", "m")
    d = w.dlg("DLG_WR_MERGE")
    d.press("ID_WR_M_FILE", "File name")
    w.file_dialog("friends.grf", "7 of 7 records")
    d.line("ID_WR_M_FIELDS", "address")
    d.press("ID_WR_M_INSERT", d.up)
    d.close()
    s.wait("merge address")
    w.bar("l", "d", "m")
    d = w.dlg("DLG_WR_MERGE")
    d.radio("ID_WR_M_ENVELOPES")
    d.press("ID_WR_M_TOFILE", "File name")
    w.file_dialog("env.ps", "Exported env.ps", secs=300)

    def check(files):
        text = pdf_text(files["letters.pdf"])
        need(pdf_pages(files["letters.pdf"]) == 3, "%d letters, not 3" % pdf_pages(files["letters.pdf"]))
        for name, street in (("Alice Abbott", "1 Mill Road"), ("Clara Carter", "3 Station Road"),
                             ("Frank Foster", "6 Mill Road")):
            need(name in text and street in text and "Dear %s," % name.split()[0] in text, "%s has no letter" % name)
        need("Baker" not in text and text.count("905") == 3 and "[" not in text,
             "the letters are wrong:\n" + text)
        need(ps_pages(files["env.ps"]) == 7, "not 7 envelopes")
    w.evening(check)


@V2.step("for others: RTF, LaTeX and troff, and RTF back", "WR-32", full="RTF, LaTeX and troff")
def _(w):
    s = w.s
    letter(w)
    for name in ("letter.rtf", "letter.tex", "letter.tr"):
        w.export(name)
        s.wait("Saved " + name, what=False)
        s.settle()
    s.menu("f", "i")
    w.file_dialog("letter.rtf", "Untitled", "The Club House")
    w.save("back.gw")

    def check(files):
        need(files["letter.rtf"].startswith(b"{\\rtf1"), "no RTF file")
        a, b = ([t for _, t in gw_all(files[n]) if t.strip()] for n in ("letter.gw", "back.gw"))
        differ(b, a, "paragraphs from RTF")
        with tempfile.TemporaryDirectory(dir=w.out) as d:
            for n in ("letter.tex", "letter.tr"):
                with open(os.path.join(d, n), "wb") as f:
                    f.write(files[n])
            r = subprocess.run(["pdflatex", "-interaction=nonstopmode", "-halt-on-error", "letter.tex"], cwd=d,
                               stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            need(r.returncode == 0, "LaTeX: " + r.stdout.decode(errors="replace")[-600:])
            with open(os.path.join(d, "letter.pdf"), "rb") as f:
                text = pdf_text(f.read())
            need("Now the accounts are ready" in " ".join(text.split()) and "905" in text, "LaTeX prints:\n" + text)
            text = pdf_text(groff(d, "letter.tr"))
            need("accounts are ready" in " ".join(text.split()) and "905" in text, "groff prints:\n" + text)
    w.evening(check)

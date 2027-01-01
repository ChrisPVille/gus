"""g2vigb.py -- vignettes 3 to 6 of gate G2: workbooks, two clerks, a book."""
from g2vig import *
import html

# ================================================================ 3

GROUPS = ("food", "hall", "music")
# Date, item, group, amount: 36 rows, the amounts in no order.
LEDGER = [("2026-%02d-%02d" % (i % 12 + 1, i * 7 % 28 + 1), "Bill %02d" % i, GROUPS[i * 5 % 3], 20 + i * 37 % 400)
          for i in range(1, 37)]


def ledger_files(build, target):
    text = "Date,Item,Group,Amount\r\n" + "".join("%s,%s,%s,%d\r\n" % r for r in LEDGER)
    return dict(settings(target), **{"ledger.csv": text.encode()})


V3 = Vignette(3, "The bookkeeper's workbook", ledger_files)


def ledger(w, name="ledger.gc"):
    if not w.titled(name)(w.s.screen):
        w.open(name, "READY")


def number_format(w, cells, code):
    cell(w, cells)
    w.s.menu("t", "n")
    d = w.dlg("DLG_CA_FORMAT")
    d.fill("ID_CA_CODE", code)
    d.ok()


def bills(w, files):
    """The rows of the bills by their names: they have been sorted since."""
    return {r[1]: r for r in gc_read(w, files["ledger.gc"], "Bills")[1:] if len(r) > 5 and r[1]}


def total(group, limit=0):
    return sum(r[3] for r in LEDGER if r[2] == group and r[3] > limit)


def sum_shown(n):
    """A sum has the format of its cells where that fits into the column."""
    return lambda scr: str(n) in str(scr) or "${:,}.00".format(n) in str(scr)


@V3.step("the bills, with a sheet and names for the rates", "CA-6 CA-2 CA-10")
def _(w):
    s = w.s
    s.key("Ctrl+O")
    w.file_dialog("ledger.csv", "READY", "Bill 01")
    w.save("ledger.gc")
    s.menu("s", "m")
    s.wait("Rename Sheet", "Name:")
    s.settle()
    s.type("Bills")
    s.key("Enter")
    s.wait("Bills", Gone("Rename Sheet"))
    s.settle()
    s.menu("s", "n")
    s.wait("Sheet2")
    s.settle()
    for text in ("VAT", "0.19", "Service", "0.05"):
        entry(w, text, "Enter" if text[0] == "0" else "Tab")
        if text[0] == "0":
            s.key("Left")
            s.settle()
    cell(w, "B1")
    s.palette("calc.names")
    d = w.dlg("DLG_CA_NAMES")
    d.fill("ID_CA_NAME", "Rate")
    d.press("ID_CA_ADD", "Sheet2!$B$1")
    d.close()
    s.menu("s", "p")
    s.wait("Bills")
    s.settle()
    cell(w, "E1")
    entry(w, "Tax", "Tab")
    entry(w, "Service")
    cell(w, "E2")
    entry(w, "=D2*Rate", "Tab")
    entry(w, "=$D2*Sheet2!$B$2")
    cell(w, "E2:F37")
    s.key("Ctrl+D")
    s.settle()
    w.save(what="ledger.gc")

    def check(files):
        got = bills(w, files)
        for item, r in got.items():
            amount = float(r[3].strip("$"))
            need(abs(float(r[4].strip("$")) - amount * 0.19) < 0.006 and
                 abs(float(r[5].strip("$")) - amount * 0.05) < 0.006, "%s is %r" % (item, r))
        need(len(got) == 37, "%d bills" % len(got))
        need([r[1] for r in gc_read(w, files["ledger.gc"], "Sheet2")[:4]] == ["19.0%", "5.0%", "4 Jan 27", "14:30"],
             "the second sheet is wrong")
    w.evening(check)


@V3.step("money, percent, dates and times", "CA-5")
def _(w):
    s = w.s
    ledger(w)
    number_format(w, "D2:F40", "$#,##0.00")
    cell(w, "A1:A40")
    s.palette("calc.bestwidth")
    s.settle()
    s.menu("s", "e")
    s.wait("VAT")
    s.settle()
    number_format(w, "B1:B2", "0.0%")
    number_format(w, "B3", "d mmm yy")
    number_format(w, "B4", "h:mm")
    cell(w, "B3")
    entry(w, "2027-01-04")
    entry(w, "14:30")
    s.wait("19.0%", "5.0%", "4 Jan 27", "14:30")
    s.menu("s", "p")
    s.wait("$57.00", "$10.83", "2026-02-08")
    s.settle()
    w.save(what="ledger.gc")


@V3.step("titles that stay, and two parts of the window", "CA-8")
def _(w):
    s = w.s
    ledger(w)
    cell(w, "C2")
    s.menu("s", "z")
    s.settle()
    cell(w, "D37")
    s.wait("Item", "Amount", "Bill 36", Gone("Bill 01"))
    s.menu("s", "z")
    s.settle()
    cell(w, "A12")
    s.menu("s", "i")
    s.settle()
    s.key("F6")
    s.settle()
    cell(w, "A36")
    text = s.text()
    need("Bill 35" in text and "Bill 12" in text and "Bill 25" not in text,
         "the two parts do not show two places:\n" + text)
    s.menu("s", "i")
    s.settle()
    s.wait(Gone("Bill 12"))


@V3.step("hall is called rent now", "CA-7")
def _(w):
    s = w.s
    ledger(w)
    cell(w, "A1")
    s.menu("e", "e")
    d = w.dlg("DLG_CA_REPLACE")
    d.fill("ID_CA_WHAT", "hall")
    d.fill("ID_CA_WITH", "rent")
    d.press("ID_CA_ALL")
    s.wait("Cells changed: 12", what=False)
    s.key("Ctrl+F")
    d = w.dlg("DLG_CA_FIND")
    d.fill("ID_CA_WHAT", "Bill 29")
    d.ok()
    s.wait("B30 ")
    w.save(what="ledger.gc")

    def check(files):
        got = bills(w, files)
        differ([got[r[1]][2] for r in LEDGER], [r[2].replace("hall", "rent") for r in LEDGER], "groups")
    w.evening(check)


@V3.step("only what belongs there can be entered", "CA-17")
def _(w):
    s = w.s
    ledger(w)
    cell(w, "C2:C40")
    s.menu("d", "v")
    d = w.dlg("DLG_CA_VALID")
    d.choose("ID_CA_V_KIND", "one of a list", 1)
    d.fill("ID_CA_V_A", "food;rent;music")
    d.fill("ID_CA_V_ERROR", "Food, rent or music only")
    d.ok()
    cell(w, "A2:A40")
    s.menu("d", "v")
    d = w.dlg("DLG_CA_VALID")
    d.choose("ID_CA_V_KIND", "a date or time", 4)
    d.choose("ID_CA_V_OP", "between", 7)
    d.fill("ID_CA_V_A", "2026-01-01")
    d.fill("ID_CA_V_B", "2026-12-31")
    d.ok()
    cell(w, "C38")
    s.type("wine")
    s.key("Enter")
    s.wait("Food, rent or music only")
    w.ok()
    s.key("Esc")
    s.settle()
    if not s.sees("READY"):
        s.key("Esc")
    s.wait("READY")
    s.settle()
    s.menu("d", "c")
    w.pick("Choose", "music")
    s.wait("READY")
    cell(w, "A38")
    s.type("2027-02-01")
    s.key("Enter")
    s.wait("OK   >")
    w.ok()
    s.key("Esc")
    s.settle()
    if not s.sees("READY"):
        s.key("Esc")
    s.wait("READY")
    s.settle()
    entry(w, "2026-12-30", "Tab")
    entry(w, "Bill 37")
    cell(w, "D38")
    entry(w, "15", "Tab")
    entry(w, "=D38*Rate", "Tab")
    entry(w, "=$D38*Sheet2!$B$2")
    w.save(what="ledger.gc")

    def check(files):
        got = bills(w, files)["Bill 37"]
        need(got[:4] == ["2026-12-30", "Bill 37", "music", "$15.00"], "the new bill is %r" % got)
    w.evening(check)


@V3.step("large bills stand out", "CA-18")
def _(w):
    s = w.s
    ledger(w)
    s.menu("t", "d")
    d = w.dlg("DLG_CA_COND")
    d.fill("ID_CA_C_RANGE", "D2:D40")
    d.choose("ID_CA_C_OP", "greater than", 5)
    d.fill("ID_CA_C_A", "300")
    d.mark("ID_CA_C_REVERSE")
    d.press("ID_CA_C_ADD", "greater than 300: reverse")
    d.close()
    cell(w, "A2")

    def looks():
        got = {}
        for y in range(s.screen.rows):
            m = re.search(r"\$(\d+)\.00", s.screen.row(y))
            if m:
                got[int(m.group(1))] = s.screen.look(m.start(), y)
        return got
    got = looks()
    big = {a for v, a in got.items() if v > 300}
    small = {a for v, a in got.items() if v <= 300}
    need(big and small and not big & small, "the large ones look like the others: %r" % got)
    # One becomes large, and looks so.
    v = next(v for v in got if v <= 300)
    row = next(i for i, r in enumerate(LEDGER) if r[3] == v) + 2
    cell(w, "D%d" % row)
    entry(w, "999")
    cell(w, "A2")
    s.wait("$999.00")
    need(looks()[999] in big, "$999.00 is not shown as a large one:\n%s" % s.screen)
    s.key("Ctrl+Z")
    s.wait("$%d.00" % v)


@V3.step("a filter, and subtotals", "CA-12")
def _(w):
    s = w.s
    ledger(w)
    cell(w, "H1")
    entry(w, "=SUBTOTAL(9,D2:D37)")
    entry(w, "=SUM(D2:D37)")
    cell(w, "C1")
    s.menu("d", "f", "f")
    s.settle()
    s.menu("d", "f", "c")
    d = w.dlg("DLG_CA_FILTER")
    d.choose("ID_CA_F_OP", "equal to", 1)
    d.fill("ID_CA_F_A", "rent")
    d.ok("Rows shown: 12 of ")
    s.wait(Gone("music"), Gone("food"), sum_shown(total("hall")))
    s.menu("d", "f", "f")
    s.wait("music", "food", sum_shown(sum(r[3] for r in LEDGER)))
    s.settle()
    cell(w, "H1:H2")
    s.palette("calc.clear.all")
    s.settle()
    cell(w, "A2")
    s.menu("d", "s")
    d = w.dlg("DLG_CA_SORT")
    d.fill("ID_CA_KEY1", "C")
    d.ok()
    s.settle()
    s.menu("d", "o", "s")
    d = w.dlg("DLG_CA_SUBTOTALS")
    d.fill("ID_CA_S_KEY", "C")
    d.fill("ID_CA_S_COLS", "D")
    d.ok()
    s.settle()
    s.menu("d", "o", "a")
    for t in (total("food"), total("hall"), total("music") + 15, sum(r[3] for r in LEDGER) + 15):
        s.wait("${:,}.00".format(t))
    need(not s.sees("Bill 03"), "folding hides nothing:\n%s" % s.screen)
    s.settle()
    s.menu("d", "o", "u")
    s.wait("Bill 03")
    s.settle()
    s.menu("d", "o", "r")
    s.wait("Rows taken out: 4", what=False)
    s.settle()


@V3.step("a note says why", "CA-14")
def _(w):
    s = w.s
    ledger(w)
    cell(w, "D3")
    s.key("Alt+m")
    d = w.dlg("DLG_CA_NOTE")
    d.fill("ID_CA_NT_TEXT", "Paid in cash")
    d.ok()
    cell(w, "A1")
    s.menu("e", "s")
    d = w.dlg("DLG_CA_NOTES")
    s.wait("Ann Mil", "2027-01-04", "Paid in cash")
    d.press("IDOK")
    s.wait("D3 ", "Ann Miller: Paid in cash")
    s.menu("f", "u")
    d = w.dlg("DLG_CA_SETUP")
    d.mark("ID_CA_P_NOTES")
    d.ok()
    w.save(what="ledger.gc")


@V3.step("who changed that number?", "CA-15", full="the history of a cell")
def _(w):
    s = w.s
    ledger(w)
    w.later_on(5000)
    s = w.s
    ledger(w)
    cell(w, "D3")
    was = s.screen.row(2).split()[1]
    entry(w, "101")
    entry(w, "102")
    cell(w, "D3")
    s.key("Ctrl+W")
    s.wait("Saved ledger.gc", what=False)
    s.settle()
    s.menu("e", "h")
    d = w.dlg("DLG_CA_PAST")
    rows = [r.split() for r in d.shown("ID_CA_H_LIST") if r]
    need(rows and rows[0][0] == "2027-01-04" and rows[0][1].startswith("09:2") and rows[0][2:4] == ["Ann", "Miller"] and
         rows[0][4:] == [was, "101"], "the last change of D3 (it was %s) is %r" % (was, rows))
    d.close()
    s.key("Ctrl+Z", "Ctrl+Z")
    s.settle()
    w.save(what="ledger.gc")


@V3.step("the sheet is locked, but for the amounts", "CA-16")
def _(w):
    s = w.s
    ledger(w)
    cell(w, "D2:D40")
    s.menu("s", "o", "l")
    s.settle()
    s.menu("s", "o", "p")
    d = w.dlg("DLG_CA_PROTECT")
    d.at("ID_CA_PASSWORD")
    s.type("money")
    s.key("Enter")
    s.wait("The sheet is protected", what=False)
    s.settle()
    cell(w, "B3")
    before = s.screen.row(2)
    s.type("x")
    s.wait("This cell is locked")
    w.ok()
    need(s.screen.row(2) == before, "the locked cell was changed:\n%s" % s.screen)
    cell(w, "D3")
    entry(w, "96")
    s.wait("$96.00")
    s.menu("s", "o", "p")
    d = w.dlg("DLG_CA_UNPROTECT")
    d.at("ID_CA_PASSWORD")
    s.type("wrong")
    s.key("Enter")
    s.wait("This is not the password.")
    w.ok()
    s.settle()
    if not d.up(s.screen):
        s.menu("s", "o", "p")
        d = w.dlg("DLG_CA_UNPROTECT")
    d.at("ID_CA_PASSWORD")
    s.key("Space", "Bksp")
    s.type("money")
    s.key("Enter")
    s.wait("not protected any more", what=False)
    s.settle()
    w.save(what="ledger.gc")


@V3.step("printed while the work goes on", "PR-14 CA-14")
def _(w):
    s = w.s
    ledger(w)
    s.key("Ctrl+P")
    d = w.dlg("DLG_CA_PRINT")
    d.at("ID_CA_PRINTER")
    w.printer()
    s.settle()
    s.key("Enter")
    s.wait(d.down, what=False)
    s.type("=6*7")                      # at once, with the job under way
    s.key("Enter")
    s.wait("42")
    # The status line says that it was printed only until the next key: the list
    # of notifications keeps it.
    t0 = s.line.clock()
    while True:
        s.palette("desk.notices")
        d = w.dlg("DLG_NOTICES")
        s.settle(1.0)
        there = any("Printed ledger.gc" in r for r in d.shown("ID_NC_LIST"))
        need(there or s.line.clock() - t0 < 300, "no notification that it was printed:\n%s" % s.screen)
        d.close()
        if there:
            break
    s.key("Ctrl+Z")
    s.settle()

    def check(files):
        data = files["lp.out"]
        need(ps_pages(data) >= 1, "nothing was printed")
        text = pdf_text(ps2pdf(data))
        need("Bill 36" in text and "Paid in cash" in text and "6*7" not in text and " 42 " not in text,
             "the pages are:\n" + text)
    w.evening(check)


# ================================================================ 4

SALES = [("North", "bread", 120), ("North", "milk", 80), ("South", "bread", 200), ("South", "milk", 50),
         ("North", "bread", 30), ("West", "tea", 75), ("South", "tea", 25), ("West", "bread", 60)]
SC = b"""# This data file was generated by the Spreadsheet Calculator.
# You almost certainly shouldn't edit it.

leftstring A0 = "Rent"
let B0 = 400
leftstring A1 = "Light"
let B1 = 35.5
leftstring A2 = "Total"
let B2 = @sum(B0:B1)
"""


def forecast_files(build, target):
    text = "Region,Goods,Sold\r\n" + "".join("%s,%s,%d\r\n" % r for r in SALES)
    prices = gus(build, ["calc", "--import", "csv", "--export", "gc"], b"Goods,Price\r\nbread,3\r\nmilk,2\r\ntea,5\r\n")
    return dict(settings(target), **{"sales.csv": text.encode(), "prices.gc": prices, "costs.sc": SC})


V4 = Vignette(4, "A forecast for next year", forecast_files)


# Formulas and what they give, by hand or by Python. The first ones are on every
# machine, the others are the further ones that DOS leaves out.
FUNCS = [
    ("=ROUND(PMT(0.06/12,60,-10000),2)", 193.33), ("=ROUND(NPV(0.1,100,200,300),4)", 481.5928),
    ("=ROUND(FV(0.05,3,-100),2)", 315.25), ("=VLOOKUP(\"b\",{\"a\",1;\"b\",2},2,FALSE)", 2),
    ("=MID(\"Pumping\",2,3)", "ump"), ("=UPPER(\"mill\")&LEN(\"road\")", "MILL4"),
    ("=IF(AND(2>1,NOT(1>2)),\"yes\",\"no\")", "yes"), ("=YEAR(DATE(2027,14,1))", 2028),
    ("=WEEKDAY(DATE(2027,1,4))", 2), ("=ROUND(STDEV(2,4,4,4,5,5,7,9),6)", 2.13809),
    ("=MEDIAN({5,3,8})", 5), ("=MOD(-7,3)", 2), ("=ROUND(LN(10),6)", 2.302585),
    ("=ROUND(ATAN2(1,1)*4,6)", 3.141593), ("=SUBSTITUTE(\"a-b\",\"-\",\"+\")", "a+b"),
    ("=IFERROR(1/0,\"none\")", "none"), ("=FACT(6)", 720), ("=INT(-2.5)", -3), ("=PROPER(\"mill road\")", "Mill Road"),
    ("=TEXT(1234.5,\"#,##0.00\")", "1,234.50"),
]
MORE = [
    ("=DEC2HEX(255)", "FF"), ("=BIN2DEC(1011)", 11), ("=GCD(24,36)", 12), ("=LCM(4,6)", 12), ("=PERMUT(5,2)", 20),
    ("=ROUND(GEOMEAN(1,3,9),6)", 3), ("=NETWORKDAYS(DATE(2027,1,4),DATE(2027,1,15))", 10),
    ("=ISOWEEKNUM(DATE(2027,1,4))", 1), ("=DATEDIF(DATE(2020,2,1),DATE(2027,1,4),\"M\")", 83),
    ("=ROUND(EFFECT(0.12,12),6)", 0.126825), ("=ROUND(CUMPRINC(0.005,60,10000,1,12,0),2)", -1768.03),
    ("=ROUND(FORECAST(4,{2,4,6},{1,2,3}),6)", 8), ("=ROUND(DB(10000,1000,5,1),2)", 3690), ("=TEXTJOIN(\"-\",TRUE,\"a\",\"\",\"b\")", "a-b"),
    ("=ADDRESS(3,2)", "$B$3"), ("=ROUND(MIRR({-100,50,70},0.1,0.1),4)", 0.118),
]


def same(got, want):
    try:
        return abs(float(got) - want) < 1e-6 if not isinstance(want, str) else got == want
    except ValueError:
        return False


def formulas(w, name, what):
    """Has a sheet with these formulas made, and compares the results in the evening."""
    s = w.s
    w.new("Calc", "READY")
    for f, _ in what:
        s.type(f)
        s.key("Enter")
        s.wait("READY")
    w.save(name)

    def check(files):
        got = gc_read(w, files[name])
        bad = ["%s is %s, not %s" % (f, g[0], x) for (f, x), g in zip(what, got) if not same(g[0], x)]
        need(len(got) == len(what) and not bad, "; ".join(bad) or "%d rows" % len(got))
    w.evening(check)


def sales(w):
    if not w.titled("sales.gc")(w.s.screen):
        w.open("sales.gc", "READY")


@V4.step("some formulas of every kind", "CA-3")
def _(w):
    formulas(w, "funcs.gc", FUNCS)


@V4.step("formulas with the further functions", "CA-21", full="the further functions")
def _(w):
    formulas(w, "more.gc", MORE)


@V4.step("sales by region and goods", "CA-23", full="crosstabs")
def _(w):
    s = w.s
    s.key("Ctrl+O")
    w.file_dialog("sales.csv", "READY", "Region")
    w.save("sales.gc")
    cell(w, "A2")
    s.menu("d", "i", "c")
    d = w.dlg("DLG_CX_CROSS")
    d.choose("ID_CX_ROWS", "Region")
    d.choose("ID_CX_COLS", "Goods", 1)
    d.choose("ID_CX_VALUES", "Sold", 2)
    d.ok()
    s.wait("Crosstab1", "Total")
    s.settle()
    # Another number, and the table once more.
    s.menu("s", "p")
    s.wait("Sheet1", "Goods")
    s.settle()
    cell(w, "C2")
    entry(w, "130")
    s.menu("s", "e")
    s.wait("Crosstab1")
    s.settle()
    s.menu("d", "i", "a")
    s.settle()
    s.wait("650")
    w.save(what="sales.gc")

    def check(files):
        got = [r[:5] for r in gc_read(w, files["sales.gc"], "Crosstab1") if any(r)]
        differ(got, [["Region", "bread", "milk", "tea", "Total"], ["North", "160", "80", "", "240"],
                     ["South", "200", "50", "25", "275"], ["West", "60", "", "75", "135"],
                     ["Total", "420", "130", "100", "650"]], "rows of the crosstab")
    w.evening(check)


@V4.step("prices from another workbook", "CA-25", full="links to other workbooks")
def _(w):
    s = w.s
    w.new("Calc", "READY")
    entry(w, "bread")
    entry(w, "=[prices.gc]Sheet1!B2*100")
    s.wait("300")
    w.save("plan.gc")
    w.open("prices.gc", "READY")
    cell(w, "B2")
    entry(w, "4")
    w.save(what="prices.gc")
    w.open("plan.gc", "READY")
    s.menu("d", "i", "r")
    s.wait("400")
    w.save(what="plan.gc")

    def check(files):
        need(gc_read(w, files["plan.gc"])[1][0] == "400", "the link was not followed: %r" % gc_read(w, files["plan.gc"]))
    w.evening(check)


@V4.step("how large a loan can it be?", "CA-24", full="goal seek and what-if tables")
def _(w):
    s = w.s
    w.new("Calc", "READY")
    for at, text in (("A1", "Loan"), ("B1", "10000"), ("A2", "Rate"), ("B2", "0.06"), ("A3", "Years"), ("B3", "5"),
                     ("A4", "Pay"), ("B4", "=-PMT(B2/12,B3*12,B1)"), ("E6", "=B4"), ("D7", "0.04"),
                     ("D8", "0.05"), ("D9", "0.06")):
        cell(w, at)
        entry(w, text)
    cell(w, "D6:E9")
    s.menu("d", "i", "w")
    d = w.dlg("DLG_CX_WHAT")
    d.fill("ID_CX_DOWN", "B2")
    d.ok()
    s.wait("184.16", "188.71", "193.32")
    s.settle()
    s.menu("d", "i", "g")
    d = w.dlg("DLG_CX_GOAL")
    d.fill("ID_CX_TARGET", "B4")
    d.fill("ID_CX_GOAL", "150")
    d.fill("ID_CX_INPUT", "B1")
    s.key("Enter")
    s.wait("the result is 150.", "Put it into the cell?")
    s.settle()
    s.key("y")
    s.wait(Gone("Put it into the cell?"), "7758.8")
    s.settle()
    w.save("loan.gc")

    def check(files):
        got = gc_read(w, files["loan.gc"])

        def pay(rate, loan):
            r = rate / 12
            return loan * r / (1 - (1 + r) ** -60)
        need(abs(pay(0.06, float(got[0][1])) - 150) < 1e-4 and abs(float(got[3][1]) - 150) < 1e-4,
             "the loan is %r and its payment %r" % (got[0], got[3]))
        for i, rate in ((6, 0.04), (7, 0.05), (8, 0.06)):
            need(abs(float(got[i][4]) - pay(rate, 10000)) < 0.001, "the table has %r" % got[i])
    w.evening(check)


@V4.step("one formula for many cells, and small charts", "CA-26 CA-27", full="array formulas and small charts")
def _(w):
    s = w.s
    sales(w)
    cell(w, "A1")
    while not s.sees("Goods"):
        s.menu("s", "p")
        s.settle()
    cell(w, "D2:D9")
    s.type("=C2:C9*2")
    s.key("Alt+Enter")
    s.wait("{=C2:C9*2}")
    s.settle()
    cell(w, "D4")
    s.type("5")
    s.key("Enter")
    s.wait("part of an array formula")
    w.ok()
    s.key("Esc")
    s.settle()
    if not s.sees("READY"):
        s.key("Esc")
    s.wait("READY")
    s.settle()
    cell(w, "F2")
    s.type("=SUM(C2:C9*D2:D9)")
    s.key("Alt+Enter")
    s.wait(str(2 * sum(n * n for n in (130, 80, 200, 50, 30, 75, 25, 60))))
    s.settle()
    cell(w, "F4")
    entry(w, "=SPARK(C2:C9,8)")
    s.settle()
    row = s.screen.row(s.screen.find("    4 South"))
    need(len(set(row[56:66].strip())) >= 3, "there is no small chart in %r" % row)
    w.save(what="sales.gc")

    def check(files):
        got = gc_read(w, files["sales.gc"])
        need([r[3] for r in got[1:9]] == [str(2 * n) for n in (130, 80, 200, 50, 30, 75, 25, 60)],
             "the array is %r" % got)
    w.evening(check)


@V4.step("files of other programs", "CA-19 CA-10", full="files of 1-2-3, Multiplan, dBase and sc")
def _(w):
    s = w.s
    s.key("Ctrl+O")
    w.file_dialog("costs.sc", "READY", "Light", "435.5")
    for kind in ("WK1", "SLK", "DBF", "TSV"):
        s.menu("f", "e")
        d = w.dlg("DLG_CA_EXPORT")
        d.radio("ID_CA_X_" + kind)
        s.key("Enter")
        w.file_dialog("costs." + kind.lower(), "Saved costs." + kind.lower())
    s.key("Ctrl+F4")
    s.settle()
    for kind in ("wk1", "slk", "dbf", "tsv"):
        s.key("Ctrl+O")
        w.file_dialog("costs." + kind, "READY", "Light", "435.5")
        cell(w, "B3")
        need(("=SUM(B1:B2)" in s.screen.row(2)) == (kind in ("wk1", "slk")),
             "B3 of the %s file is %r" % (kind, s.screen.row(2)))
        s.key("Ctrl+F4")
        s.settle()
        need(not s.sees("Save the changes"), "a file that was only read is to be saved")

    def check(files):
        need(files["costs.wk1"][:6] == b"\0\0\2\0\x06\x04", "no WK1 file: %r" % files["costs.wk1"][:20])
        need(files["costs.slk"].startswith(b"ID;"), "no SYLK file")
        need(files["costs.dbf"][0] == 3 and files["costs.dbf"][4] == 2, "no dBase file with two records")
        need(files["costs.tsv"].replace(b"\r", b"") == b"Rent\t400\nLight\t35.5\nTotal\t435.5\n", "TSV: %r" % files["costs.tsv"])
    w.evening(check)


@V4.step("a table with tabs", "CA-10")
def _(w):
    s = w.s
    w.new("Calc", "READY")
    for row in (("Rent", "400"), ("Light", "35.5")):
        entry(w, row[0], "Tab")
        entry(w, row[1])
        s.key("Left")
        s.settle()
    s.menu("f", "e")
    d = w.dlg("DLG_CA_EXPORT")
    d.radio("ID_CA_X_TSV")
    s.key("Enter")
    w.file_dialog("two.tsv", "Saved two.tsv")
    s.key("Ctrl+O")
    w.file_dialog("two.tsv", "READY", "Light", "35.5")

    def check(files):
        need(files["two.tsv"].replace(b"\r", b"") == b"Rent\t400\nLight\t35.5\n", "TSV: %r" % files["two.tsv"])
    w.evening(check)


@V4.step("with the keys of 1-2-3", "CA-20 TK-12")
def _(w):
    s = w.s
    w.home()
    s.key("Alt+c")
    d = w.dlg("DLG_SETTINGS")
    d.choose("ID_SET_KEYS", "lotus", 4)
    d.ok()
    w.new("Calc", "READY")
    for t in ("one", "two", "three"):
        entry(w, t)
    cell(w, "A2")
    s.type("/")
    s.wait("Worksheet", "Range", "Copy", "Move", "File")
    s.settle()
    s.type("W")
    s.wait("Insert", "Delete", "Column")
    s.settle()
    s.type("I")
    s.settle()
    s.type("R")
    s.wait("For this range:")
    s.settle()
    s.key("Enter")
    s.wait(Gone("For this range:"))
    s.settle()
    s.type("/")
    s.wait("Worksheet")
    s.settle()
    s.key("Esc")
    s.wait("READY", Gone("Worksheet"))
    cell(w, "B1")
    entry(w, "1234.5")
    cell(w, "B1")
    s.type("/")
    s.wait("Worksheet")
    for c in "RFC":
        s.settle()
        s.type(c)
    s.settle(1.0)
    s.key("Enter")                      # the range
    s.wait("$1,234.50", "READY")
    w.save("lotus.gc")

    def check(files):
        got = [r[0] for r in gc_read(w, files["lotus.gc"])]
        need(got[:4] == ["one", "", "two", "three"], "/WIR gives %r" % got)
    w.evening(check)


# ================================================================ 5

# The machines of the rig have no print spooler, and the one here is nobody's
# to play with: these two scripts stand for lpq and lprm.
JOBS = b"""prn is ready and printing
Rank    Owner      Job  Files                                 Total Size
active  mary       11   minutes.ps                            20480 bytes
1st     chris      12   letter.ps                             1024 bytes
2nd     root       13   list.ps                               2048 bytes
"""
CANCEL = b"""grep -v " $1 " jobs > jobs.new
mv jobs.new jobs
echo "$1" >> cancelled
"""


def two_files(build, target):
    data = ledger_files(build, target)["ledger.csv"]
    book = gus(build, ["calc", "--import", "csv", "--export", "gc"], data)
    more = {"shared.gc": book, "shared.gcl": b"gus-lock 1 mary office 1 %d\n" % (when(1) - 3600)} \
        if target == "dos" else {"jobs": JOBS, "cancel.sh": CANCEL}
    return dict(settings(target, "print.list=cat jobs", "print.cancel=sh cancel.sh %j"),
                **dict(more, **{"ledger.gc": book}))


V5 = Vignette(5, "Two at the same workbook", two_files)


def file_list(w, name):
    """The file manager, with that file highlighted."""
    s = w.s
    w.home()
    s.palette("desk.files", "File Manager")
    s.settle()
    for _ in range(12):
        if s.screen.row(s.screen.y)[s.screen.x:].startswith(name) or s.term == "dos" and _ == 1:
            break
        s.type(name[0])
        s.settle()


@V5.step("the second one can read, and has a copy", "CA-11 DK-12", full="a second session: a DOS machine has one")
def _(w):
    from g2vigc import second
    a = w.s
    ledger(w)
    cell(w, "D2")
    entry(w, "58")
    w.save(what="ledger.gc")
    cell(w, "D3")
    entry(w, "1000")                    # not saved
    b = second(w)
    try:
        b.wait("GUS Desk", "Files", secs=120)
        b.settle()
        w.s = b
        b.key("Ctrl+O")
        w.file_dialog("ledger.gc", "is being changed by", "since 2027-01-04 08:0", "You can read it")
        w.ok()
        b.wait("(read only)", "58", "94", Gone("1000"))
        b.settle()
        cell(w, "D4")
        b.type("5")
        b.wait("open for reading only", what=False)
        b.settle()
        b.key("Ctrl+W")
        b.wait(" Error ", "Cannot save ledger.gc:", "has it open", "since 2027-01-04 08:0")
        w.ok()
        b.settle()
        b.menu("f", "a")
        b.wait("Save As", "File name")
        b.settle()
        w.file_dialog("mine.gc", w.titled("mine.gc"))
        cell(w, "D4")
        entry(w, "7")
        w.save(what="mine.gc")
        # The lock of one who is at work cannot be taken.
        file_list(w, "ledger.gc")
        b.menu("f", "l")
        b.wait("ledger.gc is open for changing by", "2027-01-04 08:0", "cannot be taken over")
        w.ok()
        # The first one closes it: now it is the second one's turn.
        a.key("Ctrl+W")
        a.wait("Saved ledger.gc", what=False)
        a.key("Ctrl+F4")
        a.wait(Gone("ledger.gc ###"), what=False)
        a.settle()
        w.open("ledger.gc", "READY", "1000")
        need(not b.sees("read only"), "it is still for reading only")
        cell(w, "D5")
        entry(w, "8")
        w.save(what="ledger.gc")
        b.key("Alt+x")
        for _ in range(20):
            b.settle(0.5)
            if b.sees("Save the changes"):
                b.key("n")
        raise Bad("the second session does not end:\n%s" % b.screen)
    except Died:
        pass
    finally:
        w.s = a
        if w.m.name == "host":
            b.line.kill()
            b.line.close()
        else:
            w.m.line = a.line

    def check(files):
        first, copy = gc_read(w, files["ledger.gc"]), gc_read(w, files["mine.gc"])
        need([r[3] for r in first[1:5]] == ["58", "1000", "131", "8"], "ledger.gc has %r" % first[1:5])
        need([r[3] for r in copy[1:5]] == ["58", "94", "7", "168"], "mine.gc has %r" % copy[1:5])
    w.evening(check)


@V5.step("the machine went off, and the lock stayed", "DK-12 CA-11")
def _(w):
    s = w.s
    ledger(w)
    cell(w, "F2")
    entry(w, "77")
    w.save(what="ledger.gc")
    entry(w, "78")
    s.settle(3.0)
    w.cut(600)
    w.first()
    s = w.s
    s.key("Ctrl+O")                     # the lock of a session that is gone does not count
    w.file_dialog("ledger.gc", "GUS ended without saving ledger.gc.", "1 change")
    w.ok()
    s.wait("77", "78", "READY")
    need(not s.sees("read only"), "it is still for reading only")
    w.save(what="ledger.gc")

    def check(files):
        got = gc_read(w, files["ledger.gc"])
        need([got[1][5], got[2][5]] == ["77", "78"], "F2 and F3 are %r and %r" % (got[1], got[2]))
        need(not [f for f in files if re.search(r"ledger\.(gl|gc\.lk|lck)$", f)], "a lock stayed: %r" % sorted(files))
    w.evening(check)


@V5.step("the lock of another machine", "DK-12")
def _(w):
    s = w.s
    if w.m.name != "dos":
        raise Skip("a lock that must be taken over: on Unix it ends with its session, whichever way that ends")
    s.key("Ctrl+O")                     # on a disk that two machines share
    w.file_dialog("shared.gc", "is being changed by", "mary on office, since 2027-01-04 07:00")
    w.ok()
    s.wait("(read only)")
    s.settle()
    s.key("Ctrl+F4")
    s.settle()
    file_list(w, "SHARED.GC")
    s.menu("f", "l")
    s.wait("SHARED.GC is locked by", "mary on office", "since 2027-01-04 07:00", "Take it over?")
    s.settle()
    s.key("y")
    s.wait(Gone("Take it over?"))
    s.settle()
    w.open("shared.gc", "READY", Gone("read only"))
    cell(w, "D2")
    entry(w, "1")
    w.save(what="shared.gc")

    def check(files):
        need(gc_read(w, files["shared.gc"])[1][3] == "1" and "shared.gcl" not in files, "the lock was not taken")
    w.evening(check)


@V5.step("what waits for the printer", "DK-9")
def _(w):
    s = w.s
    w.home()
    s.palette("desk.queue")
    d = w.dlg("DLG_QUEUE")
    if w.m.name == "dos":
        s.wait("Jobs of this session. DOS has no print spooler.")
        d.close()
        raise Skip("the jobs of the system: DOS has no print spooler, and the dialog says so")
    s.wait("prn is ready and printing", "minutes.ps", "20480", "letter.ps", "list.ps")
    s.settle()
    mine, name = ("list.ps", "13") if w.m.name == "cmmc" else ("letter.ps", "12")
    d.press("ID_PQ_CANCEL", "Cancel job 11, minutes.ps?" if w.m.name == "cmmc" else "This job belongs to mary.")
    if w.m.name == "cmmc":              # root cancels everybody's
        s.settle()
        s.key("n")
        s.wait(Gone("Cancel job 11"))
        s.settle()
    else:
        w.ok()
    s.settle()
    d.line("ID_PQ_LIST", mine)
    d.press("ID_PQ_CANCEL", "Cancel job %s, %s?" % (name, mine))
    s.settle()
    s.key("y")
    s.wait(Gone(mine), "minutes.ps")
    s.settle()
    d.close()

    def check(files):
        need(files["cancelled"].decode().split() == [name], "cancelled: %r" % files["cancelled"])
    w.evening(check)


# ================================================================ 6

WORK = ("The internationalization of the documentation needs considerable organization, and the representatives of "
        "the municipality recommended a comprehensive investigation of the waterworks before the reconstruction. ")
PUMPS = "%gus write 1\n%title Pumps\n@h1 Pumps\n@p The village has had three pumps.\n@h2 The new pump\n" \
    "@p It is to stand by the mill. AVATAR WAVY TAVERN is what the plate says.\n@h2 The old pump\n@p It broke in the winter.\n" \
    "@h1 The first pump\n@p Nobody knows who built it.\n"
MILLS = "%gus write 1\n%title Mills\n@h1 Mills\n@p Mills need water.\n" + "@p %s\n" % (WORK * 6) * 8 + \
    "@h2 The wheel\n@p The wheel turns.\n"
PICTURE = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "print", "picture.eps"), "rb").read()

V6 = Vignette(6, "A book about pumps", lambda build, target: dict(settings(target), **{
    "pumps.gw": PUMPS.encode(), "mills.gw": MILLS.encode(), "pic.eps": PICTURE,
    "book.gw": b"%gus write 1\n%title Pumps and Mills\n%author Ann Miller\n@title Pumps and Mills\n@p A book for the village.\n"}))


def last_line(w):
    """Write: to the end of the document."""
    w.s.key("Ctrl+End")
    w.s.settle()


def insert(w, letter, text):
    """What Insert in the Format menu asks a text for."""
    s = w.s
    s.menu("t", "i", letter)
    s.wait("Cancel >")
    s.settle()
    s.type(text)
    s.key("Enter")
    s.wait(Gone("Cancel >"))
    s.settle()


def boxes(pdf, d, name):
    """The words of a PDF file by pages: [(text, x0, y0, x1, y1)]."""
    path = os.path.join(d, name)
    with open(path, "wb") as f:
        f.write(pdf)
    out = subprocess.run(["pdftotext", "-bbox", path, "-"], stdout=subprocess.PIPE, check=True).stdout.decode()
    return [[(html.unescape(m[4]),) + tuple(float(x) for x in m[:4]) for m in re.findall(
        r'<word xMin="(.*?)" yMin="(.*?)" xMax="(.*?)" yMax="(.*?)">(.*?)</word>', page)]
        for page in out.split("<page ")[1:]]


@V6.step("the chapter on pumps gets another order", "WR-17")
def _(w):
    s = w.s
    w.open("pumps.gw", "Nobody knows")
    s.key("Ctrl+Home")
    s.settle()
    s.menu("v", "t")
    s.wait("Outline:", Gone("Nobody knows"), Gone("three pumps"))
    s.settle()

    def order(*want):
        """The headings as they show; those one level lower have a blank before them here."""
        def now(scr=None):
            rows = [s.screen.row(y).strip("|#^v\u2502\u2588\u2592\u2191\u2193") for y in range(2, 8)]
            left = {r.strip(" -+"): len(r) - len(r.lstrip(" -+")) for r in rows if r.strip()}
            return [" " * (x > min(left.values())) + r for r, x in left.items()]
        try:
            s.wait(lambda scr: now() == list(want), what=False, secs=20)
        except Stuck:
            raise Bad("the outline is %r, not %r" % (now(), list(want)))
        s.settle()
    order("Pumps", " The new pump", " The old pump", "The first pump")
    s.type("-")                         # hides what is under Pumps
    order("Pumps", "The first pump")
    need("+" in s.screen.row(2), "no + before what hides something:\n%s" % s.screen)
    s.type("+")
    order("Pumps", " The new pump", " The old pump", "The first pump")
    s.key("Down", "Down")
    s.settle()
    s.send(b"\x1b[1;5A" if s.term != "vt100" else b"\x1b{", "the part up")
    order("Pumps", " The old pump", " The new pump", "The first pump")
    s.key("Down", "Down")
    s.settle()
    s.key("Tab")
    order("Pumps", " The old pump", " The new pump", " The first pump")
    s.key("Enter")
    s.wait("Nobody knows")
    s.settle()
    w.save(what="pumps.gw")

    def check(files):
        got = [(st, t) for st, t in gw_read(files["pumps.gw"]) if t]
        want = [("h1", "Pumps"), ("p", "The village ha"), ("h2", "The old pump"), ("p", "It broke in th"),
                ("h2", "The new pump"), ("p", "It is to stand"), ("h2", "The first pump"), ("p", "Nobody knows w")]
        got = [x for x in got if x[0] in ("h1", "h2", "p")]
        need(len(got) == 8 and all(a == b and t.startswith(x) for (a, t), (b, x) in zip(got, want)), "the text is %r" % got)
    w.evening(check)


@V6.step("footnotes, references and words for the index", "WR-16 WR-18 WR-33")
def _(w):
    s = w.s
    w.open("pumps.gw", "Nobody knows")
    w.find("winter")
    s.key("Right")
    s.settle()
    insert(w, "f", "That of 1987.")
    w.find("mill")
    s.menu("t", "i", "e")
    s.wait("Index Entry")
    s.settle()
    s.key("Enter")
    s.wait(Gone("Index Entry"))
    s.settle()
    w.find("AVATAR")
    insert(w, "e", "Pumps:Plate")
    w.find("built it.")
    s.key("Right")
    s.settle()
    insert(w, "b", "builder")
    s.type(" More under ")
    s.settle()
    s.menu("t", "i", "r")
    d = w.dlg("DLG_WR_REF")
    d.line("ID_WR_REFS", "The old pump")
    d.radio("ID_WR_REF_BOTH")
    d.press("IDOK")
    s.type(". Written on ")
    s.settle()
    s.menu("t", "i", "d")
    s.settle()
    s.type(" by ")
    s.settle()
    s.menu("t", "i", "a")
    s.settle()
    s.type(".")
    s.settle()
    w.save(what="pumps.gw")

    def check(files):
        text = files["pumps.gw"].decode()
        for x in ("\\fn{That of 1987.}", "\\f{xe mill}", "\\f{xe Pumps:Plate}", "\\f{bm builder}", "\\f{ref ",
                  "\\f{pageref ", "\\f{date}", "\\f{author}"):
            need(x in text, "%s is missing in %r" % (x, text[-900:]))
    w.evening(check)


@V6.step("the chapter on mills in two columns", "WR-23 PR-13", full="section breaks cannot be edited")
def _(w):
    s = w.s
    w.open("mills.gw", "Mills need water.")
    w.find("The internationalization")
    s.key("Left")
    s.settle()
    s.menu("t", "i", "s")
    d = w.dlg("DLG_WR_SECTION")
    d.choose("ID_WR_S_START", "same page", 1)
    d.fill("ID_WR_S_COLS", "2")
    d.mark("ID_WR_S_LINE")
    d.ok()
    w.find("The wheel turns.")
    s.menu("t", "k")
    s.settle()
    w.save(what="mills.gw")

    def check(files):
        text = files["mills.gw"].decode()
        need(re.search(r"(?m)^@section .*cols=2.*line=", text), "no section with two columns: %r" % text[:300])
        need(re.search(r"(?m)^@p\S*[:,+]kn\S* The wheel turns", text), "not kept with the next one: %r" % text[-100:])
    w.evening(check)


@V6.step("a picture of the pump", "WR-30", full="pictures cannot be put in")
def _(w):
    s = w.s
    w.open("pumps.gw", "Nobody knows")
    w.find("what the plate says.")
    s.key("Right")
    s.settle()
    s.menu("t", "i", "c")
    d = w.dlg("DLG_WR_IMAGE")
    d.fill("ID_WR_I_FILE", "pic.eps")
    d.fill("ID_WR_I_WIDTH", "60mm")
    d.ok()
    s.wait("pic.eps")                   # a line in its place
    w.save(what="pumps.gw")


@V6.step("the pages: headers, hyphens and kerning", "WR-29 PR-15 PR-16 PR-11")
def _(w):
    s = w.s
    for name in ("book.gw", "mills.gw"):
        w.open(name)
        s.settle()
        s.menu("f", "u")
        d = w.dlg("DLG_WR_SETUP")
        d.fill("ID_WR_H_LEFT", "&t")
        d.fill("ID_WR_F_MID", "&p of &P")
        d.mark("ID_WR_HYPHEN")
        d.mark("ID_WR_KERN")
        d.ok()
        w.save(what=name)


@V6.step("the book is put together", "WR-31 PR-11 PR-13 PR-17 PR-18 PR-19 WR-18 WR-33", full="books of several files")
def _(w):
    s = w.s
    w.open("book.gw", "A book for the village.")
    last_line(w)
    s.menu("t", "i", "o")
    s.settle()
    last_line(w)
    w.bar("l", "d", "b")
    d = w.dlg("DLG_WR_BOOK")
    for name in ("mills.gw", "pumps.gw"):
        d.press("ID_WR_BK_ADD", "File name")
        w.file_dialog(name, name)
    d.line("ID_WR_BK_LIST", "pumps.gw")
    d.press("ID_WR_BK_UP", lambda scr: True)
    d.close()
    last_line(w)
    s.menu("t", "i", "x")
    s.settle()
    w.save(what="book.gw")
    for kind, name in (("PDF", "book.pdf"), ("PS", "book.ps")):
        s.menu("f", "e")
        d = w.dlg("DLG_WR_EXPORT")
        d.radio("ID_WR_X_" + kind)
        s.key("Enter")
        w.file_dialog(name)
        s.wait(lambda scr: "ook." + kind.lower() in scr.row(scr.rows - 1), what=False, secs=300)
        s.settle()
    w.evening(check_book, w.m.build)


def book_pdf(build, files):
    """The same book by the command line, without kerning: to compare with."""
    more = {n: files[n] for n in ("mills.gw", "pumps.gw", "pic.eps")}
    return gus(build, ["write", "--export", "pdf"], files["book.gw"].replace(b" kern", b""), more)


def check_book(files, build):
    pdf = files["book.pdf"]
    need(b"/FlateDecode" in pdf, "the streams of the PDF file are not compressed")
    with tempfile.TemporaryDirectory(dir=build) as d:
        pages = boxes(pdf, d, "book.pdf")
        plain = boxes(book_pdf(build, files), d, "plain.pdf")
        r = subprocess.run(["qpdf", "--qdf", "--object-streams=disable", os.path.join(d, "book.pdf"), "-"],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        need(r.returncode == 0, "qpdf: %r" % r.stdout[-300:])
        qdf = r.stdout
        with open(os.path.join(d, "book.ps"), "wb") as f:
            f.write(files["book.ps"])
        gs = subprocess.run(["gs", "-q", "-dNOPAUSE", "-dBATCH", "-sDEVICE=nullpage", os.path.join(d, "book.ps")],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        need(gs.returncode == 0 and not gs.stdout, "Ghostscript: %r" % gs.stdout[-300:])
    text = [" ".join(x[0] for x in p) for p in pages]
    first = " ".join(b[0] for b in sorted(pages[0], key=lambda b: (round(b[2]), b[1])))      # line by line
    n = len(pages)
    # Page numbers, contents, the index and references: all of the whole book.
    for i, p in enumerate(text):
        need("%d of %d" % (i + 1, n) in p and p.startswith("Pumps and Mills"), "page %d is %r" % (i + 1, p[:200]))
    at = {h: next((i + 1 for i in range(1, n) if h in text[i]), 0) for h in (
        "The old pump It broke", "Mills Mills need", "The wheel The wheel")}
    for h, title in (("The old pump It broke", "The old pump"), ("Mills Mills need", "Mills"),
                     ("The wheel The wheel", "The wheel")):
        need(re.search(r"%s [. ]*%d\b" % (title, at[h]), first) and at[h], "contents: %s is on page %d, not as in %r" % (
            title, at[h], first))
    pump = at["The old pump It broke"]
    need("More under The old pump" in text[pump - 1] and re.search(
        r"The old pump\W+(on )?(page )?%d\W" % pump, text[pump - 1].split("More under ")[1]),
         "the reference is wrong: %r" % text[pump - 1])
    need("Written on 2027-01-04 by Ann Miller." in text[pump - 1], "date and author: %r" % text[pump - 1])
    need(re.search(r"\bmill\W+%d\b" % pump, text[-1]) and re.search(r"Plate\W+%d\b" % pump, text[-1]),
         "the index is %r" % text[-1])
    # The footnote stands below all of the text, and above the footer.
    page = pages[pump - 1]
    y = {x: max(b[2] for b in page if b[0] == x) for x in ("1987.", "Miller.", "of")}
    need(y["Miller."] < y["1987."] < y["of"], "the footnote is not at the bottom: %r" % y)
    # Two columns, and divided words in them.
    col = [b for b in pages[at["Mills Mills need"] - 1] if b[0] in ("internationalization", "documentation")]
    need(min(b[1] for b in col) < 150 and max(b[1] for b in col) > 300, "there are no two columns: %r" % col)
    need(sum(b[0].endswith("-") for p in pages for b in p) > 5, "no words are divided")
    # Kerning: AVATAR is narrower than without.
    wide = [next(b[3] - b[1] for p in x for b in p if b[0] == "AVATAR") for x in (pages, plain)]
    need(wide[0] < wide[1] - 0.5, "AVATAR is %.1f pt wide, and %.1f without kerning" % tuple(wide))
    # The outline and the links of the PDF file.
    titles = [x.decode() for x in re.findall(rb"/Title \((.*?)\)", qdf)]
    for x in ("Pumps", "The old pump", "The new pump", "The first pump", "Mills", "The wheel"):
        need(x in titles, "%s is not in the outline %r" % (x, titles))
    links = len(re.findall(rb"/Subtype /Link", qdf))
    need(links >= 7, "%d links, but the contents have 6 lines and there is a reference" % links)
    # The picture: itself in PostScript, its name in a frame in PDF.
    need(b"INSIDE THE PICTURE" in files["book.ps"], "the picture is not in the PostScript file")
    need("pic.eps" in text[pump - 1], "no frame with the name of the picture")


@V6.step("the chapter on two dot matrix printers", "PR-20 WR-16 WR-18")
def _(w):
    s = w.s
    w.open("pumps.gw", "Nobody knows")
    for kind in ("FX", "LQ"):
        s.key("Right")                  # the message of the last job goes
        s.wait(lambda scr: not re.search(r"[Pp]rint", scr.row(scr.rows - 1)), what=False, secs=300)
        s.settle()
        s.key("Ctrl+P")
        d = w.dlg("DLG_WR_PRINT")
        d.radio("ID_WR_AS_" + kind)
        if s.term == "dos":
            d.fill("ID_WR_PRINTER", kind + ".OUT")
        s.key("Enter")
        s.wait(d.down, what=False)
        s.wait(lambda scr: re.search(r"[Pp]rinted", scr.row(scr.rows - 1)), what=False, secs=300)
        s.settle()
        if s.term != "dos":
            s.palette("desk.run")
            s.wait("Cancel >")
            s.settle()
            s.type("mv lp.out %s.out" % kind.lower())
            s.key("Enter")
            s.wait(lambda scr: re.search(r"[Pp]ress|key", screen_text(scr)), what=False)
            s.settle()
            s.key("Enter")
            s.wait("Nobody knows")
            s.settle()

    def check(files, build):
        with tempfile.TemporaryDirectory(dir=build) as d:
            for kind in ("fx", "lq"):
                path = os.path.join(d, kind)
                with open(path, "wb") as f:
                    f.write(files[kind + ".out"])
                r = subprocess.run([sys.executable, os.path.join(TOP, "tests", "print", "escp.py"), path, "1"],
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                text = r.stdout.decode()
                need(r.returncode == 0, kind + ": " + text)
                for x in ("The old pump", "AVATAR", "That of 1987.", "2027-01-04", "Ann Miller"):
                    need(x in text, "%s is not on the paper of the %s:\n%s" % (x, kind, text))
    w.evening(check, w.m.build)

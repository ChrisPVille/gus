"""g2data.py -- what the user of gate G2 works with: the text of the report, the
numbers of the budget, contacts, tasks. All of it is made from the lists below,
so it is the same in every run.
"""
import csv, datetime, io, math
from decimal import Decimal, getcontext

MONDAY = datetime.datetime(2027, 1, 4)

SENTENCES = """
The station stands at the lower end of the valley and lifts water to the upper town.
Two pumps work by day and one of them by night, and a third is kept ready.
The oldest machine was built by the town itself and has run for more than forty years.
Its bearings were renewed twice, and the shaft was turned again after the great flood.
We looked at every valve, wrote down its age, and tried it under full pressure.
Most of them close well, but four let water pass and should be changed this year.
The motors are sound, although their cables no longer meet the rules of the county.
Oil was found below the second pump, and the floor around it has to be cleaned.
The people who work here know the machines by their sound and repair much themselves.
A new man needs about a year before he can be left alone with the station at night.
The roof keeps the rain out, but the windows on the west side do not.
Water from the hill enters the cellar in spring and stands there for several weeks.
The meter at the gate has not been checked since it was put in.
According to the book the station lifted more water last year than in any year before.
In August the tank was empty for three nights, and the upper town had no water.
A larger tank would be cheaper than a fourth pump and would need no power at all.
The price of power has doubled within ten years and is now the largest cost.
If the pumps ran at night and the tank were larger, the bill would fall by a third.
Spare parts for the first pump can no longer be bought and have to be made by hand.
The smith in Mill Road has the drawings and can deliver a wheel within two weeks.
We propose to replace the first pump and to keep the other two as they are.
The work can be done in the autumn, when the upper town needs less water.
During the change one pump has to carry the load alone, which it did well in our trial.
The county pays a part of the cost if the plans are sent in before the end of March.
Nobody was hurt in the station last year, and the first aid box is complete.
The lamps in the yard should burn all night, as the path to the river is steep.
""".strip().split("\n")

HEADINGS = ("Summary", "The Station Today", "The Pumps", "Valves and Pipes", "Power",
            "The Building", "The People", "Water for the Upper Town", "What It Costs",
            "What We Propose", "The Next Steps")


def paragraph(n, count=5):
    """Paragraph number n of the report: some of the sentences, a number in each,
    so that no two paragraphs are alike."""
    got = [SENTENCES[(n * 7 + k * 3) % len(SENTENCES)] for k in range(count)]
    return "Point %d. " % n + " ".join(got)


def appendix():
    """The appendix comes from a colleague as a Markdown file."""
    out = []
    for part in range(1, 7):
        out += ["## Visit %d" % part, ""]
        for k in range(5):
            out += [paragraph(100 + part * 10 + k, 6), ""]
        out += ["- pressure %d bar" % (part + 3), "- flow %d litres a second" % (part * 11), ""]
    return ("# Appendix\n\n" + "\n".join(out)).encode()


def appendix_paragraphs():
    """The same as (style, text)."""
    got = []
    for line in appendix().decode().split("\n"):
        if line:
            for mark, style in (("## ", "h2"), ("# ", "h1"), ("- ", "li"), ("", "p")):
                if line.startswith(mark):
                    got.append((style, line[len(mark):]))
                    break
    return got


# ---- contacts: 100 as vCards, 100 as a table ----
LAST = "Abbott Baker Carter Dixon Ellis Foster Grant Harris Irving Jacobs Keller Lawson Mason " \
       "Norton Olsen Parker Quinn Rogers Sutton Turner Underwood Vaughan Walker Young Zimmer".split()
FIRST = "Alice Bruno Clara David Emma Frank Grace Henry".split()
TOWNS = "Ashford Brookfield Camden Dalton".split()
STREETS = "Mill Road;High Street;Station Road;Church Lane;Park Avenue".split(";")
BDAY = {"name": "Foster", "given": "Clara", "date": "1970-01-06"}     # Wednesday of the week


def contacts():
    """200 of them: dicts with the fields of Cards."""
    got = []
    for i in range(200):
        last, first = LAST[i % 25], FIRST[i // 25]
        c = {"name": last, "given": first,
             "org": "%s Works" % LAST[(i * 3 + 1) % 25] if i % 4 == 0 else "",
             "phone": "555-%04d" % (1000 + i * 37), "street": "%d %s" % (i + 1, STREETS[i % 5]),
             "email": "%s.%s@%s.example" % (first.lower(), last.lower(), TOWNS[i % 4].lower()),
             "city": TOWNS[i % 4], "postcode": "%05d" % (12000 + i),
             "bday": "%d-%02d-%02d" % (1940 + i % 50, 2 + i % 11, 1 + i % 28) if i % 5 == 0 else "",
             "cat": ("customer", "supplier", "town")[i % 3]}
        if (last, first) == (BDAY["name"], BDAY["given"]):
            c["bday"] = BDAY["date"]
        got.append(c)
    return got


def vcards():
    out = []
    for c in contacts()[:100]:
        out += ["BEGIN:VCARD", "VERSION:3.0", "N:%s;%s;;;" % (c["name"], c["given"]),
                "FN:%s %s" % (c["given"], c["name"])]
        if c["org"]:
            out.append("ORG:" + c["org"])
        out += ["TEL;TYPE=WORK,VOICE:" + c["phone"], "EMAIL:" + c["email"],
                "ADR;TYPE=WORK:;;%s;%s;;%s;" % (c["street"], c["city"], c["postcode"])]
        if c["bday"]:
            out.append("BDAY:" + c["bday"])
        out += ["CATEGORIES:" + c["cat"], "END:VCARD"]
    return ("\r\n".join(out) + "\r\n").encode()


def contacts_csv():
    f = io.StringIO()
    w = csv.writer(f, lineterminator="\r\n")
    w.writerow(["Last name", "First name", "Company", "Phone", "Street", "City", "Postcode",
                "E-mail", "Birthday", "Categories"])
    for c in contacts()[100:]:
        w.writerow([c[k] for k in ("name", "given", "org", "phone", "street", "city", "postcode",
                                   "email", "bday", "cat")])
    return f.getvalue().encode()


# ---- the project: 40 tasks from a colleague's table, 20 typed ----
STAGES = ("Survey", "Orders", "Building", "Trial")


def project():
    """(title, due, list) of the imported ones."""
    got = []
    for i in range(40):
        due = MONDAY.date() + datetime.timedelta(days=2 + i)
        got.append(("%s step %d" % (STAGES[i // 10], i % 10 + 1), due.isoformat(), "Station"))
    return got


def project_csv():
    return ("Title,Due,List\r\n" + "".join("%s,%s,%s\r\n" % t for t in project())).encode()


# ---- the calendar of the team, as another program writes it ----
def team_ics():
    ev = []
    for i in range(12):
        d = MONDAY.date() + datetime.timedelta(days=i * 2 + 1)
        ev.append("BEGIN:VEVENT\r\nUID:team-%d@county.example\r\nDTSTAMP:20270101T000000Z\r\n"
                  "DTSTART:%sT%02d0000\r\nDTEND:%sT%02d3000\r\nSUMMARY:Team call %d\r\n"
                  "LOCATION:Room %d\r\nEND:VEVENT\r\n" % (
                      i, d.strftime("%Y%m%d"), 13 + i % 4, d.strftime("%Y%m%d"), 13 + i % 4, i + 1, i % 3 + 1))
    ev.append("BEGIN:VEVENT\r\nUID:rota@county.example\r\nDTSTAMP:20270101T000000Z\r\n"
              "DTSTART;VALUE=DATE:20270108\r\nRRULE:FREQ=WEEKLY;COUNT=4\r\nSUMMARY:Rota day\r\n"
              "END:VEVENT\r\n")
    return ("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//county//cal//EN\r\n" + "".join(ev) +
            "END:VCALENDAR\r\n").encode()


# ---- the budget ----
ITEMS = ("Power", "Oil", "Wages", "Spare parts", "Paint", "Water tests", "Transport", "Insurance",
         "Telephone", "Cleaning")


def budget():
    """Rows of six months, in cents."""
    return [[(i * 7919 + m * 1237 + 501) % 90000 + 1000 for m in range(6)] for i in range(10)]


def pi():
    """To 40 digits (Machin)."""
    def atan_inv(x):
        t = s = Decimal(1) / x
        n, sign = 3, -1
        while t > Decimal(10) ** -45:
            t /= x * x
            s += sign * t / n
            n, sign = n + 2, -sign
        return s
    return 4 * (4 * atan_inv(5) - atan_inv(239))


def dsin(x):
    s = t = x
    n = 1
    while abs(t) > Decimal(10) ** -45:
        t = -t * x * x / ((n + 1) * (n + 2))
        s += t
        n += 2
    return s


def proofs():
    """(formula, its value to 30 digits): what Calc has to agree with to 15."""
    getcontext().prec = 50
    r = Decimal("0.045") / 12
    pmt = Decimal(20000) * r / (1 - (1 + r) ** -60)
    return [
        ("=PMT(0.045/12,60,-20000)", pmt),
        ("=SIN(1)*100", dsin(Decimal(1)) * 100),
        ("=LN(10)", Decimal(10).ln()),
        ("=EXP(2.5)", Decimal("2.5").exp()),
        ("=SQRT(2)", Decimal(2).sqrt()),
        ("=1/3", Decimal(1) / 3),
        ("=2^0.5*PI()", Decimal(2).sqrt() * pi()),
        ("=1.1*1.1", Decimal("1.21")),
    ]


def ini(target, *lines):
    """The file of settings. The names that the user types in a file dialog are meant from
    the home directory, where GUS is started; without home.dir it would begin in ~/gus."""
    return {"GUSCFG/GUS.INI" if target == "dos" else ".gus/gus.ini":
            "".join(l + "\n" for l in ("home.dir=.",) + lines).encode()}


def files():
    """What lies in the home directory on Monday morning."""
    return {"annex.md": appendix(), "people.vcf": vcards(), "people.csv": contacts_csv(),
            "project.csv": project_csv(), "team.ics": team_ics(),
            "read.me": b"Files for the pumping station project.\nAsk Bruno for the drawings.\n"}

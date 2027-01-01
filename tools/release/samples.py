#!/usr/bin/env python3
"""samples.py GUS DIR -- the parts of the samples that are made at the screen.

GUS is the program, DIR the directory with report.gw and deck.gs as imported.
Types the workbook, with a chart. Adds a table, a table linked to the workbook, a
comment and two suggestions to the report, and a chart, a linked table and notes to
the deck, and a group to the contacts. samples.sh sets the environment.
"""
import os, sys

sys.dont_write_bytecode = True          # nothing beside the sources
from session import Pty, Session

# Months of the garden: income and costs, in whole units of money.
MONTHS = (("Apr", 500, 0, 310, 120), ("May", 150, 0, 95, 60), ("Jun", 0, 80, 40, 25),
          ("Jul", 0, 120, 65, 10), ("Aug", 0, 140, 70, 15), ("Sep", 0, 210, 30, 180))


# The table of the report: its rows, the last one with formulas.
HOURS = (("Season", "Members", "Hours"), ("Spring", "31", "240"), ("Summer", "38", "290"),
         ("Autumn", "27", "110"), ("Together", "", "=SUM(ABOVE)"))
ACCOUNTS = "A3:F10"             # of the workbook, for the linked tables


def session(gus, d, *args):
    return Session(Pty([gus] + list(args), d, dict(os.environ, TERM="vt100")), quiet=0.12)


def report(gus, d):
    s = session(gus, d, "write", "report.gw").wait("The Garden in Its First Year", "INS")
    s.settle(1)
    # Insert Table, and Tab from cell to cell.
    s.run("edit.find", "hours of each season").run("edit.end")
    s.run("insert.table", "%dx3" % len(HOURS))
    s.type("\t".join(c for row in HOURS for c in row)).settle(1)
    s.run("edit.find", "workbook of the treasurer").run("edit.end")
    s.run("insert.link").wait("Workbook:").type("budget.gc").key("Tab", "Tab", "Tab")
    s.type(ACCOUNTS).key("Enter").wait("Balance").settle(1)
    s.run("edit.find", "Next Year").run("edit.up").run("edit.delete")   # an empty paragraph
    s.run("edit.top").run("edit.find", "third tank before").wait("third tank before")
    s.run("note.add", "Do we have the permit by then?")
    s.run("sug.mode").wait("SUG")
    s.run("edit.top").run("edit.find", "some 640").type("about 650")
    s.run("edit.find", "by hand, ").run("edit.delete")
    s.run("sug.mode").wait("INS")
    s.run("edit.top")
    s.key("Save").settle(2)
    s.leave()


def budget(gus, d):
    s = session(gus, d, "calc").wait("READY")
    s.type("Garden budget 2026").key("Enter", "Enter")
    for i, title in enumerate(("Month", "Fees", "Sales", "Water", "Tools", "Balance")):
        s.type(title).key("Tab")
    for i, row in enumerate(MONTHS):
        n = 4 + i
        s.run("edit.goto", "A%d" % n)
        for v in row + ("=B%d+C%d-D%d-E%d" % (n, n, n, n),):
            s.type(str(v)).key("Tab")
    s.run("edit.goto", "A10").type("Total").key("Tab")
    for c in "BCDEF":
        s.type("=SUM(%s4:%s9)" % (c, c)).key("Tab")
    s.run("edit.goto", "A12").type("Best month").key("Tab").type("=MAX(F4:F9)").key("Tab")
    s.type("=INDEX(A4:A9,MATCH(B12,F4:F9,0))").key("Enter")
    s.run("edit.goto", "A13").type("Average").key("Tab").type("=AVERAGE(F4:F9)").key("Enter")
    for cells, command, arg in (("A1", "text.bold", None), ("A3:F3", "text.bold", None),
                                ("B3:F3", "para.right", None), ("A10:F10", "text.bold", None),
                                ("B4:F10", "calc.useformat", "#,##0"),
                                ("B13", "calc.useformat", "#,##0.00")):
        s.run("edit.goto", cells).run(command, arg)
    s.run("calc.sheet.rename", "Budget")
    s.run("edit.goto", "A3:C9")
    s.run("calc.chart.new", 'kind=bar title="Income by month"').wait("Chart 1").key("Esc").key("Esc")
    s.run("edit.goto", "A1")
    s.run("file.saveas", "budget.gc").settle(2)
    s.leave()


def deck(gus, d):
    s = session(gus, d, "show", "deck.gs").wait("The Garden Next Year").settle(1)
    s.run("edit.find", "The harvest").run("show.layout", "chart").run("edit.end")
    s.key("Enter").type('chart kind=bar labels="Jun;Jul;Aug;Sep" names="Kilograms" v1=35;80;110;78')
    s.run("edit.top").run("edit.find", "The accounts").run("show.table").wait("Workbook:")
    s.type("budget.gc").key("Tab", "Tab").type(ACCOUNTS).key("Enter").settle(1)
    s.run("edit.top").run("edit.find", "number of hours").run("para.style", "note").run("edit.top")
    s.key("Save").settle(2)
    s.leave()


def contacts(gus, d):
    s = session(gus, d, "cards", "contacts.grf").wait("Ambrose").settle(1)
    s.run("cards.addgroup").wait("Name:").type("Garden board")
    for name in "Ambrose", "Jessamine", "Oakhanger":
        s.key("Alt+a").wait("Choose a Contact").type(name).settle(1).key("Enter").settle(0.5)
    s.key("Alt+n", "Enter").settle(1)
    s.key("Save").settle(2)
    s.leave()


def main():
    gus, d = map(os.path.abspath, sys.argv[1:3])
    budget(gus, d)
    report(gus, d)
    deck(gus, d)
    contacts(gus, d)


if __name__ == "__main__":
    main()

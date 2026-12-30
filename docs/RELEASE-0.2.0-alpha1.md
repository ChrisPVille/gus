# GUS 0.2.0-alpha1: release notes

DRAFT until the release is made; see `docs/RELEASE.md` for what is to be filled in.

The first alpha of GUS, an office suite in text mode for NetBSD on the CMMC-68,
for DOS PCs with an 8088 and for Unix. It is for testers: start with
`TESTING.md`, and tell us what you find with `FEEDBACK.md`.

## In it

- **Desk:** home window with recent documents, events and tasks; file manager,
  viewer, search in all documents, settings
- **Write:** styles, find and replace, spelling (US English), footnotes, comments,
  suggested changes, versions, preview, printing
- **Calc:** formulas, formats, sorting, names, charts; uses an FPU card
- **Show:** decks written as an outline, charts, presenting with notes on a second terminal
- **Cards, Cal, Plan:** contacts, calendar with repeating events and reminders, tasks
  with dependencies and a chart
- **Notes:** many short notes with tags, links and an outline
- Printing as PostScript, PCL and plain text; PDF export; vCard, iCalendar,
  CSV and Markdown in and out; all of it from the command line, too
- Every change goes to a journal at once and comes back after a crash

## Not in it

Networking and several users over a network, Mail (Post), Base and Talk. In
Write tables, mail merge and pictures, among others: see `TESTING.md`.

## Known problems

The list for testers is in `TESTING.md`, the full one in `docs/TODO.md` of the
sources. The most important:

- Tried only on simulators and on Linux: no real CMMC-68, no real DOS yet.
- Several budgets for speed are missed, see below.
- After Save the file itself is written in the next seconds; until then other
  programs see the old one.

## Speed on the CMMC-68

All figures are from the simulator at 8 MHz (8 million cycles are a second), none
from the machine. The figures in the first table are from `make gate-g1` of 2026-12-29.

<!-- table gate-g1: replace from the output of make gate-g1 -->

| Write | Cycles | Budget | |
|---|---:|---:|---|
| 20-page report as PostScript, a page | 8,400,000 | 16,000,000 | met |
| The same as PDF, a page | 8,000,000 | 16,000,000 | met |
| The same as PCL, a page | 7,600,000 | 16,000,000 | met |
| A character at the end of a line | 113,013 | 200,000 | met |
| A character in the first of 4 lines | 172,240 | 200,000 | met |
| The File menu | 744,000 | 1,200,000 | met |
| Open 100 KB | 8,472,000 | 8,000,000 | **over** |
| Find at the end of 250 KB | 10,496,000 | 12,000,000 | met |

<!-- end gate-g1 -->

<!-- table todo: from docs/TODO.md; replace by the G2 report when there is one -->

| Others, from `docs/TODO.md` | Cycles | Budget | |
|---|---:|---:|---|
| Calc: open 1,000 formulas | 14,400,000 | 8,000,000 | **over** |
| Calc: scroll a page | 3,500,000 | 2,400,000 | **over** |
| Cards: open 2,000 contacts, first time | 9,400,000 | 8,000,000 | **over** |
| Cal: a month of 2,000 events, all shown | 24,000,000 | 8,000,000 | **over** |
| Plan: open 2,000 tasks | 10,900,000 | 8,000,000 | **over** |
| Show: open 50 slides | 10,700,000 | 8,000,000 | **over** |

<!-- end todo -->

This table lists what is over; what meets its budget is not in `docs/TODO.md`.

## Upgrading

There is nothing to upgrade from. **File formats may still change before 1.0**,
and a later version may not read what this one wrote: keep copies, and export
what must last (PDF, Markdown, CSV, vCard, iCalendar).

## Files

| File | For |
|---|---|
| `gus-0.2.0-alpha1-dos.zip` | DOS, a hard disk with 2 MB free; the archive fits on one 1.44 MB floppy |
| `gus-0.2.0-alpha1-dos-144-diskN.img` | DOS, the floppies to install from, 1.44 MB; they also make a floppy that Write runs from |
| `gus-0.2.0-alpha1-dos-720-diskN.img` | the same for drives of 720 KB, on more disks |
| `gus-0.2.0-alpha1-cmmc68-netbsd.tar.gz` | NetBSD on the CMMC-68 |
| `gus-0.2.0-alpha1-host-linux-x86_64.tar.gz` | Linux on a 64-bit PC |
| `gus-0.2.0-alpha1-src.tar.gz` | the sources |

The checksums (SHA-256) are in `SHA256SUMS`, which `make dist` writes. They
cannot stand here, since this file is in the archives.

GUS is free software under the GNU General Public License, version 3, and
comes with no warranty. `LICENSES.md` lists the parts by others.

# Groupware for Unix Systems

Have you ever looked at your collection of retro Unix workstations and DOS machines and thought, you know what I need, a full TUI office and productivity groupware suite that incorporates modern concepts like live collaborative document editing?

Well neither did I until I realized I had built a fully custom top of the line MC68010 computer and had nothing cool to run on it

### But Wait

Didn't it take Microsoft/DEC/IBM/etc. years to do a fraction of this at the time with a huge team and unlimited budget? Yes, but where they saw dollars I see a silly project.

### You can't just vibe code an entire office suite and send it back to the 80s to make money...

Also true, but what is AI for if not letting my silly hobby projects reach scales that were unachievable for any one person, doing decades of work and tens of thousands of hours of system simulator time, all for something that wouldn't have any chance to exist otherwise.

So here we are. Hopefully it'll be good. If not, no humans were directly harmed in its creation, only my token budget so 🤷

## What is it?

Think old school WordPerfect, lotus, SC, etc. but with google docs style collaborative editing over a network socket designed for severely constrained early 80s microcomputers, specifically targeting modern NetBSD on my 68010 Sun-2 like machine (but better because I can do better), and generic DOS platforms with a smaller subset of features.

## Status

Second alpha for testers: 0.2.0-alpha2. It has the programs of the first with a reworked interface: the usual keys of other office programs, one last line in every program, letters with accents, and unsaved documents that come back after a crash. The programs that work without a network are there: Desk (home screen and file manager), Write, Calc, Show, Cards, Cal, Plan, Notes and Term. They run on NetBSD on the CMMC-68, on DOS (with fewer features) and on Unix. The network parts come in later phases: the server, live collaborative editing, mail and the database.

The unit tests pass on the three targets, and so do the larger checks: a week of scripted office work on each, fifteen shorter pieces of work with the features the week does not need, four users on one CMMC-68, and power cuts. That was in emulators and on Linux; no real CMMC-68, PC, floppy or printer has been tried yet. Some things are slower than they should be, and the release notes say which.

These pictures are made from the program of this release (`make shots`).

![Desk, the home screen](docs/images/screens/desk-home-colour.png)

![Write on a colour terminal](docs/images/screens/write-text-colour.png)

![Show Marks in Write on a monochrome VT100: the formatting as letters](docs/images/screens/write-marks-mono.png)

![Calc on a monochrome VT100](docs/images/screens/calc-sheet-mono.png)

![A chart in Calc](docs/images/screens/calc-chart-colour.png)

![A month in Cal](docs/images/screens/cal-month-colour.png)

![A project chart in Plan](docs/images/screens/plan-chart-colour.png)

More screens: [docs/SCREENS.md](docs/SCREENS.md).

## Trying it

- [Release notes](docs/releases/RELEASE-0.2.0-alpha2.md): what is new, the keys that changed, what DOS lacks, what is known to be wrong
- [Tester's guide](docs/TESTING.md) and the [feedback form](docs/FEEDBACK.md)
- [Building it](docs/BUILD.md) for the host, DOS and the CMMC-68
- [Architecture](docs/architecture.md) and the [specification](docs/spec.md)

Licence: GPL-3.0-only, see [COPYING](COPYING) and [docs/LICENSES.md](docs/LICENSES.md).

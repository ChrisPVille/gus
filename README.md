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

Pre-release, heading for a first alpha (0.2.0-alpha1). The standalone suite runs today on the CMMC-68 under NetBSD, on DOS and on any modern Unix: Desk (file manager and home screen), Write, Calc, Show, Cal, Cards, Plan and Notes. The network parts (the server, live collaborative editing, mail, the database) come in later phases and are not there yet.

![Write on a colour terminal](images/screens/write-text-colour.png)

![Calc on a monochrome VT100](images/screens/calc-sheet-mono.png)

More screens: [docs/SCREENS.md](docs/SCREENS.md).

## Trying it

- [Building it](docs/BUILD.md) for the host, DOS and the CMMC-68
- [Tester's guide](docs/TESTING.md) and the [feedback form](docs/FEEDBACK.md)
- [Release notes](docs/RELEASE-0.2.0-alpha1.md): what works, what is known to be wrong
- [Architecture](docs/architecture.md) and the [specification](spec.md)

Licence: GPL-3.0-only, see [COPYING](COPYING) and [docs/LICENSES.md](docs/LICENSES.md).

# The documents of GUS

One line for each. A document describes what is there today, unless this list says that it is a plan, a proposal or a
record. `python3 tools/doccheck.py` finds dead links and runs with `make dist-check`.

## Start here

| | |
| --- | --- |
| [README.md of the repository](../README.md) | What GUS is, its state, pictures |
| [spec.md](spec.md) | The specification, by the owner. What GUS is to become, and why |
| [architecture.md](architecture.md) | The code in diagrams: what exists, how it fits together, where to read on |
| [SCREENS.md](SCREENS.md) | Pictures of all programs, made by `make shots` |

## Trying it

| | |
| --- | --- |
| [TESTING.md](TESTING.md) | For testers: installing, what to try, known problems. In every package |
| [FEEDBACK.md](FEEDBACK.md) | The form to send back. In every package |
| [releases/](releases/) | Release notes of the versions that are out: [0.2.0-alpha2](releases/RELEASE-0.2.0-alpha2.md), [0.2.0-alpha1](releases/RELEASE-0.2.0-alpha1.md) |
| [RELEASE-0.3.0-dev.md](RELEASE-0.3.0-dev.md) | The notes of the next version, as it grows |
| [LICENSES.md](LICENSES.md) | What comes from others, under which licence, in which package |

## Building and testing

| | |
| --- | --- |
| [BUILD.md](BUILD.md) | Every `make` target, the tools the targets need, how long it takes, what to do when it fails |
| [CODING.md](CODING.md) | The rules for the code. Binding |
| [AGENTS.md](AGENTS.md) | How to work on a piece of GUS: before you begin, what bites on DOS and on the 68010, the report |
| [RELEASE.md](RELEASE.md) | Making a release, step by step |
| [phase0/g2-report.md](phase0/g2-report.md) | Gate G2, the week of work: what it does, what it does not, what it found for 0.2.0-alpha1 |

## Design

| | |
| --- | --- |
| [phase0/decisions.md](phase0/decisions.md) | What the owner decided, with dates; the design decisions DR-1 and on |
| [phase0/catalogue.md](phase0/catalogue.md) | The requirements with their state, and what each edition has. Made by `tools/catalogue.py` from spec.md and [catalogue.tsv](phase0/catalogue.tsv) |
| [phase0/profiles.md](phase0/profiles.md) | The two machines: what a system call, a byte on the line or a disk block costs |
| [phase0/dosfit.md](phase0/dosfit.md) | DOS: overlays, and how the program is made to fit |
| [phase3/dosmem.md](phase3/dosmem.md) | DOS: where every byte of 640 K goes, and the budget |
| [phase2a/keys.md](phase2a/keys.md) | The keys of every program on every terminal. `tools/keycheck.py` compares them with the resources |
| [phase2a/lastline.md](phase2a/lastline.md) | The last line, the title line, the wording of messages, Show Marks |
| [phase2a/characters.md](phase2a/characters.md) | Characters outside ASCII: typing, storing, showing and printing them. Steps 6 to 8 are a plan |
| [phase3/transform.md](phase3/transform.md) | Co-editing: how changes made at the same time are put together |
| [phase3/server.md](phase3/server.md) | Co-editing: the server `gusd`, the protocol, the client. In part a plan: section 9 has the steps |

## Formats

[formats/README.md](formats/README.md) lists every file that GUS reads or writes, and the document for each.

## Plans and status

| | |
| --- | --- |
| [phase3.md](phase3.md) | The phase that is under way: its steps and how far each is |
| [TODO.md](TODO.md) | What is known to be missing, slow or wrong |
| [UX-OBSERVATIONS-2.md](UX-OBSERVATIONS-2.md) | The second review of the interface, with a recommendation for each entry and the owner's marks |

## Records

Nothing in these is to be done. They say why things are as they are.

| | |
| --- | --- |
| [history/phase2a.md](history/phase2a.md) | Phase 2A and the first review of the interface: the owner's rules and notes, and what was done for each entry (UX-nnn, OWN-nn) |
| [phase3/typing-position.md](phase3/typing-position.md) | Why the figures for four users typing vary, and what they are worth; the other scheduler of the NetBSD port. The scripts are beside it |
| [phase3/proto/](phase3/proto/README.md) | The models in Python with which the rules of the transform were checked |

When a phase is finished its plan, reviews and requests become one document in `history/`; what is in force moves into the
documents above.

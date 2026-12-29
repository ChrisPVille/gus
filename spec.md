# GUS: a TUI office and groupware suite for 68010 NetBSD and DOS

Dec 28, 2026 · @Chris

## At a glance

GUS (Groupware for Unix Systems) is a proposed office and groupware suite for character terminals, in the style of Word 5.5, Works and FoxPro for DOS. It runs standalone on the CMMC-68 under NetBSD and, with fewer features, on DOS PCs as GUS-NU (Groupware for Unix Systems, Not Unix). An optional workgroup server adds live co-editing and shared data.

| Part | Contents |
| --- | --- |
| Applications | Desk (shell and file manager), Write (word processor), Calc (spreadsheet), Base (database, forms, reports), Show (presentations) |
| Personal and group tools | Post (mail), Cal (calendar), Cards (contacts), Plan (tasks), Notes (wiki and outliner), Talk (chat, with the server only) |
| Platform | TUI kit, text core, formula core, document service, print core |
| Workgroup server | One optional program, packaged separately: shared library, co-editing, presence, messages, shared calendars |

Eight decisions shape everything else:

1. **Requirements and budgets come first.** Phase 0 turns this feature list into numbered requirements, each with a resource card measured in the CMMC-68 emulator. No feature enters the plan without one.
2. **Standalone first.** Every application works on local files with no server and no network, on the CMMC-68 and on DOS. The server is a later phase and a separate package.
3. **Processes where they pay.** Starting a program costs over half a second and a context switch about 6 ms at 8 MHz, so a user’s applications run as modules of one session process by default. The process limit is being raised by separate work on the port, so helper processes and a shared cache process are used where measurement favours them.
4. **Design for the small machine.** The shared core is written to fit an 8088 with 640 KB. The CMMC-68 build is the same code with more applications on top.
5. **Let the operating system do its job.** Documents are small and are read whole into memory. NetBSD’s own file cache, file locks, print spooler and mail agent are used as they are.
6. **One document service, local or remote.** Applications always talk to the same interface. Its local form keeps a file and a journal. Its remote form speaks to the server, which runs the same engine for many clients.
7. **PostScript and PDF from a built-in formatter.** The print core lays out pages itself and writes PostScript, PDF, PCL and plain text. TeX and troff are export formats, not dependencies.
8. **Collaboration by ordered operations.** A document is a snapshot plus a journal of operations. The server orders them, so a client needs very little sync state, even on an 8088.

Every team should read the platform, Phase 0 and budget sections, then the architecture, its own component section and the interface contracts. Figures marked “starting budget” or “estimate” stand until Phase 0 replaces them.

## Target platforms and what their limits imply

The suite targets the CMMC-68 under NetBSD and real-mode DOS PCs. On the CMMC-68 the scarce resources are CPU cycles and address space, and most figures below are the port’s own measurements.

### Full edition: the CMMC-68

The figures come from the [NetBSD/cmmc68 source tree](https://github.com/ChrisPVille/NetBSD-cmmc68) at commit a8a3768 of 28 December 2026: its README, its performance notes and the notes on libfp882. They were taken in the CMMC-68 emulator at 8 MHz. The rows on users, terminals, disk and language are the owner’s answers.

| Property | Value | Consequence for the design |
| --- | --- | --- |
| CPU | MC68010 at 8 to 12 MHz | Budgets are stated in CPU cycles, which the emulator counts |
| User address space | 10 MB per process on the present MMU. The newer MMU, now in development, gives each process the full 16 MB and the kernel 16 MB of its own | The suite is budgeted inside 10 MB, so it fits either MMU, with small documents held whole in memory |
| Processes | 40 today. Separate work on the port is raising the limit to far more than one per user | Process count is not a design limit. Start-up and switching costs still are |
| Starting a program | About 4.6 million cycles, 0.58 s, for a crunched program | Applications are modules of one program. Switching between them is a function call |
| Context switch | About 50,000 cycles. A round trip between two processes takes 12 ms | Traffic to a server is batched |
| Page fault | 72,000 to 87,000 cycles, 9 to 11 ms | Working memory is touched at start-up, never on the keystroke path |
| System call | About 2,800 cycles | The keystroke path makes few of them |
| Memory copy | 7.5 to 22 cycles per byte by the port’s calculation, 0.4 to 1 MB a second | No whole-document copies while typing |
| Physical memory | 8 MB of MRAM and 4 MB of SRAM today. The SDRAM card and the newer MMU are in development, and the owner expects both by implementation time | The target is 64 MB for four users and a server. One user on the present machine is a second target |
| Swap | None on the MRAM root, optional on a SCSI disk. A process that faults with no page free is killed | Memory is reserved at start-up, and a document that does not fit is refused |
| Floating point | Software by default. An MC68881 or MC68882 card is driven through libfp882: a double multiply takes 476 cycles instead of 5,585 | The formula core uses the card when it is fitted |
| Linking | Static, crunched binaries. No shared libraries | The whole suite is one crunched binary, so all users share one copy of its code |
| Terminals | VT100 as the minimum, on serial lines at 38,400 baud. 19,200 is supported | A full 80×24 repaint takes 0.5 s at 38,400 baud |
| Users | One to four, on two serial cards of two lines each | Sized for four |
| Disk | SCSI, assumed 200 KB a second, several gigabytes | Opening a 100 KB document costs half a second of disk time |
| Network | IPv4 over 10 Mbit Ethernet, SLIP or PPP | Used only by the workgroup features |
| Language | English, 7-bit ASCII | No wide characters and no UTF-8 decoding |
| Toolchain | NetBSD-current with GCC 14, cross-compiled | No compiler runs on the machine |
| Emulator | Counts CPU cycles and models the peripheral cards | Budgets are enforced in CI by cycle count |

Three consequences shape the rest of this document.

**Processes cost time, not slots.** The port’s limit of 40 processes is being raised by separate work. What remains is 0.58 s to start a crunched program and about 6 ms for each context switch. GUS therefore keeps its processes long-lived, and puts no process start or round trip on the keystroke path.

**Speed is budgeted in cycles.** At 8 MHz a 25 ms keystroke budget is 200,000 cycles. That is about 70 system calls, or fewer than three page faults. Work that cannot fit moves to idle time, a background job or the night.

**The memory target rests on hardware still in development.** The 64 MB machine needs the SDRAM card and the newer MMU, which the owner expects by implementation time. That MMU gives each process the full 16 MB and the kernel 16 MB of its own. The suite stays budgeted for 10 MB, so it also runs on the present machine.

### GUS-NU edition: DOS

| Property | Baseline |
| --- | --- |
| CPU | 8088 or 8086 in real mode |
| Memory | 640 KB conventional. EMS or XMS is used when present, for larger documents |
| Storage | Hard disk, or two 720 KB floppies |
| Display | 80×25 text on MDA, Hercules, CGA, EGA or VGA, written directly to video memory |
| Maths | An 8087 is used when fitted |
| DOS | 3.3 or later |
| Link to a server | Optional: packet-driver TCP/IP or a serial line |
| Compiler | The [Open Watcom v2](https://github.com/open-watcom/open-watcom-v2/wiki/OW-tools-usage-Overview) 16-bit C compiler with its DOS target, large memory model, cross-compiled |

Every GUS-NU module edits locally with no link at all. A link only adds the workgroup features.

Networking at this scale is proven. The [mTCP](https://sunsite3.icm.edu.pl/packages/freedos/net/mtcp/2025-01-10/mTCP_2025-01-10.pdf) documentation lists an 8088 or better, DOS 2.1 or newer and 128 KB to 384 KB of RAM depending on the program.

## Phase 0: requirements and resource discovery

Phase 0 is the first work package and blocks all others. It turns this proposal into numbered requirements with measured resource budgets, and it ends at a gate review.

Much of the measuring is already done. The CMMC-68 port has a cycle-counting emulator and a performance suite, and their results are the starting profile used in this document.

### Method

1. **Adopt the port’s profile.** Take the port’s performance suite as the reference for the CMMC-68, and write the matching profile for a reference 8088 PC.
2. **Decompose.** Each team rewrites its features from this document as requirements, using the template in the appendix.
3. **Classify.** Every requirement gets a latency class and a memory class from the tables below.
4. **Spike.** Build throwaway prototypes for the ten riskiest items and measure them in the emulator and on a PC.
5. **Fill resource cards.** One card per feature, from spike measurements where they exist and from reasoned estimates elsewhere.
6. **Admit, defer or cut.** Review every card against the budgets, edition by edition.
7. **Gate.** The owner and team leads sign the budget book and the scope for each edition.

### Deliverables

| ID | Deliverable | Content |
| --- | --- | --- |
| D0.1 | Reference profiles | The port’s measured costs for the CMMC-68, and the same list for an 8088 PC: instruction rate, memory copy, disk, screen writes, serial throughput |
| D0.2 | Suite benchmarks | Additions to the port’s performance suite for GUS’s own paths: a keystroke, a screen repaint, a recalculation, a page of PostScript |
| D0.3 | Feature catalogue | Every feature as a numbered requirement: user story, edition, priority, classes, acceptance test |
| D0.4 | Resource cards | Code size, static and peak memory, private pages, disk, cycles per interaction, screen bytes, network bytes, per feature |
| D0.5 | Budget book | Final per-process and whole-machine budgets, replacing the starting budgets in this document |
| D0.6 | Decision records | The nine decisions below, each with its measurements |
| D0.7 | Interface contract drafts | First drafts of the ten contracts listed under work packages |
| D0.8 | Test rig | Builds for the build machine with memory caps, for the CMMC-68 emulator and for a PC emulator, with CI gates on size and cycle counts |
| D0.9 | Risk register and scope | What ships in each edition and what is dropped |

### Latency classes

Every feature is assigned one class. The limits are for a CMMC-68 at 8 MHz.

| Class | Meaning | Starting limit | Examples |
| --- | --- | --- | --- |
| L1 keystroke | Runs on every key press | 200,000 cycles (25 ms), no page fault, and 16 screen bytes in the typical case | Insert a character, move the cursor |
| L2 command | Direct response to a command | 2.4 million cycles (300 ms), or a progress indicator | Open a menu, paste, switch application |
| L3 foreground task | The user waits and can cancel | 5 s, with progress and cancel | Open a document, find all matches |
| L4 background work | Runs in idle slices or as a queued job, and notifies when done | No limit | Print a long document, recalculate a large sheet |
| L5 overnight | Scheduled by `cron` | Finished before the working day | Index rebuild, backup |

### Memory classes

| Class | Working set | Allowed in |
| --- | --- | --- |
| M1 | Up to 64 KB | GUS-NU and Full |
| M2 | Up to 512 KB | Full. GUS-NU only with EMS or XMS |
| M3 | Up to 2.5 MB | Full only |
| M4 | More than a process can hold | Must be streamed from disk |

A feature is admitted to an edition only when its card fits that edition’s budgets and it has an acceptance test. A GUS-NU feature must be M1, or M2 with a stated fallback, and must work with no link to any other machine.

### Spikes to build and measure

1. Screen: the differencing engine painting menus and dialogs on a VT100 at 38,400 and 19,200 baud, counting bytes and cycles per interaction.
2. Text: insertion in documents of 10 KB and 250 KB, counting cycles, system calls and page faults on the keystroke path.
3. Process model: Desk, Write and Calc as modules of one session process and as three separate processes, reporting text size, private pages, time to the first screen and time to switch.
4. Memory: the suite on the present 13 MB machine and under a simulated 64 MB, comparing three ways to hold shared data: the kernel’s file cache, read-only files mapped by each session, and one cache process serving every session.
5. Print: one page of PostScript and of PDF from the formatter, in cycles, with the output checked on a printer and in a viewer.
6. Arithmetic: a 1,000-cell recalculation with libfp882, with software floating point and with an 8087.
7. Database: SQLite built for the CMMC-68, giving its text size, memory and query times.
8. DOS fit: the TUI kit, text core, document service and print core in one real-mode program, with free memory reported at 640 KB.
9. Sync: the transform and compose code on both targets, with three clients and a server on one CMMC-68, counting cycles per batch.
10. Terminals: the keys and attributes each of the owner’s terminals can send and show.

### Decisions to close

| Decision | Options | Default if evidence is neutral |
| --- | --- | --- |
| Print back end | The built-in formatter writing PostScript and PDF; an external troff or TeX run as a job | Built-in formatter |
| Calc number model | IEEE double, on the FPU when fitted, with an integer fast path; decimal with a 64-bit coefficient | Double |
| Floating-point binding | Two builds, with and without libfp882; one build that tests for the card at start-up | One build |
| Base engine | SQLite; a small ISAM engine with dBase file compatibility | SQLite, if it fits the budget |
| DOS TCP/IP | mTCP; a minimal stack of our own | mTCP |
| Macro language | Recorded command scripts only; Lua, which the port’s root already ships | Scripts in both editions, Lua in the Full edition |
| Link security | Challenge-response login only; login plus a stream cipher | Login always, cipher optional |
| Session model | One session process holding every open module; a process per application | One session process, with any module also able to run on its own |
| Shared cache process | None, with shared data mapped read-only from files; one per machine, holding dictionaries, indexes and open shared documents | None, until spike 4 shows a gain |

The owner has already settled four points. The DOS baseline is an 8088 with 640 KB, with extended memory as a fallback. The first release is English and ASCII only. Present-day code is welcome. GPL components may be linked.

### Gate criteria

- [ ] The GUS benchmarks run in the emulator, and a real CMMC-68 confirms their results within 20%
- [ ] Every P0 and P1 feature has an ID, a resource card and an acceptance test
- [ ] The budget book is signed, and its totals fit 10 MB per process and 64 MB overall with stated headroom
- [ ] All nine decisions are recorded
- [ ] The DOS fit spike passes, or the GUS-NU scope is cut to match
- [ ] Every interface contract draft has been reviewed by each team that consumes it

## Starting resource budgets and performance targets

These budgets are working limits until Phase 0 replaces them with measured ones. A design that needs more must say so on its resource card.

### One suite process on the CMMC-68

| Region of the 10 MB user address space | Budget |
| --- | --- |
| Program text: every module, with SQLite and Lua | 4 MB, shared by all users |
| Static data | 0.5 MB, laid out so that an unused module touches no page |
| Heap: documents, undo, screen buffers | 2.5 MB, reserved and touched at start-up |
| Stack | 1 MB, reserved by the port at exec, with bounded recursion |
| Gap the port keeps below the first mapping | 1 MB |
| Headroom | 1 MB |

Each user’s private memory is at most 3.5 MB, and the 4 MB of program text is held once in the file cache. The suite takes its working memory at start-up and refuses a document that does not fit. It never grows while the user types, because a fault with no page free kills the process.

Under the newer MMU a process has 16 MB, and the 6 MB beyond this budget is further headroom.

### The whole machine

![Chart: Four sessions and the file cache take half of the 64 MB (starting budget set in this document · 6 allocations of a 64 MB CMMC-68)](images/chart-8ff56bbf9ca64d23.png)

+ Starting allocation of 64 MB of physical memory on a four-user CMMC-68
+ User sessions: 16 MB (four users at 4 MB each)
+ File cache: 16 MB (the suite program once, system programs, documents)
+ Kernel, daemons, shells: 8 MB (kernel, login lines, cron, lpd, inetd)
+ Workgroup server: 4 MB (one optional process)
+ Print jobs, other programs: 4 MB (short-lived)
+ Reserve: 16 MB (unallocated)

The split assumes four users at 4 MB each, counting private memory and stack, and one workgroup server. A machine without the server, or with fewer users, needs less. One user on the present 13 MB machine is a second target for Phase 0 to confirm.

### The GUS-NU program

| Region of the 640 KB | Budget |
| --- | --- |
| DOS, device drivers, mouse | 70 KB |
| Resident code, with the rest in overlays | 220 KB |
| Overlay area | 64 KB |
| Documents and heap | 218 KB |
| Packet driver and network buffers, only when linked to a server | 52 KB |
| Stack | 16 KB |

On a bare 640 KB PC this gives Write documents of about 100 KB and sheets of about 5,000 filled cells, as starting figures. EMS or XMS raises both.

### Performance targets on the CMMC-68 at 8 MHz

| Operation | Class | Target |
| --- | --- | --- |
| Type a character in a 100 KB document | L1 | 200,000 cycles, no page fault, at most 16 bytes to the terminal |
| The same with four users typing at once | L1 | 100 ms at the 95th percentile |
| Open a pull-down menu | L2 | 1.2 million cycles and at most 600 bytes |
| Repaint the whole screen | L2 | 1,920 bytes: 0.5 s at 38,400 baud and 1 s at 19,200 |
| Start the suite from the shell | L3 | 1.5 s to the first screen. The port’s exec alone takes 0.58 s |
| Switch application inside the suite | L2 | 300 ms |
| Open a 100 KB document | L3 | 1 s, half of it disk time at 200 KB a second |
| Find a string in a 250 KB document | L3 | 1.5 s |
| Recalculate 1,000 dependent cells | L3 | 1 s with the FPU card and 3 s without |
| Edit a cell with up to 50 dependents | L2 | 100 ms |
| Lay out and write one page of PostScript or PDF | L4 | 2 s, an estimate for Phase 0 to replace |
| Show a collaborator’s edit to another user on the same machine | L2 | 300 ms, with batches at least 100 ms apart |
| Sync traffic from one typing user | L1 | 50 bytes a second or less |

## Survey: today’s suite features mapped to GUS

Most of a 2026 office suite is text, tables, messages, schedules and sharing, and all of that fits a character terminal. Video, bitmap content and AI run on these machines do not, and are out of scope.

The capability list follows the categories in [Computerworld’s March 2026 comparison](https://www.computerworld.com/article/3177823/smackdown-office-365-vs-g-suite-collaboration.html) of the two leading suites. Those are document editing, spreadsheets, presentations, email, chat and meetings, storage and sharing, AI tools, and extras such as forms, notes, planners, automation and low-code apps.

| Today’s capability | Period precedent | GUS answer |
| --- | --- | --- |
| Word processing with styles, outline, footnotes, cross-references, tables, equations | Word 5.5, WordPerfect 5.1 | Write: styles-first editing on screen, PostScript and PDF from the built-in formatter |
| Live co-editing with visible cursors | Research systems only | The workgroup server orders edits to every document type, with each collaborator’s cursor and selection shown |
| Comments, mentions, assigned action items | Margin notes on paper | Threads anchored to text, cells, records or slides. A mention notifies. An assignment creates a Plan task |
| Suggested edits with accept and reject | Revision marks | Suggest mode in Write and Notes, with change bars in print |
| Version history, named versions, “what changed since I last looked” | RCS | The journal: open, name, compare or restore any revision, with per-user last-seen markers |
| Spreadsheets with many functions, filters, pivots, charts, validation | 1-2-3, Multiplan | Calc: crosstabs, character charts on screen and vector charts in print |
| Presentations with notes and presenter view | Harvard Graphics, SliTeX | Show: outline-built decks, presenting on a terminal or PC screen, slides and handouts as PostScript and PDF |
| Email with threads, labels, search, rules, scheduled send | cc:Mail, elm, pine | Post: MIME mail over the local mailbox and the system’s `sendmail`, rules, scheduled send |
| Shared calendars, invitations, free/busy, rooms, time zones | `calendar(1)`, paper diaries | Cal: personal calendars as files, iCalendar invitations, shared calendars and find-a-time on the workgroup server |
| Contacts and organisation directory | Sidekick, card files | Cards: address books as files, vCard, shared books and a directory on the workgroup server |
| Task lists and planner boards | Lotus Agenda, Timeline | Plan: lists, a kanban board in text, a text Gantt chart |
| Notes and wikis | Notesfiles, ThinkTank | Notes: linked pages, backlinks, tags, an outliner |
| Team chat with channels, threads, presence | `talk`, `write`, IRC | Talk, on the workgroup server: persistent channels, direct messages, a chat pane per document, presence |
| Video and voice meetings | None | Out of scope. Meeting mode gives a shared agenda, notes, chat and follow-the-presenter |
| Cloud storage with sharing roles | File servers | The shared library on the workgroup server, with viewer, commenter, editor and owner roles, trash and an activity log |
| Search across everything | `grep`, Lotus Magellan | Search by scanning the chosen folders, with an optional overnight index. The server indexes the shared library |
| Forms and surveys | Data-entry screens | Base forms published to users’ Desks, with responses stored in a table |
| Databases and low-code apps | dBase, Paradox, FoxPro, Q&A | Base: tables, query by example, forms, banded reports, menus that bundle them into applications |
| Automation | Keyboard macros, batch files | Named commands, recorded macros, Lua scripts, hooks that run on events, `cron` |
| Templates and mail merge | Form letters | Templates with fields from Base or Cards, merged to print or to Post |
| Offline work with later sync | Floppies carried between machines | Offline journals merged on reconnect, or exchanged by floppy or mail attachment |
| Export to PDF and office formats | RTF, WK1, DBF, ASCII | On the machine: text, Markdown, PostScript, PDF, RTF, CSV, WK1, DBF, iCalendar, vCard, and TeX or troff source. Office formats through a converter run on a modern machine |
| AI assistants | None | Out of scope on these machines. “Filter selection through a command” lets any program, local or remote, transform text |
| Diagrams | `pic`, character graphics | Sketch: a box-and-line editor, a stretch item |
| Accessibility | None | A linear mode for screen readers and braille displays, monochrome-safe themes, every command reachable without chords |
| Administration, audit, retention | System accounts, tape backup | System accounts, groups and file permissions. The workgroup server adds logins, roles and a log. Backup with standard tools |

## Design rules every team follows

Fifteen rules keep independently built parts consistent and inside the budgets. A rule can be waived only by a recorded decision.

1. **One codebase, two word sizes.** Shared code compiles unchanged for the 68010 and for 16-bit DOS. The language is portable C89 with fixed-width typedefs, and `int` may be 16 bits.
2. **Long-lived processes.** A session’s modules share one process by default, and background jobs may run in helpers. Nothing on the keystroke path starts a process or waits on another one.
3. **Use the operating system.** File caching, locking, print spooling, scheduling and mail delivery come from NetBSD. The suite adds a layer only where DOS lacks one.
4. **No object larger than 32 KB.** Documents are held in blocks reached by handle, so the same code fits DOS segments. On the CMMC-68 the blocks come straight from the heap, with no cache of their own.
5. **Take memory at start-up.** A session reserves and touches its working memory before the first prompt. A document that does not fit is refused with a message.
6. **Keep the keystroke path flat.** Nothing on it scales with document size, faults a page or copies the document.
7. **Formats are byte streams.** Files and wire frames use variable-length integers and explicit lengths. No code overlays a struct on a buffer or assumes byte order or alignment.
8. **One thread, one event loop.** Long work runs in slices of at most one clock tick, 20 ms, that yield to input, or in a helper process.
9. **Every action is a named command.** Menus, keys, the command palette, macros, the command line and tests all call the same command registry.
10. **Every command is reachable three ways.** Each has a menu path, a key binding and a typed name. No feature needs a key a VT100 cannot send, and Ctrl+S and Ctrl+Q are never bound.
11. **Text formats first.** Native files are line-oriented ASCII that `grep`, `diff`, `awk` and RCS can handle. Binary is allowed for journals, each with a dump tool.
12. **Every module also runs in batch.** Each converts, exports, queries and prints from the command line, usable in pipelines and from `cron`.
13. **Floating point only in the formula core.** Layout and printing use integers.
14. **No start-up cost for unused modules.** There are no static constructors. A module allocates its data on first use, and the link script groups each module’s static data on its own pages.
15. **Measure on every merge.** CI reports binary size, private pages, cycle counts and screen bytes for a fixed scenario set in the emulator. A regression above 5% blocks the merge.

## Architecture: one program, one document service, an optional server

On the CMMC-68 a user’s applications run by default as modules of one GUS process, with helper processes for background work. A document service inside it works on local files, and speaks to the workgroup server when one is installed.

![Diagram: One program holds the whole suite on each machine; the server is optional (architecture · one program per machine, an optional workgroup server)](images/chart-96dbf4d852528df5.png)

+ VT100 terminal · serial line at 38,400 baud
+ PC screen and keyboard · 80 by 25 text
+ gus session process, plus helpers for long jobs (highlighted) · modules: Desk, Write, Calc, Base, Show, Post, Cal, Cards, Plan, Notes, Talk · TUI kit, text core, formula core, print core · document service: local files, or a link to the server
+ GUS-NU: GUS.EXE, one program (highlighted) · modules: Desk, Write, Calc, Show, Cards, Cal, Plan, Notes, Term the same libraries, 16-bit build document service: local files, or a link
+ NetBSD on the CMMC-68 · file cache, lock files, lpd, cron, dma
+ DOS · files on hard disk or floppy
+ Workgroup server (gusd): optional, a separate package (dashed) · the same document service, plus logins, roles, ordering of edits and shared stores · runs on a CMMC-68 beside the sessions, or on a machine of its own
+ VT100 terminal → gus session process, plus helpers for long jobs: keys in, screen out
+ PC screen and keyboard → GUS-NU: GUS.EXE, one program
+ gus session process, plus helpers for long jobs → NetBSD on the CMMC-68: files, print jobs, mail
+ GUS-NU: GUS.EXE, one program → DOS: files, printer port
+ gus session process, plus helpers for long jobs ⇢ Workgroup server (gusd): optional, a separate package: sync protocol on a Unix socket or TCP
+ GUS-NU: GUS.EXE, one program ⇢ Workgroup server (gusd): optional, a separate package: sync protocol on · TCP or a serial line

Standalone, the session process is the whole system. With a server, the same document service also sends its operations there in batches.

### Processes on the CMMC-68

| Process | Instances | Role |
| --- | --- | --- |
| Session (`gus`) | One per user | Desk and the modules the user has open, the libraries and the local document service. Running it as the login shell is a stretch goal |
| Module on its own (`guswrite`, `guscalc` and the rest) | When a user starts one by name | The same module in a process of its own, for isolation or for a document that needs the whole address space |
| Job helper | Short-lived, started by a session | Printing and export of long documents, large recalculations, imports and index builds. It tells the session when it is done |
| Batch run (`gus` with a command) | As needed, short-lived | Convert, export, print or query from the shell or `cron` |
| Cache process | None, or one per machine: to be decided in Phase 0 | Would hold dictionaries, indexes and open shared documents once for every session |
| Workgroup server (`gusd`) | None, or one | The optional package: shared library, ordering of edits, presence, messages, shared calendars, logins from other machines |

Three properties follow from this shape.

- **It does not lean on the process limit.** One process per user is enough to run everything, and more are added only where they pay.
- **It shares its code.** The suite is one crunched binary, so its text is in memory once for all users. `guswrite`, `guscalc` and the other names are links to the same binary.
- **It needs nothing running.** With no server installed there is no daemon, no socket and no configuration.

### Layers

| Layer | Provides | Used by |
| --- | --- | --- |
| OS layer (`gusos`) | Files, locks, time, terminal, sockets. The only code with per-platform conditionals | Everything |
| Memory layer (`gusmem`) | Blocks of at most 32 KB reached by handle. Plain heap on the CMMC-68. Conventional memory, EMS or XMS on DOS | Text core, formula core, document service |
| TUI kit (`gustui`) | Terminal drivers, screen differencing, windows, menus, dialogs, widgets, themes, help viewer, command registry, key maps, macro recorder | Every module |
| Text core (`gustext`) | Piece-table rich text, attributes, search, undo, layout into character cells | Write, Notes, Show, Post, Talk, cell editing in Calc and Base |
| Formula core (`gusform`) | Parser, evaluator, floating point on the FPU card or an 8087 when fitted, dependency graph, function library | Calc, Base, fields in Write |
| Document service (`gusdoc`) | Open, apply an operation, journal, history, comments, locks. A local back end and a remote one | Every module, and the server |
| Print core (`gusprint`) | Page layout, font metrics, drivers for PostScript, PDF, PCL and plain text | Every module that prints |

### The document service

- **One interface.** A module opens a document, applies operations and receives operations. It never reads or writes a document file itself.
- **Local back end.** The document is a file plus a journal beside it. A lock file gives the first user who opens it the right to write. Later openers read, and are told who holds it.
- **Remote back end.** The same calls become frames of the sync protocol to a workgroup server, over a Unix socket on the same machine, TCP or a serial line.
- **The server is the same engine.** `gusd` links the document service and adds logins, roles, ordering for many clients and its own stores. A feature built once works standalone and shared.

### A shared cache process, to be decided

Data that every session needs, such as dictionaries, font tables and indexes, can be held in three ways: a private copy in each session, a read-only file that each session maps and the kernel shares, or one cache process that serves them all. A cache process would also be the natural place to hold a document that several users on one machine have open. Each request to it costs a context switch of about 6 ms, so spike 4 measures all three before one is chosen.

### One keystroke

1. The terminal driver delivers the key and the TUI kit maps it to a command.
2. Write applies the insertion through the document service, which updates the copy in memory and adds to the journal buffer.
3. The screen engine sends the changed cells, a few bytes in the common case.
4. With a server, the document service also queues the operation and sends it in the next batch. Other users’ batches arrive the same way and are applied between keystrokes.

### Where data lives

| Data | Location |
| --- | --- |
| A user’s documents | Ordinary files anywhere in the home directory, each with a hidden journal beside it |
| Personal calendar, contacts, tasks, notes | Files under `~/gus/` |
| Settings, key maps, macros, clipboard | `~/.gus/` |
| Documents shared on one machine without a server | Any directory with group permissions, protected by lock files |
| The shared library, messages and shared calendars | The server’s store, `/var/gus/` on the machine that runs `gusd` |

### TUI kit

The kit gives every module the look of Microsoft’s character-mode applications: a menu bar, pull-down menus, dialogs, a status line and overlapping document windows. A VT100 on a serial line is the mandatory baseline. Its feature IDs use the prefix TK.

- **TK-1 Screen engine.** A virtual screen with minimal-update differencing, scroll regions, and insert and delete line.
- **TK-2 Widgets.** Menu bar, pull-downs, context menus, dialogs, buttons, check boxes, radio buttons, text fields, list and combo boxes, scroll bars, tabs, tree, grid, progress bar, status line.
- **TK-3 Windows.** Tiled or overlapping document windows from any mix of modules, with move, size, zoom and next-window commands.
- **TK-4 Keys on a VT100.** PF1 opens the menu bar, PF2 is help, PF3 extends the selection and PF4 opens the command palette. Esc then a letter stands in for Alt.
- **TK-5 Keys on a PC keyboard.** The CUA set: F10 for the menu, F1 for help, Alt+letter, Shift+arrows, Ctrl+Ins and Shift+Ins.
- **TK-6 Key maps as data.** WordStar and 1-2-3 slash-menu maps ship as alternatives, and users can edit their own.
- **TK-7 Command palette.** Typing part of any command name finds and runs it.
- **TK-8 Line speed.** Full frames and shadows at 38,400 baud and plain frames at 19,200. Slower lines are not supported.
- **TK-9 Mouse.** Used on a PC and where a terminal reports it, and never required.
- **TK-10 Help.** Context help in a hypertext viewer. The same sources produce the printed manual through the print core.
- **TK-11 Resources.** Menus, dialogs and messages are defined in text resource files and compiled to a compact form.
- **TK-12 Themes.** Monochrome for the VT100, and 8-colour and 16-colour themes with a blue default.
- **TK-13 Macro recorder.** Records and replays command sequences, stored as text.
- **TK-14 Accessories.** A pop-up calculator, character table, date picker, clipboard history and quick note in every module.
- **TK-15 Linear mode.** A layout without boxes or overlapping windows, for screen readers and braille displays.
- **TK-16 Screen test harness.** A virtual terminal that records screens and byte counts for golden tests.

| Terminal tier | Example | What the kit uses |
| --- | --- | --- |
| T0, mandatory | VT100 on a serial line, monochrome, 7-bit | Bold, reverse, underline, DEC line drawing, the four PF keys, Esc-prefixed commands |
| T1 | VT220, ANSI colour terminal | Colour and function keys |
| T2 | PC screen and keyboard under DOS, xterm-class emulator | 16 colours, the full CUA key set, mouse |

### System tools the suite relies on

The port’s disk root already carries these, by its README. The MRAM root is read-only and smaller, so the suite is installed on a disk root.

| Need | Tool on the CMMC-68 |
| --- | --- |
| Print spooling | `lpd` |
| Scheduled work | `cron` |
| Mail transport and delivery | `dma` as `sendmail`, with `popa3d` and the port’s small `smtpd` |
| Logins from the network | `inetd` with telnet |
| File transfer to and from a PC | `rz` and `sz`, ftp |
| Comparing files | `diff` |
| Checkpoints of files, if wanted | RCS |
| Scripting | `sh`, `awk`, Lua |
| Several programs on one terminal | `tmux` |

## Feature map: components by edition, priority and phase

The first usable release is Desk and Write with PostScript and PDF output, standalone on both platforms, at the end of Phase 1. The whole suite works standalone by the end of Phase 2. The workgroup server and live co-editing arrive in Phase 3.

![Diagram: The whole suite works standalone by Phase 2; the server arrives in Phase 3 (feature map · 4 lanes, 5 build phases, 1 exit gate per phase)](images/chart-39eab7a0712da453.png)

*The text below describes the image above and may be incomplete or inexact.*

+ 1 Foundations · 2 Standalone · 3 Workgroup · 4 Data · 5 Stretch
+ Platform
+ OS and memory · TUI kit · Text core · Local documents · Print core (1 Foundations) (Platform)
+ Formula core · History · Comments · Search · PCL printing (2 Standalone) (Platform)
+ Server: gusd · Sync protocol · Shared library · Roles, logins · Mentions (3 Workgroup) (Platform)
+ Lua macros · Hooks · Document links (4 Data) (Platform)
+ Server on DOS · Latin-1, UTF-8 (5 Stretch) (Platform)
+ Applications
+ Desk · Write · PostScript, PDF · Text printing (1 Foundations) (Applications)
+ Calc · Show · Charts · Suggest mode (2 Standalone) (Applications)
+ Write: co-edit · Calc: co-edit · Presence · Follow mode (3 Workgroup) (Applications)
+ Base · Forms, reports · Mail merge (4 Data) (Applications)
+ Sketch · Equations · External TeX (5 Stretch) (Applications)
+ Tools
+ Designs only (1 Foundations) (Tools)
+ Cards · Cal · Plan · Notes (2 Standalone) (Tools)
+ Talk · Messages · Shared Cal · Shared Plan (3 Workgroup) (Tools)
+ Post · Published forms · Meeting mode (4 Data) (Tools)
+ Critical path · IRC gateway (5 Stretch) (Tools)
+ GUS-NU
+ TUI kit on DOS · Write on DOS (1 Foundations) (GUS-NU)
+ Calc on DOS · Show on DOS · Tools on DOS · Desk on DOS · Term (2 Standalone) (GUS-NU)
+ Server link · Co-editing (3 Workgroup) (GUS-NU)
+ Talk on DOS · PDF on DOS (4 Data) (GUS-NU)
+ Graphic preview (5 Stretch) (GUS-NU)
+ Exit gate
+ Write prints, budgets hold (1 Foundations) (Exit gate)
+ A week of work, no server (2 Standalone) (Exit gate)
+ Four users and a PC co-edit (3 Workgroup) (Exit gate)
+ A user builds a Base app (4 Data) (Exit gate)
+ Items ship one at a time (5 Stretch) (Exit gate)

Each column is a build phase and each row a lane of work. A phase closes only when the exit gate in its bottom cell is met.

### Components

| Component | Module or program | What it delivers | Depends on |
| --- | --- | --- | --- |
| OS and memory layers | `gusos`, `gusmem` | Portability and handle-based memory on both platforms | Nothing |
| TUI kit | `gustui` | The CUA interface on a VT100 and on the PC screen | OS layer |
| Text core | `gustext` | The rich-text editing engine | Memory layer |
| Formula core | `gusform` | The calculation engine | Memory layer |
| Document service | `gusdoc` | Local files with journal, history, comments and locks, and later the link to a server | OS and memory layers |
| Print core | `gusprint` | Page layout, PostScript, PDF, PCL and plain text | Text core |
| Desk | Module of `gus` | Shell, file manager, search, notifications | TUI kit |
| Write | Module | Word processor | Text core, print core |
| Calc | Module | Spreadsheet | Formula core, print core |
| Show | Module | Presentations | Text core, print core |
| Cards, Cal, Plan, Notes | Modules | Contacts, calendar, tasks and notebook, as personal files | Document service, text core |
| Base | Module, Full edition only | Database, forms, reports | Formula core, print core, the database engine |
| Post | Module, Full edition only | Mail | Text core, the system mail agent |
| Workgroup server | `gusd`, a separate package | Shared library, co-editing, presence, messages, shared calendars and tasks | Document service |
| Talk | Module, needs the server | Chat | Workgroup server |
| DOS program | `GUS.EXE` | Desk, Write, Calc, Show, Cards, Cal, Plan, Notes and a terminal module for DOS | The shared code built for 16-bit DOS |

### Priorities within a component

Each component section lists its features in four tiers. Feature IDs are a two-letter prefix and a number, such as WR-12, and the catalogue adds a sub-number per requirement.

- **Core (P0).** The component is not released without it.
- **Standard (P1).** A user coming from a modern suite expects it. It ships in the component’s first or second release.
- **Extended (P2).** Valuable, and admitted when its resource card fits.
- **Stretch (P3).** Built only with spare capacity, and never blocks a gate.

A feature marked “Workgroup” needs the server and arrives with it in Phase 3, whatever its tier. Everything else works standalone. The DOS section lists which features the GUS-NU modules carry.

## Application specifications: Desk, Write, Calc, Base, Show

Five applications cover documents, numbers, data and presentations. Each is a module of the one GUS program and works standalone. Each list below is the seed for that team’s requirement catalogue.

### Desk (DK)

Desk is the session shell: what a user sees at start-up and the way into every other module. Its models are MS-DOS Shell, Norton Commander and the Works launcher.

**Core (P0)**

- DK-1 Home screen: today’s events, tasks due, unread mail, recent documents.
- DK-2 Launcher: open any module or document, and run a configured command.
- DK-3 File manager: two-pane and tree views, copy, move, rename, delete to trash, make directory, permissions.
- DK-4 Quick view: preview any GUS document or text file without opening it for editing.
- DK-5 Settings: terminal type, theme, key map, printer, identity.
- DK-6 Window list: switch between the open windows of any module with one key.

**Standard (P1)**

- DK-7 Search: find documents by name and content under chosen folders, by scanning.
- DK-8 Clipboard: cut and paste between modules as plain text, rich text or a cell range, with a history of recent clips.
- DK-9 Print queue: view and cancel jobs in the system spooler.
- DK-10 Notification centre: reminders, finished jobs and new mail. With the server it adds mentions, assignments, invitations and replies.
- DK-11 Compare: differences between two documents or two versions, side by side.
- DK-12 Locks: show who holds a shared file, and take over a stale lock.

**Extended (P2)**

- DK-13 Shared library browser: shared folders, documents shared with me, recent, favourites, trash. Workgroup.
- DK-14 Share dialog: give people or groups the viewer, commenter, editor or owner role. Workgroup.
- DK-15 Activity view: who changed what in a folder or document.
- DK-16 Archive and transfer: front ends to `tar`, DOS floppies, and `rz` and `sz`.
- DK-17 A search index over the user’s documents, rebuilt overnight.

**Stretch (P3)**

- DK-18 Session resume after a dropped line, and GUS as the login shell.
- DK-19 Server administration panel. Workgroup.

### Write (WR)

Write is a styles-first word processor. The screen shows structure and emphasis in character cells, and the print core lays out the same styles in proportional type for PostScript and PDF. Its model for the interface is Word 5.5.

A document is a sequence of paragraphs. Each paragraph carries a named style, each run of characters carries attributes, and objects such as footnotes, fields and tables sit inline. The budgeted document is 250 KB of text, about 100 pages. Typing is L1 and independent of document length. Repagination, spelling marks and word counts are idle-time work.

**Core (P0)**

- WR-1 Editing: insert and overtype, selection, cut, copy, paste, unlimited undo and redo, word wrap.
- WR-2 Character attributes: bold, italic, underline, superscript, subscript and monospace, shown with terminal attributes.
- WR-3 Paragraph styles: body, four heading levels, bulleted and numbered lists with nesting, quotation, code, caption, title. Styles live in a style sheet file.
- WR-4 Find and replace: plain text and regular expressions, by style or attribute.
- WR-5 Page setup: paper, margins, headers, footers, page numbers.
- WR-6 Page preview: the true line and page breaks from the print core, shown in text.
- WR-7 Print and export: PostScript to a printer, PDF to a file, plain text to a line printer.
- WR-8 Files: native format, plus plain text and Markdown import and export.
- WR-9 Spelling: marks while typing and a correction dialog, with a personal dictionary.
- WR-10 Autosave and crash recovery from the journal.
- WR-11 File locking: a second user who opens the document reads it and sees who is editing.

**Standard (P1)**

- WR-12 History: timeline, named versions, compare, restore.
- WR-13 Comments: notes on a range, with reply and resolve.
- WR-14 Suggest mode: tracked insertions and deletions, accepted or rejected singly or together. A file passed between two people carries its suggestions.
- WR-15 Tables: grid editing with line-drawing characters, header rows, alignment, simple formulas through the formula core.
- WR-16 Footnotes.
- WR-17 Outline view: collapse, expand, promote, demote and move sections.
- WR-18 Fields: date, page, page count, title, author, cross-reference, table of contents.
- WR-19 Templates: letter, memo, report, article, fax cover, and the user’s own.
- WR-20 Word count and readability statistics.
- WR-21 Filter the selection through any command, such as `sort` or `fmt`.
- WR-22 PCL printing.
- WR-23 Sections with their own page setup, columns, keep-with-next and widow control.
- WR-24 Co-editing with collaborators’ cursors and a presence list. Workgroup.
- WR-25 Mentions and assignments in comments, and changes since my last visit. Workgroup.

**Extended (P2)**

- WR-26 Mail merge from Base, Cards or a CSV file, to print or to Post.
- WR-27 Live links: a table or chart drawn from a Calc range or a Base query, refreshed on open and before printing.
- WR-28 Thesaurus, and a style checker in the tradition of `style` and `diction`.
- WR-29 Hyphenation in print.
- WR-30 Images: a placeholder on screen, an EPS file included in PostScript output.
- WR-31 Master documents: a book built from chapter files.
- WR-32 RTF import and export, and export as TeX and troff source.
- WR-33 Index entries and a generated index.

**Stretch (P3)**

- WR-34 Equations: typed as TeX mathematics and set in print by a small formula layout.
- WR-35 Bibliography from a BibTeX file.
- WR-36 Import of WordPerfect 5.1 and WordStar files.
- WR-37 A reveal-codes pane showing style and attribute boundaries.

### Calc (CA)

Calc is a spreadsheet with incremental recalculation. Its models are 1-2-3 and Multiplan for the feel and today’s function vocabulary for the formulas.

Numbers are IEEE doubles. They are computed on the FPU card or an 8087 when one is fitted and in software otherwise, with a fast path for integers. A sheet addresses 8,192 rows by 256 columns. The budgeted workbook is 20,000 filled cells, a starting figure. Recalculation of a large workbook runs in idle slices while the grid stays usable.

**Core (P0)**

- CA-1 Grid editing: enter, edit, copy, move, fill, fill series, insert and delete rows and columns, undo.
- CA-2 Formulas: A1 references, relative and absolute, ranges, names, references across sheets, error values.
- CA-3 Functions: about 100 in the first release, covering arithmetic, statistics, text, dates, logic, lookup and finance.
- CA-4 Recalculation: a dependency graph, only what changed, in idle slices that yield to typing, with an indicator while values are stale.
- CA-5 Formats: number, currency, percent, date, time, text, alignment, column width, bold.
- CA-6 Several sheets in one workbook.
- CA-7 Sort, find and replace, go to.
- CA-8 Frozen titles and split windows.
- CA-9 Print and export: tables with repeated titles as PostScript, PDF and plain text.
- CA-10 Files: native format, CSV and TSV.
- CA-11 File locking, as in Write.

**Standard (P1)**

- CA-12 Filters and subtotals.
- CA-13 Charts: bar, line, scatter and pie, as character graphics on screen and as vector drawings in PostScript and PDF.
- CA-14 Cell notes.
- CA-15 History per workbook, with who and when for any cell.
- CA-16 Cell protection.
- CA-17 Data validation: lists, ranges, dates.
- CA-18 Conditional formatting by attribute and colour.
- CA-19 WK1, SYLK and dBase import and export, and import from the `sc` spreadsheet the port already carries.
- CA-20 A 1-2-3 slash-menu key map.
- CA-21 About 50 further functions.
- CA-22 Co-editing: cell-level operations, each collaborator’s cell cursor shown, filter views private to each user. Workgroup.

**Extended (P2)**

- CA-23 Crosstab tool, the equivalent of a pivot table.
- CA-24 Goal seek and what-if tables.
- CA-25 References to other workbooks, and Base query results placed in a range.
- CA-26 Array formulas.
- CA-27 Sparklines in cells, drawn with block characters.
- CA-28 Protected ranges by role. Workgroup.

**Stretch (P3)**

- CA-29 Linear solver.
- CA-30 A decimal number type for currency columns.

### Base (BA)

Base is a database with forms and reports, and a way to bundle them into small applications. Its models are dBase, Paradox, FoxPro and Q&A. Base ships in the Full edition only.

Several users on one CMMC-68 share a database through the engine’s own file locking, with no server. The starting target is 50,000 records per table with indexed look-ups in L2. Reports stream their output. The engine decision is open: SQLite’s own [footprint page](https://sqlite.org/footprint.html) lists size-optimised builds of 590 KB to 750 KB on current 64-bit compilers, which would fit inside the suite’s 4 MB of text. Spike 7 measures it on the CMMC-68.

**Core (P0)**

- BA-1 Tables with typed fields: text, integer, number, date, time, yes/no, choice, memo, link to another table.
- BA-2 A browse grid and a form view for every table, generated automatically.
- BA-3 Indexes and sort orders.
- BA-4 Query by example: fill in a blank form or grid row to filter, and save the query.
- BA-5 Form designer: fields and labels placed on a screen, tab order, required fields, validation rules, pick lists, defaults.
- BA-6 Report writer: banded reports with page and group headers and footers, totals and counts, sent to PostScript, PDF, plain text or a file.
- BA-7 Use by several people on one machine, with a warning when a record changed under the user.
- BA-8 CSV and dBase import and export.
- BA-9 Batch mode: run a query or report from the shell and from `cron`.

**Standard (P1)**

- BA-10 Relations and look-ups between tables, with subforms for one-to-many.
- BA-11 Calculated and summary fields through the formula core.
- BA-12 Labels, envelopes and form letters.
- BA-13 Menus that bundle forms, queries and reports into an application with its own menu bar.
- BA-14 Access per table, form and report by group.
- BA-15 Audit trail: who changed which record and when.
- BA-16 A query language for those who want one: SQL, if SQLite is chosen.

**Extended (P2)**

- BA-17 Crosstab reports, and charts in reports.
- BA-18 Triggers: run a command or hook when a record is added or changed.
- BA-19 Published forms: a form sent to other users, with replies landing in a table.
- BA-20 A data dictionary printout.
- BA-21 Use from other machines through the workgroup server. Workgroup.

### Show (SH)

Show builds presentations from an outline, presents them on a terminal or PC screen, and prints them through the print core. Its model for authoring is Harvard Graphics.

**Core (P0)**

- SH-1 Outline editing: slides with a title, bullets to three levels and speaker notes.
- SH-2 Slide view: one slide per screen, as the audience will see it.
- SH-3 Presenting on the screen: titles in block letters, step-by-step reveal, next, previous, go to.
- SH-4 Print and export: slides in landscape with large type, handouts at 2, 4 or 6 to a page and notes pages, as PostScript and PDF.
- SH-5 Files: native format, and import from a Write outline or Markdown.

**Standard (P1)**

- SH-6 Presenter view on a second terminal line: notes, next slide, elapsed time.
- SH-7 Layouts: title, bullets, two columns, table, chart, quotation, code.
- SH-8 Themes for the screen and for print.
- SH-9 Tables and charts linked from Calc.
- SH-10 Follow mode: every attendee’s screen follows the presenter’s slide. Attendees can break away and rejoin. Workgroup.
- SH-11 Co-editing and comments, as in Write. Workgroup.

**Extended (P2)**

- SH-12 Meeting mode: agenda, timer, a shared notes page and chat around a presentation. Workgroup.
- SH-13 Slides exported as plain text or Markdown.

## Personal and group tools: Post, Cal, Cards, Plan, Notes, Talk

Five of the six tools work standalone on a user’s own files, and gain shared data when a workgroup server is present. Talk alone needs the server.

### Post (PO)

Post reads and writes mail and leaves transport to the system. On the CMMC-68 it reads the local mailbox and submits through `sendmail`, which the port provides as `dma`. Post is in the Full edition only. Mail providers that require TLS are reached through a gateway machine on the local network.

**Core (P0)**

- PO-1 Folders and a message list with read, flagged and answered marks, over mbox files.
- PO-2 Reading: headers, plain text, folded quotations, attachments saved or opened in the right module.
- PO-3 MIME: multipart messages, base64 and quoted-printable, HTML shown as text.
- PO-4 Compose, reply, reply to all and forward, using the text core editor with spelling and signatures.
- PO-5 Attach files.
- PO-6 Address completion from Cards.
- PO-7 New-mail notification on Desk.

**Standard (P1)**

- PO-8 Conversation threading.
- PO-9 Search by sender, subject, body and date.
- PO-10 Rules that file, flag, forward or discard by sender, subject or list.
- PO-11 Templates and stock replies.
- PO-12 Send later, and absence replies.
- PO-13 Calendar invitations shown in the message, with accept, decline and propose sent back as iCalendar.
- PO-14 Distribution lists and aliases.
- PO-15 Print a message or a thread.

**Extended (P2)**

- PO-16 Remote mailboxes over POP3 or IMAP on the local network.
- PO-17 Turn a message into a note or a task.
- PO-18 Labels in addition to folders.
- PO-19 A link with a role instead of an attached copy, for recipients on the same server. Workgroup.

**Stretch (P3)**

- PO-20 Signing and encryption through an external PGP program.

### Cal (CL)

Cal keeps a user’s calendars as files and exchanges invitations as iCalendar. With the server, calendars can be shared.

**Core (P0)**

- CL-1 Day, week, month and agenda views.
- CL-2 Events with title, time, place, notes, an all-day flag and a private flag.
- CL-3 Repeating events: daily, weekly, monthly or yearly, with an interval, an end date or count, and exceptions.
- CL-4 Reminders through Desk notifications.
- CL-5 Several calendars per user, each with its own mark.
- CL-6 iCalendar import and export.

**Standard (P1)**

- CL-7 Print: day, week and month pages, and a plain agenda.
- CL-8 A command-line agenda for login scripts, `gus cal today`.
- CL-9 Tasks from Plan shown on their due dates.
- CL-10 Time zones from the system zone database.
- CL-11 Invitations by mail through Post: accept, decline, tentative.
- CL-12 Shared calendars with roles, and colleagues’ calendars side by side. Workgroup.
- CL-13 Free/busy look-up and find-a-time across attendees. Workgroup.

**Extended (P2)**

- CL-14 Working hours and public holidays.
- CL-15 Meeting notes: a Notes page created from an event, with attendees and agenda filled in.
- CL-16 Rooms and equipment as bookable resources. Workgroup.
- CL-17 Delegation, and appointment slots that others can book. Workgroup.

### Cards (CD)

Cards is the address book.

**Core (P0)**

- CD-1 Contacts with names, organisation, phones, postal and mail addresses, notes.
- CD-2 Several books per user.
- CD-3 Search and find-as-you-type.
- CD-4 vCard import and export.

**Standard (P1)**

- CD-5 Groups and distribution lists, used by Post and Cal.
- CD-6 Merging of duplicates.
- CD-7 Labels, envelopes and phone lists in print.
- CD-8 Custom fields.
- CD-9 Birthdays and anniversaries shown in Cal.
- CD-10 Shared books, and a directory of workgroup users with their presence. Workgroup.

**Extended (P2)**

- CD-11 History with a contact: mail, meetings and documents.
- CD-12 Dial a number through a modem.

### Plan (PL)

Plan tracks tasks for one person, and for a team when the server is present.

**Core (P0)**

- PL-1 Task lists with title, notes, due date, priority and status.
- PL-2 Subtasks as an outline.
- PL-3 My tasks across all lists, sorted by due date.
- PL-4 Reminders.

**Standard (P1)**

- PL-5 Board view: columns by status, cards moved with the keyboard.
- PL-6 Repeating tasks.
- PL-7 Tags and filters.
- PL-8 iCalendar task import and export.
- PL-9 Tasks created from mail and notes, linked back to their source.
- PL-10 Shared lists with assignees, and tasks created from comments and chat. Workgroup.

**Extended (P2)**

- PL-11 A text Gantt chart with dependencies.
- PL-12 Print: lists, boards and Gantt charts.
- PL-13 A time log per task, exported to Calc.

**Stretch (P3)**

- PL-14 Critical path and resource levelling.

### Notes (NT)

Notes is a notebook: pages of rich text linked like a wiki, with an outliner.

**Core (P0)**

- NT-1 Notebooks of pages, each a small document in the Write format.
- NT-2 Links between pages typed as `[[page name]]`, with backlinks listed on each page.
- NT-3 Outliner mode: collapse, expand and move branches.
- NT-4 Tags.
- NT-5 Quick capture from any module through the accessory, and from the shell.

**Standard (P1)**

- NT-6 A daily journal page.
- NT-7 Templates, including meeting notes.
- NT-8 Links to any GUS object: document, range, record, event, message.
- NT-9 Full-text search.
- NT-10 Export of a page or notebook to Write or Markdown.
- NT-11 Shared notebooks with co-editing, comments and history. Workgroup.

**Extended (P2)**

- NT-12 Checklists that stay in step with Plan.
- NT-13 A notebook published as static HTML.

### Talk (TA)

Talk is persistent group chat. It exists only with a workgroup server, which keeps the history, so every Talk feature is a Workgroup feature.

**Core (P0)**

- TA-1 Channels and direct messages, with history kept on the server as plain text logs.
- TA-2 Presence: online, idle or away, with a status line.
- TA-3 Unread markers, and mention alerts on Desk.
- TA-4 Posting from the shell with `gus talk send`, so scripts and `cron` jobs can report.

**Standard (P1)**

- TA-5 Threads: replies attached to a message.
- TA-6 A chat pane beside any shared document.
- TA-7 Links to documents, shown with their title and checked against the reader’s role.
- TA-8 Search.
- TA-9 Pinned messages and a channel topic.
- TA-10 Private channels by invitation.

**Extended (P2)**

- TA-11 Bots: any program that reads and writes lines.
- TA-12 A mail digest of missed mentions.

**Stretch (P3)**

- TA-13 A subset of the IRC protocol, so standard clients can join.

### Services shared by every module

| Service | Prefix | Standalone | With the server |
| --- | --- | --- | --- |
| Notifications | NS | Reminders, finished jobs and new mail, on the Desk status line and in the notification centre | Adds mentions, assignments, invitations and replies from other users |
| Comments | CM | Notes on any document, anchored so that they move with edits | Threads between users, with mentions |
| Search | CT | A scan of the chosen folders, with an optional overnight index | One index over the shared library, messages and shared calendars, filtered by role |
| Links | LK | A `gus:` address for any object in the user’s files | The same for shared objects |
| Hooks | HK | A script run on an event in the user’s own session | Scripts run by the server on shared events |

## Collaboration: sync model, protocol, history, offline

Every document is a snapshot plus a journal of operations. Standalone, the journal gives undo, history and crash recovery. With a workgroup server, the same operations are ordered by the server and sent to every client that has the document open.

### Three levels of sharing

| Level | Needs | What users get |
| --- | --- | --- |
| Files with locks | Nothing | One writer at a time. Others read and see who is editing. It works between users of one CMMC-68 and on any shared disk |
| Exchange of changes | Any way to move a file | A copy edited elsewhere comes back as a packet of operations and is merged, by floppy, mail or file transfer |
| Live co-editing | The workgroup server | Several writers at once, with cursors, presence, comments between users and one shared history |

### Sync model

1. **Replicated copies.** Each client holds a full local copy and applies its own edits at once, so typing never waits for the network.
2. **Central order.** The server gives each accepted batch of operations the next revision number.
3. **Transformation.** A batch made against revision r is transformed against the batches after r before it is applied. Clients transform incoming batches against their own unacknowledged one.
4. **One batch in flight.** A client sends one batch, waits for the acknowledgement and composes further edits meanwhile.

This is the client-server form of operational transformation described in the [Google Wave whitepaper](https://svn.apache.org/repos/asf/incubator/wave/trunk/whitepapers/operational-transform/operational-transform.html?p=1400000). There, waiting for the acknowledgement lets the server keep a single history instead of state per client. It suits both targets: client state is the document plus one pending batch, and the server keeps one history per document.

### Why not a CRDT

The [Eg-walker paper](https://arxiv.org/html/2409.14252v1) by Gentle and Kleppmann sets out the trade-off. Operational transformation needs little memory, while CRDTs keep an identifier for every character in memory and on disk. Memory per document is the scarce resource on DOS, so GUS takes the first branch.

The same paper shows the cost. Merging long-diverged branches by transformation grows at least quadratically, and took an hour on one of its traces. GUS limits that risk in three ways.

- Each side of an offline merge is composed into one run-length operation first. The Wave design composes pending operations and transforms large ones in a linear pass.
- Detached work is bounded by policy, with a warning at 5,000 operations or 30 days as starting values.
- Spike 9 replays worst-case traces. Every batch keeps its base revision on the wire, so an event-graph merge can later replace the server’s merge routine without changing clients.

### Data types

| Type | Used by | Operations | Conflict rule under co-editing |
| --- | --- | --- | --- |
| Rich text sequence | Write, Notes, Show, comments, Post drafts | Retain, insert, delete and set attributes over runs. Paragraph properties ride on paragraph marks | Transformed. Ties are broken by server order |
| Grid | Calc | Set cell, clear range, insert or delete rows and columns, format range, add or rename sheet | Addresses are transformed through structure changes. Two writes to one cell: the later in server order wins and the other author is told |
| Record set | Cal, Cards, Plan, shared Base forms | Add record, delete record, set field | Last writer wins per field in server order. Delete beats update. Conflicts are logged |
| Append log | Talk, activity views | Append | Server order |
| Checked-out object | Form and report designs, style sheets, templates, macros | Check out, check in | One editor at a time. Others read, and see who holds it |

### The server

`gusd` is one process with one event loop. It is specified to be small enough to run on a CMMC-68 beside four sessions, and portable enough to run on a machine of its own.

| Property | Design |
| --- | --- |
| Size | One process inside the suite’s per-process budget. It caps the documents held in memory and writes the least recently used back to disk |
| Engine | The same document service the clients use, with ordering for many clients |
| Stores | Shared library, messages, shared calendars and tasks, address books, all as journalled files |
| Dependencies | The OS layer only. Printing, mail and scheduling stay with each client’s own system |
| Placement | On the CMMC-68 that serves the terminals, or alone on another CMMC-68 or any POSIX machine |
| Packaging | A separate package. A site that wants only the standalone suite never installs it |

### Wire protocol

The GUS sync protocol runs over any reliable byte stream: a Unix socket or TCP. On a serial line at 38,400 or 19,200 baud, a framing layer adds sequence numbers, a CRC-16 and retransmission.

- **Frames.** A type byte, a channel number, a length and a payload. All integers are variable-length. The maximum frame size is negotiated: 1 KB by default on DOS and 4 KB elsewhere.
- **Channels.** One connection carries every document and service, so a DOS PC needs a single connection.
- **Flow control.** Snapshots move in windowed chunks, so a client can stream them to disk.
- **Batching.** A client sends at most one batch every 100 ms, five clock ticks on the CMMC-68. Each batch costs every process it reaches a context switch of about 50,000 cycles. A batch holding one typed character is about 12 bytes, an estimate.
- **Reference code.** Codec and transform are portable C89 with caller-provided buffers and no heap use.

| Message | Sent by | Purpose |
| --- | --- | --- |
| HELLO | Both | Version, capabilities, frame size, link speed hint |
| AUTH | Both | Challenge and response. The password itself is never sent |
| OPEN, CLOSE | Client | Attach to a document or service channel, stating the last revision held |
| SNAPSHOT, CATCHUP | Server | The whole document in chunks, or only the batches after the client’s revision |
| OP | Client | One composed batch with its base revision and client sequence number |
| ACK | Server | The revision given to the client’s batch |
| REMOTE | Server | Another author’s batch, with revision and author |
| PRESENCE | Both | Cursor, selection and viewport, coalesced and rate-limited to the link |
| CHECK | Both | A checksum of the document at a revision, to detect divergence |
| NOTIFY | Server | Mentions, invitations, messages |
| PING | Both | Liveness and round-trip time |

### Journal and history

A stored document is a snapshot at some revision plus a journal of the batches after it. Each journal entry records revision, author, time and operations. A snapshot is written when idle, at close and every 1,000 batches, a starting value. The local back end and the server use the same format.

- **History.** Timeline, named versions, restore, comparison of two revisions, and authorship of a paragraph or cell all read the journal.
- **Undo.** Undo is per user. It applies the inverse of the user’s own last operation, transformed to the present, and never removes a colleague’s work.
- **Retention.** Old history is thinned to hourly and then daily steps after an age set in the settings.

### Presence and follow mode

Under co-editing each collaborator gets a mark with initials on a monochrome terminal and a colour where there is one. Cursors and selections are drawn in the text or grid, and the status line lists who is present. Follow mode locks a user’s view to a colleague’s, which is also how Show broadcasts a presentation.

### Offline work and exchange without a network

1. A client cut off from the server keeps working. Its operations collect in the journal beside its copy.
2. On reconnection the client states its base revision, receives the catch-up, and submits its composed batch for transformation.
3. The user sees a summary of what was merged. Conflicts in grids and record sets are listed for review.
4. With no link at all, the client exports its journal as a packet file. The file travels by floppy, mail or any file transfer. The other copy, on a server or on another standalone machine, merges it and answers with a return packet.

### Failure handling

| Failure | Recovery |
| --- | --- |
| Server crash or restart | It replays each journal from the last snapshot. Clients reconnect with their revision and resend the unacknowledged batch, which its sequence number makes safe to repeat |
| Server unreachable | The client carries on against its local copy and journal, exactly as when offline |
| Client crash | The journal restores unsaved edits at next start |
| Divergence found by CHECK | The client discards its copy, reloads the snapshot and reapplies its pending batch. The event is logged |
| Power loss | The journal is appended at once and forced to disk every second, so at most one second of edits can be lost. Clients keep acknowledged batches until a CHECK confirms them on disk, and resend them after a restart |
| Stale lock file | Desk shows the holder and the age of the lock, and the user can take it over |

### Features (SY)

**Core (P0)**

- SY-1 The rich text type with apply, compose and inverse.
- SY-2 The local back end: file, journal, snapshot, crash recovery.
- SY-3 Lock files with holder and age.
- SY-4 Undo and redo from the journal.

**Standard (P1)**

- SY-5 The grid type and the record-set type.
- SY-6 The history interface: timeline, named versions, restore, compare, authorship.
- SY-7 Comment anchors that move with edits.
- SY-8 Packets of changes exported and merged, with a merge summary.

**Workgroup (Phase 3)**

- SY-9 Transform for all three types, with a randomised convergence fuzzer and a conformance suite of recorded sessions.
- SY-10 The one-batch-in-flight client and the remote back end.
- SY-11 `gusd`: ordering, journals, snapshots and the cap on documents in memory.
- SY-12 Unix-socket, TCP and serial transports.
- SY-13 Logins, and roles checked on every operation.
- SY-14 Presence and collaborators’ cursors.
- SY-15 Checksum exchange to detect divergence.
- SY-16 Offline journals merged on reconnection.
- SY-17 Messages, notifications and shared record stores.

**Extended (P2)**

- SY-18 Follow mode.
- SY-19 History thinning and retention settings.
- SY-20 Check-out locks for design objects.

**Stretch (P3)**

- SY-21 Partial copies: a client subscribes to part of a large workbook.
- SY-22 Links between two servers.
- SY-23 The server built for DOS, to run on a dedicated PC.

## File formats and interchange

Native files are line-oriented ASCII text with one logical unit per line, so standard Unix tools work on them. Every file name fits the DOS 8.3 rule.

### Native formats

| Extension | Holds | One line is |
| --- | --- | --- |
| `.gw` | Write document, Notes page | A paragraph: a style tag, then text with inline marks |
| `.gc` | Calc workbook | A cell: address, formula or value, cached result, format |
| `.gs` | Show deck | A slide title, a bullet or a note |
| `.gb` | Base definitions: tables, forms, reports, menus. The data sits beside it in the engine’s own file | A definition statement |
| `.gss` | Style sheet | A style: screen attributes and print settings |
| `.gt` | Template | The same as the document type it creates |
| `.grc` | TUI resources | A menu item or a dialog control |
| `.gk`, `.gm` | Key map, macro | A binding, a command |
| `.gj`, `.gsp` | Journal, sync packet | Binary, each with a dump tool |

A Write document looks like this:

```text
%gus write 1
%title Third-quarter report
%style report.gss
%page a4 margins=25mm
@h1 Results
@p Sales rose \b{12 per cent} over the second quarter.\fn{Unaudited figures.}
@li Hardware grew in every region
@li2 Fastest in the north
@table link=gus:/finance/q3.gc#Summary!B2:F9
```

A Calc workbook uses tab-separated fields:

```text
%gus calc 1
%sheet Summary
B2    "Revenue"
C2    =SUM(Detail!C2:C40)    18250.00    #,##0.00
```

### Format rules (FF)

- FF-1 Files are ASCII with LF line ends. CR LF is accepted on input and written on DOS. Bytes above 127 are kept as they are and not interpreted.
- FF-2 Header lines begin with `%` and content lines with a tag. A backslash introduces an inline mark or escapes a character.
- FF-3 A reader keeps header lines and marks it does not understand and writes them back unchanged, so an old program does not damage a new file.
- FF-4 The first line carries a version number. A program refuses a major version it does not know and says so.
- FF-5 Extensions have at most three characters, and nothing depends on letter case or long names. The long title is kept inside the document.
- FF-6 Cached results in `.gc` files let `awk` and `grep` read values without a formula engine.
- FF-7 Each program converts in batch mode with `--import` and `--export`, from standard input to standard output.
- FF-8 Every binary format has a written specification and a dump tool that prints it as text.

### Interchange

| Where the filter runs | Read and written | Written only |
| --- | --- | --- |
| CMMC-68 and DOS | Plain text, Markdown, CSV, TSV, iCalendar, vCard | PostScript, PCL, plain printer text |
| CMMC-68 only | RTF, WK1, SYLK, dBase, `sc` files, mbox, MIME | PDF, HTML, TeX and troff source |
| A modern machine beside it | DOCX, XLSX, ODT and ODS, through a converter kit such as a custom reader and writer for pandoc | None |

## Printing, PostScript and PDF

The print core lays out pages itself and writes PostScript and PDF directly, so both work on a CMMC-68 with nothing else installed. PostScript printing and PDF export are Core features of the Full edition.

### Why a built-in formatter

| Option | For | Against |
| --- | --- | --- |
| Built-in formatter | No other program, font files or disk space. It runs inside the session in idle slices. The same code prints from DOS. Page breaks shown on screen are the true ones | Layout code to write and own. Plainer typography than a typesetter |
| External troff or TeX run as a job | Mature typography and equations | Each run starts several programs at about 0.58 s apiece, needs its fonts and macros on disk, and does nothing for DOS |

The built-in formatter is the default, and the decision closes in Phase 0. TeX and troff remain export formats, for a document that deserves a typesetter on another machine.

### Features (PR)

**Core (P0)**

- PR-1 Paragraph layout with font metrics: line breaking, justification, alignment, indents, tabs, line and paragraph spacing. All arithmetic is in integers, in thousandths of a point.
- PR-2 Page layout: margins, headers, footers, page numbers, page breaks, widow and orphan control, keep-with-next.
- PR-3 Fonts: Times, Helvetica and Courier in four styles each, plus Symbol, with their width tables built into the program.
- PR-4 PostScript driver: Level 1 output using the printer’s resident fonts, sent through the spooler on the CMMC-68 and to a printer port on DOS.
- PR-5 PDF driver: files that use the standard fonts with nothing embedded.
- PR-6 Text driver: monospace pages for a line printer on a parallel port, with bold and underline by overstrike.
- PR-7 Preview: the laid-out pages shown in character cells, with the true line and page breaks.
- PR-8 Lists, tables with wrapped cells and rules, and footnotes.

**Standard (P1)**

- PR-9 PCL driver for LaserJet-class printers, using their resident fonts.
- PR-10 Vector drawing for charts: lines, bars, wedges and text.
- PR-11 Fields resolved in two passes: page count, cross-references, table of contents.
- PR-12 Several pages to a sheet for handouts, and label and envelope layouts.
- PR-13 Columns, and sections with their own page setup.
- PR-14 Printing as background work, with a notification when the job reaches the spooler.

**Extended (P2)**

- PR-15 Hyphenation for English.
- PR-16 Kerning pairs.
- PR-17 EPS files placed in PostScript output.
- PR-18 Compressed PDF streams.
- PR-19 PDF outlines and links from headings and cross-references.
- PR-20 A dot-matrix driver using the printer’s own fonts.

**Stretch (P3)**

- PR-21 Formula layout for equations.
- PR-22 Text outside ASCII, with downloaded fonts.
- PR-23 A job that hands exported TeX or troff source to a typesetter installed on the machine.

### Output devices

| Device | Path |
| --- | --- |
| PostScript printer | PostScript driver, then `lpd` on the CMMC-68 or a printer port on DOS |
| PDF file | PDF driver |
| LaserJet-class printer | PCL driver |
| Line printer on a parallel port | Text driver |
| Terminal or PC screen | Preview in character cells |

PostScript and PDF come first, then PCL and the parallel line printer, which is the owner’s order of need.

### Exports for typesetting elsewhere

Write, Show and Calc export TeX and troff source, each against a small published macro file. The exports are text conversions and cost little to build or to run.

## GUS-NU: the DOS edition

GUS-NU (Groupware for Unix Systems, Not Unix) is the DOS edition. Every GUS-NU module edits and prints locally, on a PC with no link to any other machine. Features are trimmed to fit 640 KB. Nothing is replaced by a terminal session.

### What a PC can do

| Mode | Needs | The user gets |
| --- | --- | --- |
| Standalone | An 8088 with 640 KB | Desk, Write, Calc, Show, Cards, Cal, Plan and Notes on local files, with printing |
| Linked to a workgroup server | Also a network card with a packet driver, or a serial line | Co-editing, the shared library, messages, shared calendars and tasks, Talk |
| Terminal | Also a serial line or network link to a CMMC-68 | The Term module reaches Base and Post, which have no DOS version |

### What the GUS-NU modules carry

| Module | Carries | Leaves out |
| --- | --- | --- |
| Write | WR-1 to WR-20 and WR-22, with WR-24 and WR-25 when linked | Filtering through commands, mail merge, live links, hyphenation, master documents, RTF |
| Calc | CA-1 to CA-14, CA-16 and CA-20, with CA-22 when linked | History per cell, validation, conditional formats, WK1 and dBase filters, crosstabs |
| Show | SH-1 to SH-5, SH-7 and SH-8, with SH-10 when linked | Presenter view on a second screen, linked charts |
| Cards, Cal, Plan, Notes | Their Core tiers | Printing beyond plain lists, invitations by mail |
| Desk | DK-1 to DK-8 and DK-10 | Print queue, compare, activity view, archive tools |
| Term | VT100 emulation over a serial line or TCP, file transfer, printer pass-through | Local editing, which the other modules provide |

Base and Post are not built for DOS. Mail between workgroup users reaches a PC as server messages.

### Engineering features (LT)

**Core (P0)**

- LT-1 One real-mode 8086 program in the large memory model, with an overlay per module. The baseline build uses no 286 instructions.
- LT-2 Documents held in conventional memory, with EMS or XMS used automatically when present.
- LT-3 Screen output written directly to video memory, with a snow-free option for CGA, 43-line and 50-line modes, and mouse support.
- LT-4 File names in 8.3 form, with the long title kept in the document header.
- LT-5 Printing to a parallel or serial port, as plain text and as PostScript.
- LT-6 An 8087 used when fitted, and software floating point otherwise.
- LT-7 Installation from two 720 KB floppies. Write also runs from floppies.

**Standard (P1)**

- LT-8 PCL printing.
- LT-9 A swap file for documents larger than memory.
- LT-10 Exchange of changes with another machine by packet file on floppy.
- LT-11 The Term module.

**Workgroup (Phase 3)**

- LT-12 The remote back end over packet-driver TCP/IP with mTCP, or over a serial line with GUS framing.
- LT-13 One connection shared by all open documents.
- LT-14 Co-editing of documents up to the standalone size limit.

**Extended (P2)**

- LT-15 PDF export.
- LT-16 Talk.

**Stretch (P3)**

- LT-17 A graphical page preview on the PC’s graphics adapter.
- LT-18 A 32-bit build for 386 machines, made only if the 16-bit budgets fail at the gate.

The [mTCP documentation](https://sunsite3.icm.edu.pl/packages/freedos/net/mtcp/2025-01-10/mTCP_2025-01-10.pdf) says the library was released under the GNU General Public License version 3 in 2011. The owner accepts GPL components, so mTCP is the default for the DOS link.

## Security, accounts and administration

Standalone, GUS adds nothing to the system’s own protection: files belong to users and groups, and locks are advisory. The workgroup server adds logins and roles. Nothing is encrypted by default, in keeping with the port’s own services, which its README describes as meant for a private network.

| Area | Standalone | With the workgroup server |
| --- | --- | --- |
| Identity | The system account that runs the session. On DOS, a name typed in the settings | A login to `gusd` by challenge and response, so no password crosses the link |
| Access | File permissions and groups | Viewer, commenter, editor and owner roles per document and folder, held by users or groups |
| Concurrent use | Lock files | Ordered operations, each checked against the sender’s role |
| Link privacy | Not applicable | An optional stream cipher, chosen in Phase 0 from designs built on add, rotate and exclusive-or |
| Audit | The journal of each document | Logins, sharing changes and refusals in the server’s log |
| Backup | Ordinary file backup. Journals sit beside their documents | The server pauses, and its store is copied as plain files |
| Retention | A trash folder emptied after 30 days, a starting value | The same on the server, with thinning of old history |

Access from outside the local network goes through a gateway on another machine. Public-key handshakes are expected to be too slow on a 68010 and are excluded unless Phase 0 measures otherwise.

### Administration features (AD)

**Core (P0)**

- AD-1 An installer for the disk root that adds the crunched binary, its links and its data files.
- AD-2 Migration between format versions.
- AD-3 A journal check and repair command.

**Workgroup (Phase 3)**

- AD-4 Server set-up: users, groups, store location, listening addresses.
- AD-5 A status command: sessions, open documents, memory in use.
- AD-6 Export and restore of single documents or the whole store.

**Extended (P2)**

- AD-7 Health checks run from `cron`.
- AD-8 Usage statistics, to guide the budgets.

## Work packages, team boundaries, interface contracts and roadmap

Eight teams can work in parallel after Phase 0, because every dependency between them is one of ten written interface contracts with a stub behind it. Clients come first: no team works on the server until Phase 3.

### Teams

Every team builds and tests its code for both targets from the first day. Team A owns the code that exists only for DOS.

| Team | Owns | Output of Phase 1 | Later phases |
| --- | --- | --- | --- |
| A Platform | OS layer, memory layer, build, crunch link layout, DOS overlays, CI in the emulators | Both targets building, with budgets enforced in CI | Installer, Term module |
| B Interface | TUI kit, resources, help viewer, accessories, Desk | The kit on a VT100 and on the PC screen, and Desk | Search, notifications, linear mode |
| C Text | Text core, Write, Notes | Write standalone on both platforms | History views, suggest mode, Notes |
| D Numbers | Formula core, Calc, charts | Formula core with its test suite | Calc and charts in Phase 2 |
| E Documents | Document service, journal, locks, packets, and from Phase 3 the server and sync protocol | The local back end with crash recovery | History, comments, then `gusd` |
| F Print | Layout, font metrics, drivers for PostScript, PDF, PCL and text, exports | PostScript, PDF and text output for Write | PCL, charts, handouts, the remaining exports |
| G Tools | Cards, Cal, Plan, Show, and later Talk, Post and Base | Record schemas and designs | The three tools and Show in Phase 2, Talk in Phase 3, Post and Base in Phase 4 |
| H Quality | Test rigs, golden screens, conformance suites, format filters, manuals | The screen test harness and a review of the format specifications | Filters, the converter kit, the manual printed by GUS itself |

### Interface contracts

Each contract ships as a header file, a written specification, a stub and a conformance test. A consuming team builds against the stub until the real component passes the same test.

| ID | Contract | Provider | Main consumers |
| --- | --- | --- | --- |
| ICD-1 | OS layer API | A | All teams |
| ICD-2 | Memory layer API: handles, block size, back ends | A | C, D, E |
| ICD-3 | TUI kit API and resource file format | B | Every module team |
| ICD-4 | Command registry, key maps, macro format, module entry points | B | Every module team, H |
| ICD-5 | Text model and its operations | C | E, F, G |
| ICD-6 | Formula language and function library | D | C, G |
| ICD-7 | Document service API, journal format, lock files | E | Every module team |
| ICD-8 | Native file formats | H, with C and D | All teams |
| ICD-9 | Print interface: layout input, drivers, job submission | F | Every module team |
| ICD-10 | Sync wire protocol and server services | E | All teams, from Phase 3 |

### Gates

The feature map shows what each phase builds. A phase closes only at its gate.

| Gate | Closes | Criteria |
| --- | --- | --- |
| G0 | Phase 0 | The six criteria listed in the Phase 0 section |
| G1 | Phase 1 | A user writes, saves and prints a 20-page report from Write on a CMMC-68, as PostScript and as PDF, inside the budgets. The same file is edited and printed on an 8088 |
| G2 | Phase 2 | One user does a week of normal work standalone on a CMMC-68, and another on a PC: documents, sheets, slides, calendar, contacts, tasks, notes. Four users share one CMMC-68 inside 64 MB |
| G3 | Phase 3 | Four CMMC-68 users and one PC user edit one document together for an hour without divergence. Stopping the server leaves every client working on its local copy |
| G4 | Phase 4 | Someone who is not a programmer builds a Base application with two tables, a form, a report and a menu. Mail is read and sent from Post |
| G5 | Phase 5 | Stretch items ship one at a time, each against its own resource card |

### Engineering practice

- **Cross-compile everything** on a modern machine, with the port’s toolchain and with Open Watcom. Nothing is built on the targets.
- **Test in three tiers.** Unit and fuzz tests run on the build machine, budget tests by cycle count in the CMMC-68 emulator and in a PC emulator, and regular runs on real hardware.
- **Keep golden screens.** Scenario scripts replay on the virtual terminal, and the expected screens and byte counts live in the repository.
- **Order the link.** The crunch link script places each module’s static data together, and CI counts the private pages of an idle session.
- **Use the product.** From G1 the specifications and the manual are written in Write and printed by the print core.
- **Release at every gate.** Each phase ends with an installable set for the CMMC-68 disk root and a DOS disk set.

## Risks, open questions and decisions needed from the owner

Nine risks could change the plan. The owner’s answers to the first twelve questions are kept below, and five new questions follow from them and from the port’s README.

### Risks

| Risk | Why it matters | Early test | Fallback |
| --- | --- | --- | --- |
| The 64 MB machine arrives late | The four-user target needs the SDRAM card and the newer MMU, both in development | Spike 4 on the present machine | One or two users on the present machine, with the server on another |
| Costs change under the newer MMU | The 40-process limit and every measured cost come from the present port | Re-run the port’s performance suite on the new MMU as soon as it boots | Keep one session process as the default, which is safe under either MMU |
| The whole suite does not fit one program | Its text may pass 4 MB, or an idle session may touch too many pages | Spike 3 | A second crunched binary for Base and Post, started by exec |
| The DOS program does not fit in 640 KB | Local editing on an 8088 is a firm requirement | Spike 8 | More overlays, fewer features, then EMS or XMS required for some modules |
| The built-in formatter costs more than planned | PostScript and PDF are Core features | Spike 5, with a set of pages compared against a reference | Monospace layout first and proportional type after, or an external troff |
| The transform code has convergence bugs | Copies of a document drift apart silently | The fuzzer, and CHECK messages in production | A client that fails a check reloads the snapshot |
| Terminals differ from a true VT100 | Keys go missing and screens garble | Spike 10 | Per-terminal profiles and the linear mode |
| The scope is too wide | Many modules and none finished | Gates G1 and G2 | Ship Core tiers only. The server waits |
| The server is too heavy beside four sessions | Every batch costs a context switch in each process it reaches | Spike 9 | The server on a machine of its own, or co-editing limited to two writers |

### Questions for the owner

- [x] What is the CPU clock speed, and is a 68881 or other maths peripheral fitted? 8-12MHz 68010, with one or more memory mapped 68882s already having a userspace library for thier use
- [x] Which consoles and terminals are in use, and at what line speeds? VT100 minimum, 38400 standard speed. One to four users locally on the cmmc-68 over serial
- [x] What are the disk type, capacity and measured throughput? Assume 200KB/s throughput SCSI, capacity is many GB
- [x] Which network interface is fitted, and should serial lines and modems be first-class links? 10Mbps one or more adapters
- [x] Is the NetBSD port derived from NetBSD/sun2, with static binaries and software floating point? Which compiler version does it use? See notes about existing tree. Modern GCC
- [x] Is there an emulator of the machine for CI? Yes with extensive peripheral support
- [x] How many simultaneous users should the first release be sized for? 4 Users
- [x] Which printers must work: PostScript, PCL, dot-matrix, daisywheel? PostScript high priority, PCL, and parallel LP
- [x] Is an 8088 with 640 KB a firm DOS baseline, or is a 286 or 386 acceptable? Yes, although extended memory is an acceptable fallback.
- [x] May the suite use present-day code such as SQLite and current compilers, or only techniques of the period? Present day code is more than acceptable. This is modern software for period systems
- [x] Which licence is preferred, and may GPL components be linked? GPL is acceptable
- [x] Which languages and scripts are needed beyond English? None. Wide character and UTF support may be incredibly challenging. Let’s stick to english for now

### New questions

- [x] Does the newer MMU keep the 10 MB user address space, and when will the port support the SDRAM card? The new MMU allows a full 16MB user allocation per process and one 16MB allocation for the kernel. This is being developed now and you can assume it’s ready by implementation time
- [x] How many serial lines will a four-user machine have, given two per serial card today? Two serial lines per card, two cards for 4 user machine
- [x] Should a login be able to start GUS in place of a shell? Ideally yes, but not required, stretch goal
- [x] Will the implementers have the main hardware repository, for the emulator and for libfp882 on bare metal? Yes, by bare metal I assume you mean NetBSD? But yes to both
- [x] Should the workgroup server also be buildable for DOS, to run on a dedicated PC? That would be wonderful if it fit, but not a hard requirement for this phase and likely faces a lot of resource constraints

## Appendix: requirement template, resource card, glossary

Phase 0 fills in the two templates below for every feature. The glossary fixes the vocabulary used across teams.

### Requirement template

| Field | Content |
| --- | --- |
| ID | Prefix, feature number and requirement number, such as WR-12.3 |
| Statement | One testable sentence using “shall” |
| User story | Who needs it and why, in one line |
| Edition | Full, GUS-NU or both |
| Mode | Standalone, or Workgroup if it needs the server |
| Priority | Core, Standard, Extended or Stretch |
| Classes | A latency class from L1 to L5 and a memory class from M1 to M4 |
| Depends on | Other requirement IDs and interface contracts |
| Acceptance test | A scripted scenario with the expected screen, output or timing |
| Owner | Team and person |

### Resource card

| Measure | Unit | How it is measured |
| --- | --- | --- |
| Code size added | KB per target | Difference between link maps |
| Static data | KB | Link map |
| Private pages | Pages, for an idle session and during the scenario | The emulator’s record of pages written |
| Peak heap | KB | The allocator’s high-water mark during the scenario |
| Disk | KB per document or per user | File sizes after the scenario |
| CPU per interaction | Cycles at 8 MHz | The emulator’s cycle count, confirmed on hardware |
| System calls and page faults per interaction | Count | The emulator’s trace |
| Screen bytes per interaction | Bytes | The virtual terminal’s counter |
| Network bytes per interaction | Bytes | The sync codec’s counter |
| Background cost | Cycles per idle slice, and total time | The emulator, confirmed on hardware |
| DOS footprint | KB resident and KB in overlays | Link map of the DOS build |
| Verdict | Fits Full, fits GUS-NU, or needs a waiver | Review at the gate |

### Glossary

| Term | Meaning |
| --- | --- |
| CUA | Common User Access: the menu bar, pull-down, dialog and key conventions that Microsoft’s DOS applications followed |
| Crunched binary | One executable that holds many programs, as the port builds its root. GUS is built this way |
| Document service | The interface through which every module opens, changes and saves a document, with a local and a remote back end |
| Full, GUS-NU | The edition for the CMMC-68, and the reduced edition for DOS. GUS-NU stands for Groupware for Unix Systems, Not Unix |
| Journal | The append-only record of operations on a document, kept beside it |
| Lock file | A small file that names the user who has a document open for writing |
| Module | One application inside the GUS program |
| Operational transformation | Adjusting one edit to allow for another made at the same time, so that all copies converge |
| Packet | A file carrying operations from one copy of a document to another |
| Session | A user’s main GUS process, which holds the open modules |
| Shared library | The store of shared documents kept by the workgroup server |
| Snapshot | A complete copy of a document at one revision |
| Standalone, Workgroup | Working on local files only, and working with the server |
| Tier | A terminal capability level from T0 to T2, or a feature priority from Core to Stretch |
| Workgroup server | The optional program `gusd` that orders edits and holds shared data |

## Sources

- [NetBSD/cmmc68 source tree](https://github.com/ChrisPVille/NetBSD-cmmc68), commit a8a3768: `README.md`, `sys/arch/cmmc68/test/PERFORMANCE.md`, `sys/arch/cmmc68/fp882/README.md` and the kernel configuration
- [mTCP user documentation, version 2025-01-10](https://sunsite3.icm.edu.pl/packages/freedos/net/mtcp/2025-01-10/mTCP_2025-01-10.pdf), M. Brutman
- [Open Watcom v2 tools usage overview](https://github.com/open-watcom/open-watcom-v2/wiki/OW-tools-usage-Overview), project wiki
- [Google Wave operational transformation whitepaper](https://svn.apache.org/repos/asf/incubator/wave/trunk/whitepapers/operational-transform/operational-transform.html?p=1400000), Apache Wave repository
- [Collaborative Text Editing with Eg-walker: Better, Faster, Smaller](https://arxiv.org/html/2409.14252v1), J. Gentle and M. Kleppmann
- [SQLite library footprint](https://sqlite.org/footprint.html), sqlite.org
- [Google Workspace vs. Microsoft 365](https://www.computerworld.com/article/3177823/smackdown-office-365-vs-g-suite-collaboration.html), Computerworld, updated March 2026

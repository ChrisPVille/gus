# GUS architecture in diagrams

A picture book of the code as it stands in 0.3.0-dev (January 2027): Desk, Write, Calc,
Show, Cards, Cal, Plan, Notes and Term on the CMMC-68, DOS and the host, and the first form
of the workgroup server `gusd`. The contracts are the
public headers `src/*/gus*.h`; this file only shows how they fit together.
Parts drawn with dashed lines are in the specification but not built yet.
Which document says more about what: [README.md](README.md).

Contents: [system context](#1-system-context) ·
[libraries](#2-libraries-and-who-may-call-whom) ·
[one program, many names](#3-one-program-many-names) ·
[event loop](#4-the-event-loop-message-passing-inside-a-session) ·
[one keystroke](#5-one-keystroke) ·
[commands](#6-commands-keys-menus-palette-macros) ·
[documents](#7-the-document-service) ·
[document life cycle](#8-life-of-a-document-on-disk) ·
[screen](#9-the-screen-pipeline) ·
[printing](#10-printing) ·
[memory](#11-memory) ·
[background work](#12-background-work) ·
[build and test](#13-build-targets-and-test-rigs) ·
[two-stage save](#14-saving-in-two-stages-dr-18) ·
[record store](#15-the-record-store) ·
[formulas](#16-formulas-and-the-fpu-card) ·
[modules calling modules](#17-modules-calling-modules) ·
[GUS.EXE](#18-memory-of-gusexe-on-a-640-kb-pc) ·
[session services](#19-services-of-the-session) ·
[linear mode](#20-linear-mode) ·
[co-editing](#21-co-editing)

## 1. System context

What runs, and what it talks to. GUS needs no daemon: sessions of different
users meet in the file system, through locks on the journals of documents. Only who wants
several people to change one document at the same time runs the server `gusd` (section 21).

```mermaid
flowchart LR
    subgraph users[People]
        T1[VT100-class terminal<br/>serial line]
        T2[PC console<br/>video memory and BIOS keys]
        T3[screen reader, braille display<br/>gus --linear]
    end

    subgraph machine[CMMC-68 under NetBSD, or a PC under DOS]
        S1[gus session<br/>one process per user<br/>Desk + open modules]
        B[gus batch run<br/>gus write --export pdf]
        subgraph fs[File system]
            D[(documents<br/>report.gw)]
            J[(journal beside each document,<br/>locked while it is open)]
            C[(settings, recent list, clips, reminders,<br/>personal dictionary, trash)]
            L[(library files<br/>gus.hlp, english.gsd, thesaurus, templates)]
            K[(packets of changes .gsp<br/>for another machine)]
        end
        SP[print spooler<br/>lpr, or PRN on DOS]
        SH[shell commands: Run Command,<br/>Filter Through, tar, mtools, sz]
    end

    FAR[another computer<br/>serial port or modem]

    GD[gusd workgroup server<br/>one process, its store in /var/gus]

    T1 <-->|bytes: keys in,<br/>escape sequences out| S1
    T2 <-->|cells and scan codes| S1
    T3 <-->|keys in, lines of text out| S1
    S1 <-->|read whole, write whole| D
    S1 <-->|append operations,<br/>take and release lock| J
    S1 <--> C
    S1 -->|read through small caches| L
    S1 -->|PostScript, PDF, PCL or text| SP
    S1 -->|start and wait| SH
    S1 <-->|Term: bytes, XMODEM, YMODEM| FAR
    S1 <-->|write, merge| K
    B <--> D
    B --> SP
    S1 <-->|operations and presence,<br/>over a Unix socket| GD
    FAR2[a PC or another computer<br/>TCP or serial line]:::planned -.-> GD

    classDef planned stroke-dasharray: 5 5
```

## 2. Libraries and who may call whom

Every arrow is "includes and calls". Arrows only go downwards; nothing below
the modules knows a module. Only `gusos` has per-platform code
(`os_unix.c`, `os_dos.c`).

```mermaid
flowchart TB
    main[src/main<br/>module table, main]
    gusd[src/gusd<br/>the workgroup server,<br/>a program of its own]

    subgraph modules[Modules]
        desk[src/desk<br/>Desk, file manager, viewer,<br/>Find in Files, home agenda]
        write[src/write<br/>Write, comments, suggestions]
        show[src/show<br/>Show]
        notes[src/notes<br/>Notes]
        calc[src/calc<br/>Calc]
        cards[src/cards<br/>Cards]
        cal[src/cal<br/>Cal]
        plan[src/plan<br/>Plan]
        term[src/term<br/>Term, dialling]
        tools[src/sync, src/maint, src/admin<br/>packets, dump, journal, migrate, admin]
        later[Base, Mail, Chat]:::planned
    end

    app[src/app gusapp<br/>session, settings, recent, trash, reminders,<br/>clipboard, links, notifications, print queue,<br/>shared documents, people]

    subgraph shared[Shared services]
        edit[src/edit gusedit + gusstyle<br/>editor view, review marks,<br/>style sheets, text-to-print bridge]
        spell[src/spell gusspell]
        find[src/find gusfind<br/>search across files]
        chart[src/chart guschart<br/>cells and vectors]
        rec[src/rec gusrec<br/>records, views, index,<br/>lists, generated forms]
        form[src/form gusform<br/>formulas, own doubles]
        tui[src/tui gustui + gusscr<br/>windows, menus, dialogs, commands,<br/>date picker, linear mode, screen engine, terminals]
        doc[src/doc gusdoc<br/>open, apply, journal, undo, locks,<br/>two-stage save, history,<br/>docxf, doclink, docserv, docmerge, docrem, docpres:<br/>one document on several machines]
        print[src/print gusprint<br/>layout, PostScript, PDF, PCL, Epson, text,<br/>hyphenation, kerning]
        text[src/text gustext<br/>text store, operations, formats,<br/>search, comments, suggestions, diff]
    end

    subgraph base[Base]
        link[src/link guslink<br/>wire protocol, login, serial layer]
        io[src/io gusio]
        mem[src/mem gusmem<br/>handles to blocks of 32 KB or less]
        os[src/os gusos<br/>files, locks, time, terminal, serial ports,<br/>spooler, FPU card driver, EMS and XMS]
        core[src/core guscore<br/>strings, civil dates, recurrence,<br/>sort, checksums]
    end

    gusd --> doc & link & edit & calc & rec
    main --> modules
    main --> app
    write & show & notes --> edit & spell & doc & print & text
    show --> write
    show -.object types.-> chart
    write -->|linked ranges and charts| calc
    write --> chart
    calc --> form & chart & doc & print
    cards & cal & plan --> rec
    rec --> doc & form & print
    desk --> find & doc
    tools --> rec & find & doc
    modules --> app & tui
    app --> tui & form & print
    edit --> tui & doc & text & print
    chart --> print & form
    find --> text
    tui --> io & mem & os
    doc --> io & mem & os & link
    link --> os
    text --> io & mem
    print --> io & mem
    form --> mem
    spell --> io & mem & os
    io --> os
    mem --> os
    os --> core

    classDef planned stroke-dasharray: 5 5
```

Two things the picture hides:

- `gusdoc` does not know what a document is. A module hands it a `DocType`
  (create, load, save, apply, invert) and gets journaling, undo and locking
  in return. For text documents that type is `ed_doctype_write` in
  `src/edit`.
- `gusprint` does not know the text model either. It pulls paragraphs and
  runs from a `PrSource`; `gusstyle` builds one from a text document and a
  style sheet.

## 3. One program, many names

```mermaid
flowchart TD
    A[argv] --> P{app_parse}
    P -->|--help, --version| H[print and exit]
    P -->|any argument starting with --| BT[batch: no screen]
    P -->|otherwise| IS[interactive session]

    BT --> MI1[mem_init]
    MI1 --> MB[module.batch<br/>stdin, stdout, exit status]

    IS --> MI2[mem_init<br/>reserve, first segment live]
    MI2 --> TI[tui_init<br/>pick driver, theme, key map]
    TI --> HW[Desk home window]
    HW --> OF[app_open for each file argument<br/>module chosen by extension]
    OF --> RUN[tui_run<br/>the event loop]
    RUN --> Q[app.quit asks every window<br/>then shutdown]

    subgraph table[gus_modules in src/main/main.c]
        M1[desk]
        M3[write, calc, notes, cards, cal, show, plan:<br/>gw txt md rtf, gc csv wk1 ..., grf vcf ics, gs]
        M4[term, sync: gsp]
        M5[batch only: dump, journal, migrate, admin, index]
        M2[view: any other file]
    end
    OF -.-> table
    MB -.-> table
```

`guswrite` and the other link names select a module from `argv[0]`. A module
is initialised the first time it is used in a session, never at start.

## 4. The event loop: message passing inside a session

A session is one thread. Everything that happens is one of four things
delivered by `tui_step()`: an input event, a posted command, a tick, or an
idle slice. Only windows opened with `TW_TICK` get ticks. Windows never call each other; they are called by the loop
through their `TuiWinClass`.

Keys typed while a progress box is up, or just as a message opens by itself, are not
lost and do not answer the box: `tui_ahead.c` keeps up to 64 of them and hands them out where they were meant to go.

```mermaid
flowchart TD
    IN[scr_read<br/>driver decodes bytes or scan codes<br/>into ScrEvent] --> K{kind}

    K -->|key| MODAL{menu or dialog<br/>open?}
    MODAL -->|yes| MD[menu or dialog takes it]
    MODAL -->|no| KM[key map look-up<br/>context of the active window,<br/>then global]
    KM -->|bound| CMD[command id + argument]
    KM -->|not bound,<br/>printable| CH[TUI_EV_CHAR to active window<br/>cls.event]
    K -->|mouse| HIT[hit test:<br/>menu bar, frame, client area]
    K -->|resize| RS[layout, TUI_EV_RESIZE to windows]

    CMD --> DISP[command dispatch]
    MD --> CMD
    HIT --> CMD
    PAL[command palette] --> CMD
    MAC[macro playback] --> CMD
    POST[tui_cmd_post<br/>queue for after this event] --> DISP

    DISP --> W1[active window<br/>cls.command]
    W1 -->|GE_UNSUPPORTED| G1[handlers registered<br/>by modules and the kit]

    TICK[once a second<br/>while something happens] --> TK[TUI_EV_TICK to windows]

    IDLE[no input waiting] --> ID[one idle slice, round robin:<br/>window cls.idle,<br/>then tui_idle_add callbacks]

    W1 & CH & RS & TK & ID --> INV[tui_win_invalidate<br/>rows or rectangles]
    INV --> UPD[tui_update: cls.paint for dirty parts<br/>into the virtual screen]
    UPD --> FL[scr_flush: difference to the terminal]
```

The rules that keep this honest:

- An idle slice does at most about 20 ms of work and returns 1 if it wants
  another. Input is looked for after every slice that did something; asking a
  source that has nothing to do must not cost a system call. When background
  slices run, and when the loop sleeps, is in section 12.
- A handler that needs to act after the current event finishes posts a
  command; it does not recurse into the loop. Dialogs are the exception:
  `tui_dlg_run` runs a nested loop and returns the button.
- Painting is separate from handling. Handlers change state and mark what is
  stale; the loop paints once, after the event.

## 5. One keystroke

Typing a letter at the end of a line in Write, on a VT100: the budget is
200,000 processor cycles and 16 bytes to the terminal; measured
113,000 to 123,000 (gate G1) and 1 byte.

```mermaid
sequenceDiagram
    participant T as Terminal
    participant D as scr driver (tty)
    participant L as tui loop
    participant W as Write window
    participant E as EdView (gusedit)
    participant S as gusdoc
    participant X as text store (gustext)
    participant J as journal file

    T->>D: byte 'a'
    D->>L: ScrEvent key
    L->>L: key map: not bound
    L->>W: event(TUI_EV_CHAR)
    W->>E: ed_event
    E->>S: doc_apply(insert op, DOC_JOIN)
    S->>X: complete op, apply
    S->>J: append to buffer (written within a second,<br/>forced to disk at the next pause)
    S-->>E: listener: operation applied
    E->>E: map cursor through the op,<br/>re-wrap from the edited line<br/>until a line start is unchanged
    E->>L: invalidate the changed rows
    L->>W: paint (dirty rows only)
    W->>E: ed_paint
    E->>L: tw_* cells into the virtual screen
    L->>D: scr_flush: changed cells only
    D->>T: 'a'
    Note over L,E: later, in idle: status line column,<br/>spelling marks, page breaks
```

Undo is the same path with the journal's stored inverse; an edit from
another view of the document, or from a colleague through `gusd`, arrives at every
view through the same listener call.

## 6. Commands: keys, menus, palette, macros

Every user action is a named command in a resource file. Keys, menus, the
palette and macros are four ways of producing the same command id.

```mermaid
flowchart LR
    subgraph res[Resources, compiled by tools/grc.py]
        R1[src/res/core.grc, dialogs.grc]
        R2[src/res/edit.grc]
        R3[src/res/desk.grc, write.grc]
        HLP[src/res/help/*.txt]
    end
    R1 & R2 & R3 --> GEN[gusres.c / gusres.h<br/>command ids, strings, menus,<br/>dialogs, key maps modern and classic]
    HLP --> GH[gus.hlp<br/>read on demand]

    GEN --> KMAP[key maps<br/>per context: KC_EDIT ...]
    GEN --> MENU[menus<br/>per window class]
    GEN --> PALL[palette list]

    KMAP & MENU & PALL & MACRO[macro file] --> ID[command id + TuiArg]
    ID --> ST{cmd_state<br/>enabled? checked?}
    ST --> RUN[window cls.command,<br/>then registered handlers]
    RUN --> REC[macro recorder<br/>when recording]
```

A VT100 has no Alt and few function keys, so the key maps `modern`
and `classic` have small twins, `modernvt` and `classicvt`, which inherit them and bind
what a VT100 can send instead (PF1 menu, PF2 help, Esc then a letter for Alt). Design rule 10: every command must be reachable there.

## 7. The document service

`gusdoc` owns the path from "the user changed something" to "it is safe on
disk". The model itself belongs to the module's `DocType`.

```mermaid
flowchart TB
    subgraph module[Module side]
        V1[view 1]
        V2[view 2]
        DT[DocType<br/>load, save, apply, invert, complete]
        MODEL[(model in gusmem<br/>TxDoc for text)]
    end

    subgraph gusdoc
        AP[doc_apply]
        UR[undo and redo steps,<br/>from the stored inverses]
        LS[listeners, up to 8]
        JB[journal buffer]
        TK[doc_tick, called a few times a second:<br/>write buffer, sync at a pause,<br/>recovery snapshot after many ops]
        SV[doc_save: write temp file,<br/>rename, start new journal]
        LK[lock: flock on the journal on Unix,<br/>a lock file on DOS]
    end

    subgraph disk[Beside the document]
        F[(report.gw)]
        JF[(journal: header + operations,<br/>each with its inverse and a checksum)]
        LF[(holder line in the journal header:<br/>who, where, when)]
    end

    REMOTE[docrem.c: operations of colleagues<br/>from gusd, transformed]

    V1 -->|operation| AP
    AP -->|complete: fill in what the inverse needs| DT
    AP -->|apply| DT
    DT --> MODEL
    AP --> JB --> JF
    AP --> UR
    AP --> LS
    LS -->|applied op + origin| V1 & V2
    TK --> JF
    SV --> DT
    SV --> F
    LK --> LF
    REMOTE --> AP
```

Operations are self-inverting (DR-11): `doc_apply` asks the type to complete
the operation with whatever its inverse needs before applying it, so undo
and crash recovery never have to consult an older state of the document.

## 8. Life of a document on disk

```mermaid
stateDiagram-v2
    [*] --> Opening: doc_open
    Opening --> ReadOnly: lock held by someone else,<br/>or file not writable
    Opening --> Recovering: an unlocked journal with operations<br/>after the last save exists
    Opening --> Clean: journal created and locked
    Recovering --> Modified: operations replayed,<br/>user told how many
    Clean --> Modified: first doc_apply
    Modified --> Modified: doc_apply, undo, redo<br/>(journal grows; snapshot<br/>after many operations)
    Modified --> Saved: doc_save_begin<br/>(save point in the journal, forced)
    Saved --> Saved: doc_apply<br/>(file still being rewritten as of the save point)
    Saved --> Clean: stage 2 done, nothing changed since
    Saved --> Modified: stage 2 done, changes since
    Modified --> Clean: doc_save of a type without steps<br/>(temp + rename in one piece)
    Saved --> Crashed: power or process lost
    Modified --> Clean: doc_discard
    Clean --> [*]: doc_close<br/>(empty journal removed)
    Modified --> Left: doc_close without saving<br/>(journal kept)
    Left --> Opening: next doc_open
    Modified --> Crashed: power or process lost
    Crashed --> Opening: next doc_open<br/>(the system dropped the lock)
    ReadOnly --> [*]: doc_close
```

A read-only opening replays the holder's journal up to its last save point,
so a second reader sees what was saved even while the file is still being
rewritten. Section 14 shows the two stages.

## 9. The screen pipeline

Modules never write to the terminal. They draw cells into windows; the
engine works out the cheapest bytes.

```mermaid
flowchart LR
    P[cls.paint via tw_text, tw_fill,<br/>tw_frame ... in client coordinates,<br/>clipped to the window's visible part] --> VS[virtual screen<br/>ScrCell: character, attribute]
    VS --> DIFF[scr_flush: compare with what the<br/>terminal shows; cursor motion cost;<br/>scroll regions, insert/delete line]
    DIFF --> DRV{ScrDriver}
    DRV --> TTY[scr_tty: VT100, VT220,<br/>ANSI, xterm from capabilities]
    DRV --> PC[scr_pc: video memory,<br/>BIOS keyboard, mouse]
    DRV --> MEMD[scr_mem: tests]
    TTY --> SER[serial line]
    PC --> VID[text-mode video]

    SER2[serial line] --> KD[ScrKeyDec: escape sequences<br/>to SK_* keys, Esc+letter as Alt]
    KBD[BIOS scan codes] --> PCK[scr_pc keys]
    KD & PCK --> EV[ScrEvent] --> LOOP[tui loop]

    MEMD --> VT[VTerm: a VT100 model for tests<br/>bytes back to a screen, goldens]
```

Budgets are in bytes as well as cycles because a 9,600 or 19,200 baud line
is slower than the processor: a full repaint is about 2,000 bytes, a
pull-down under 600.

## 10. Printing

```mermaid
flowchart LR
    TX[(TxDoc)] --> SRC[GssSource in gusstyle:<br/>paragraphs and runs,<br/>list numbers, table rows]
    GSS[(style sheet .gss<br/>+ built-in defaults)] --> SRC
    PROPS[document properties:<br/>page, header, footer, title] --> PG[gss_page_setup: PrPage]

    SRC -->|PrSource: next_para, next_run| JOB[PrJob in gusprint<br/>line breaking with font metrics,<br/>keep rules, footnotes,<br/>headers and footers]
    PG --> JOB
    JOB -->|pr_job_step: one slice| JOB
    JOB -->|positioned text, rules,<br/>page begin and end| DRV{PrDriver}
    DRV --> PS[PostScript]
    DRV --> PCL[PCL 5]
    DRV --> PDF[PDF with cross-reference table]
    DRV --> ESC[Epson FX and LQ]
    DRV --> TXT[printer text]
    DRV --> CELLS[character cells:<br/>page preview window]
    DRV --> MAP[page map only:<br/>background page breaks]
    PS & PDF & PCL & ESC & TXT --> OUT[IoWr 4 KB buffer]
    OUT --> FILE[(file)]
    OUT --> SPOOL[os_spool_open: lpr or PRN]
```

The same job code runs interactively (in idle slices, with a progress
indicator) and in batch (`gus write --export pdf`). It is integer-only, so
the CMMC-68, DOS and the host produce identical bytes; the G1 gate checks
that.

In a session a job goes to the print queue (`src/app/appprint.c`, PR-14), and the
user goes on at once, even closing the document. So the queue never reads what he is changing:

```mermaid
flowchart LR
    W[Write, Show] -->|tx_doc_copy: a private copy<br/>of the text store| Q
    M[Calc, Cards, Cal, Plan] -->|app_print_copy| T[apptake.c: paragraphs, runs and<br/>drawings into a temporary file]
    T --> Q[print queue of the session<br/>app_print_start]
    Q -->|one job after another,<br/>a line in each idle slice| J[PrJob]
    J --> O[spooler or file]
    Q -->|page on the status line| ST[status line]
    Q -->|done, or failed| N[app_notify]
    DK[Desk: Print Queue] -->|jobs of the session,<br/>app_print_cancel_at| Q
    DK -->|lpq, lprm: Unix only| SP[jobs of the spooler]
```

A source that cannot be copied, and every job of a batch command, prints at once.

## 11. Memory

```mermaid
flowchart TB
    subgraph osmem[From the operating system]
        A[Unix: one mapping of the budget,<br/>2.5 MB by default]
        B[DOS: far heap, whatever<br/>conventional memory is free]
    end
    A & B --> SEG[segments of at most 32 KB]
    SEG --> LIVE[in use: first segment at start,<br/>more when room is needed]
    SEG --> SPARE[reserved, not yet in use:<br/>the next four are made resident in idle time<br/>mem_warm, DR-15, DR-19]

    LIVE --> HB[movable blocks behind handles<br/>MemH; address valid only<br/>between mem_lock and mem_unlock]
    LIVE --> PB[fixed small objects<br/>mem_palloc: windows, views]

    HB --> U1[text store chunks of 2 KB]
    HB --> U2[directory listings, caches,<br/>clipboard, page tables]
    PB --> U3[TuiWin, EdView, Doc]

    HB -.->|compaction moves<br/>unlocked blocks| HB
```

No object is larger than 32 KB, because a DOS far pointer cannot span more
and an `int` is 16 bits there. A document that does not fit the budget is
refused with a message when it is opened.

## 12. Background work

All of it is idle slices on the one thread; nothing here may delay a key by
more than a slice. A CMMC-68 has several users, so nothing here may delay their
keys either (DR-19). On Unix the loop of a session therefore goes through these
states:

| State | What runs | Ends with |
| --- | --- | --- |
| An event | It is handled. If more keys wait, up to 8 are, and then one screen update and one write shows them all | no more input |
| The echo is out | `idle()` of the windows once: what the user waits to see. Work for the background is not begun | they have nothing to do |
| The user may go on typing | nothing: one `read()` that waits 0.3 s | a key, or the pause |
| Pause | everything: `tui_quiet()` and `tui_background()` are 1, and the application's idle functions are called | all have said that they have nothing to do |
| At rest | nothing: one sleep until the next tick, or the time that `tui_idle_in()` was given | a key, or that time |

- Ticks come once a second for 6 seconds after the last event or slice of work,
  then once a minute.
- Work that is under way goes on between keys if nobody else needs the
  processor. If others do (they, not this session, had more than a fifth of it
  in the last second: `os_crowded()`), it gets 8 slices a second between keys,
  and sleeps 20 ms after every second slice. So it always ends.
- What the user has asked for, such as printing or new values of formulas, does
  not wait for the pause: whoever begins it calls `tui_idle_in(0)`.
- Only the update between two keys for the same place is left out. Entering or
  leaving a menu or dialog, another active window, or no more keys: the screen
  is always updated.
- The clock is read by the loop, once for an event and once for four slices.
  Idle functions ask `tui_clock()`, not `os_ticks()`.
- Whoever waits for a time calls `tui_idle_in(ms)` and returns 0. Returning 1
  to be asked again is a busy loop.

DOS has one user and no sleep: there the loop polls as it always did. The same
holds for `tui_step()` with a timeout. But there the code of background work is read from the disk
and drives out that of the window in front. So work that nobody waits for asks `tui_resting()`,
which is 1 once no key has come for 2 s; afterwards the loop has the overlays put back
that were there before (`tui_rest_hook`).

| Work | Who | When |
| --- | --- | --- |
| Make reserved memory resident | session (`mem_warm`) | after start, for what is in use and 128 KB more |
| Journal write and sync, recovery snapshot | each document (`doc_tick`) | a few times a second; sync at a pause in typing |
| Status line position, scroll bar | editor view | after a typing burst |
| Spelling marks on visible lines | Write | when lines change |
| Page breaks for the status line | Write (a page-map print job) | 2 s after the last edit, while the document is in front |
| Print and export | the print queue of the session | from the Print command until finished; does not wait for the pause |
| Clips offered but not written, clips of other sessions | clipboard | at a pause |
| Reminders | session | on the tick |
| Links to workbooks | Write, Show, Calc | on opening, and when the workbook was saved |
| Completing files that a crash left behind | session | after start |
| Reading a directory | Desk file manager | when a pane enters a directory |

## 13. Build targets and test rigs

```mermaid
flowchart LR
    SRC[one C89 source tree<br/>src/ with src/res/, tests/] --> H[host: gcc, ASan + UBSan, -Werror]
    SRC --> M[CMMC-68: m68010--netbsdelf-gcc,<br/>static, NetBSD sysroot]
    SRC --> X[DOS: Open Watcom, large model, 8086 code]

    H --> HT[unit tests + screen goldens<br/>+ print check with gs, qpdf, poppler]
    M --> SIM[CMMC-68 emulator booting the NetBSD image,<br/>tests and benchmarks on a staged disk image<br/>tools/rig/simrun.py]
    X --> EMU[emu2 8086 and DOS emulator<br/>tools/rig/dosrun.sh]

    X -.- LNK[tools/wlinkfix.py: corrected copy of the linker<br/>tools/mk/ovl.py: hot halves, merged sections, gates<br/>tools/mk/full.mk, src/res/full.lst: what DOS does not have]
    HT & SIM & EMU --> CHK[make check]
    H & M & X --> SMK[smoke: the real program on a pty,<br/>scripted keys, VT100 model]
    SMK & CHK --> G1[make gate-g1: 20-page report,<br/>PostScript and PDF, byte-identical on all three,<br/>budget table from the emulator]
    SMK & CHK --> G2[make gate-g2: a week of work and 15 vignettes on all three,<br/>four users on one CMMC-68,<br/>power cuts between Saved and the finished file]
    G1 & G2 --> REL[make dist, make dist-check:<br/>archives, floppies, installing and opening the samples]
```

The legs of gate G2 (the week of each target, each vignette, the users, the power cuts) do not depend on
one another and run side by side, each on a machine of its own. `G2_JOBS` says how many at a time (default: half of
the processors). With 16 at a time they take about 2 minutes, with the four users run 16 times. A vignette is a
short piece of work with features that the week leaves out; two of them check all 191 functions of Calc,
with and without the FPU card.

What gate G2 does and found is in [phase0/g2-report.md](phase0/g2-report.md), how a release is made in
[RELEASE.md](RELEASE.md), and every `make` target in [BUILD.md](BUILD.md). The server has rigs of its own:
`make test-link` runs `gusd` with scripted clients, `make smoke-link` two sessions of GUS on one document, and
`make fuzz` random sessions of several users against the transform.

Cycle figures come from the guest's own clock in the CMMC-68 emulator
(8 cycles per microsecond). The DOS emulator is not cycle-exact, so PC speed
is not measured yet.

## 14. Saving in two stages (DR-18)

The kernel alone needs about 10 M cycles to write 100 KB, the command budget
is 2.4 M. So the Save key makes the document durable through its journal, and
the file is rewritten afterwards. The file on disk is always the document
exactly as of a Save key: operations made since the save point are undone
before each write slice and applied again after it, without telling
listeners.

```mermaid
sequenceDiagram
    participant U as User
    participant M as Module
    participant D as gusdoc
    participant J as Journal file
    participant F as Document file
    U->>M: Save
    M->>D: doc_save_begin
    D->>J: POINT entry, fsync
    D-->>M: saved
    M-->>U: "Saved" (stage 1 ends)
    loop idle slices, after a pause in typing
        M->>D: doc_idle
        D->>D: undo operations since POINT
        D->>F: 8 KB of the temporary file (DocSteps.step)
        D->>D: apply them again
    end
    D->>F: fsync temporary file
    D->>J: SNAPSHOT entry, fsync
    D->>F: rename over the document
    D->>J: trim
    Note over D,F: close, quit, Save As, Desk file operations<br/>finish stage 2 in the foreground with progress
```

A power cut at any arrow leaves file plus journal that reproduce the
document as of the last save point (`tests/unit/t_docpow.c` cuts at every
one). A type without `DocSteps` saves in one piece as before. Recovery
snapshots and history pruning run through the same slices.

## 15. The record store

Cards, Cal and Plan are schemas on one store; Base will be another.

```mermaid
flowchart LR
    subgraph module[Module: Cards, Cal, Plan]
        schema[schema: fields, types]
        ui[views of its own<br/>month, board, chart]
    end
    subgraph rec[gusrec]
        set[RecSet<br/>a DocType: records by id]
        load[lazy load<br/>file read once, lines parsed on demand]
        view[RecView<br/>order + filter, filled in idle slices]
        keys[RecKeys<br/>key ranges: a month of events]
        idx[index file .gi<br/>kept orders and keys]
        list[RecList and generated form]
        bulk[RecBulk<br/>import as one journal operation]
    end
    doc[gusdoc<br/>journal, undo, lock, save]
    file[(book.grf)]
    gi[(.book.grf.gi)]
    schema --> set
    ui --> view & keys & list
    set --> doc --> file
    load --> file
    view & keys --> idx --> gi
    bulk --> set
```

The index is never trusted blindly: it names the length and sum of the
record file it was made for and each part carries its own sum. Missing or
stale, it is rebuilt in idle slices while the first screen shows the records
in file order.

## 16. Formulas and the FPU card

```mermaid
flowchart LR
    src[formula text] --> parse[parser] --> code[byte code]
    code --> eval[evaluator<br/>fast loop for common forms,<br/>fm_calc_step slices]
    host[FmHost callbacks<br/>cell values, ranges] --> eval
    deps[dependencies] --> eval
    eval --> arith{FmArith set?}
    arith -->|no card, DOS| soft[integer-coded IEEE doubles<br/>same bits on every machine]
    arith -->|card found| card[os_fpu_m68k.S<br/>memory-mapped 68881/68882]
    card -.compare, integer and<br/>decimal conversion.-> soft
```

The card is probed once, under a bus-error handler, when the first evaluator
is created. `fpu=off` never looks for it; `fpu.functions=off` keeps SIN, LN,
powers and the like in integer code, for those who need the same last digits
on every machine. The default uses the card for everything it does faster.

## 17. Modules calling modules

No module includes another module's internals. Each offers a small public
header; the application layer loads the callee on demand
(`app_module_use`), which on DOS means its overlay sections.

```mermaid
flowchart LR
    desk[Desk home] -->|agenda file in the settings directory| cal & plan
    cal[Cal] -->|plan_each_due: tasks as a read-only calendar| plan[Plan]
    cal -->|birthdays as a read-only calendar| cards[Cards]
    plan & cal -->|app_remind_set| app[gusapp reminders]
    app -->|rings without loading the module| user((user))
    anyone[any module] -->|notes_add, plan_add| notes[Notes] & plan
    anyone -->|cards_pick, cal_pick, tui_date_pick| cards & cal
    show[Show] -->|ShObjType chart and table, linked to a .gc range| calc[Calc and guschart]
    write -->|linked table or chart| calc
    cards -->|history: events| cal
    cards -->|command term.call: dials| term[Term]
    cal -->|meeting notes| notes
    notes -->|checklists| plan
    show -->|WrKind: documents and windows| write[Write]
```

Cards finds the notes and documents of its history with `gusfind`, and the mail merge of Write
reads address books with `gusrec`; neither needs the other module.

## 18. Memory of GUS.EXE on a 640 KB PC

```mermaid
flowchart TB
    subgraph conv[Conventional memory]
        dos[DOS, drivers]
        res[Resident code and data, 194 KB<br/>kit, editor and text hot paths, overlay manager,<br/>hot halves of modules, DGROUP about 21 KB]
        ovl[Overlay area, 81 KB<br/>some 260 sections of at most 29 KB, loaded on call]
        stack[Stack, 6 KB]
        heap[gusmem heap: the rest<br/>documents, records, resources in use]
    end
    exe[(GUS.EXE on disk<br/>overlay sections, resources;<br/>installed: a file for each module, CALC.OVL ...)]
    exe -.loads.-> ovl
```

The budget: 264 KB must be free under emu2 with an empty document open in Write. That leaves 160 KB for
documents on a 640 KB machine with DOS and the usual drivers loaded (106 KB). On 2027-01-01 it
was 292 KB. `make room-dos` checks it, and [phase3/dosmem.md](phase3/dosmem.md) says where every byte goes.

How it is linked (DR-20):

- The official `wlink` refuses more than about 2,300 overlay vectors.
  `tools/wlinkfix.py` makes a copy with that check taken out, in `.tools/ow-gus`, and without a
  fault that could spoil a byte of overlaid code; the official files stay as they are.
- `tools/mk/ovl.py` compiles the hot functions of a module apart from the cold ones, joins small
  cold sections of a directory, and gives each section one gate in place of a vector for each of its
  functions.
- What the specification marks "Full" is not compiled for DOS: the files in `tools/mk/full.mk`, the
  commands and help topics in `src/res/full.lst`, code within `#ifdef GUS_FULL`.
- For the release the same objects are linked with the sections of each module in a file of
  its own; `src/app/appparts.c` hides the modules whose file is not installed.

Rules that keep it so (`docs/phase0/dosfit.md`): code a key, an idle slice or
a tick runs is resident or listed in `tools/mk/ovl.hot`; every source file is
placed in `tools/mk/ovl.mk` or the link stops; the smoke run counts overlay loads
per scenario and fails above its limits.

## 19. Services of the session

`src/app` holds what all modules share and none owns.

```mermaid
flowchart LR
    subgraph modules[Modules]
        A[who copies]
        B[who pastes]
        C[who follows a link]
        D[who has finished something]
    end
    subgraph app[gusapp]
        CL[clipboard, appclip.c<br/>forms: text, rich text, cells, records]
        LK[links, applink.c<br/>gus:PATH#35;POSITION and a label]
        NT[notifications<br/>app_notify]
        RM[reminders, appremind.c]
    end
    CF[(clip files in the settings directory<br/>the last 9, shared by the sessions of a user)]
    A -->|app_clip_begin, or app_clip_offer:<br/>written when somebody wants it| CL
    CL -->|best form that both know| B
    CL <--> CF
    C --> LK -->|app_open_at: app_open, then the<br/>module's app_go_set function| M[the module of the document]
    D --> NT
    RM -->|a line of the file remind is due| NT
    NT --> SL[status line] & NC[Desk: Notifications]
```

The formats are in `docs/formats/gcb.md` and `docs/formats/links.md`. Links to other objects are
not in the DOS edition; there clips go to files at the end of the session, or when memory
is short.

## 20. Linear mode

`gus --linear` serves screen readers and braille displays (TK-15). Nothing is painted over and nothing is
sent twice.

```mermaid
flowchart LR
    P[cls.paint as always] --> VS[virtual screen<br/>that nobody sees]
    EV[after each update:<br/>TUI_EV_LINE to the window with the keys] --> Q{does it answer<br/>with tui_line?}
    Q -->|yes: Calc, Cal, Cards, Plan, Notes,<br/>Show, charts, Desk| L[tui_lin.c: the line the user is on;<br/>only what differs is sent]
    Q -->|no: texts, lists, previews| R[read off the virtual screen:<br/>the cursor's row, or what is highlighted]
    VS --> R --> L
    ML[menus and dialogs, tui_lindl.c<br/>numbered lines, one field at a time] --> L
    L --> DR[scr_lin.c: text, CR, LF, BS, BEL] --> T[terminal, or DOS output]
```

Ctrl+^ asks with `TUI_LN_WHERE` for the place, a second time with `TUI_LN_ALL` for the whole
window. The words are in the module's `*say.c` (`casay.c`, `clsay.c`, `cdsay.c`, `plsay.c`, `shsay.c`,
`recsay.c`, `chsay.c`).

## 21. Co-editing

Several people change one document at the same time (Phase 3). Two things make it work, and each has its design:
the transform ([phase3/transform.md](phase3/transform.md)) and the server with its protocol
([phase3/server.md](phase3/server.md)). What is built and what is not: [phase3.md](phase3.md).

A shared document is **an ordinary file** in the user's data directory, the local copy, with a link file beside it.
Modules open, change, save and close it as any other and know nothing of the server. So a user whose link is gone
goes on working, and a key costs what it always did: nobody waits for the server.

```mermaid
flowchart LR
    subgraph ann[Session of Ann]
        MA[Write, Calc, Cards ...] -->|doc_apply| DA[gusdoc<br/>local copy, journal]
        DA <--> LA[doclink.c<br/>one batch in flight, the rest waits,<br/>transforms what comes against both]
        LA <--> RA[docrem.c: finds the server,<br/>attaches, tries again<br/>lkclient.c: HELLO, login, frames]
    end
    subgraph srv[gusd: one process, one loop]
        GL[gdlink.c, gdloop.c<br/>links, login, queues] <--> SV[docserv.c<br/>gives batches their order,<br/>transforms each against what<br/>its sender had not seen]
        SV --> DS[gusdoc<br/>the server's copy and its journal]
        GP[gdpres.c: who is there, and where]
        GL <--> GP
    end
    BOB[Session of Bob:<br/>the same parts]
    RA <-->|a batch of operations,<br/>an acknowledgement, or the batches of others| GL
    GL <--> BOB
    PE[docpres.c, apppeers.c, apppeople.c<br/>marks of colleagues, People] --- RA
    TL[appshare.c, appremote.c<br/>what the user is told] --- RA
```

1. A change is applied at once at its author's. `doclink.c` sends what has gathered as one batch and waits for the
   answer before it sends the next.
2. The server's order is the only order there is. `docserv.c` rewrites a batch against the batches that its sender had
   not seen, applies it, and sends it to the others and an acknowledgement to the sender.
3. Each client rewrites what comes against its own work that the server has not answered yet. After that all copies are the same; a
   checksum over the document finds out if not.
4. A change that cannot be kept is taken out again at its author's. Whoever loses work that way is told, with the name of the colleague.
5. A client that was away sends its work as one merged change (`docmerge.c`, `src/text/txmap.c`).

How two operations are rewritten against each other is the affair of each type: `src/text/txxf.c` (texts),
`src/calc/caxf.c` (sheets), `src/rec/recxf.c` (records). `docxf.c` does it for lists of operations. All of these give the same result on
all three targets; recorded sessions check that (`t_xfconf`).

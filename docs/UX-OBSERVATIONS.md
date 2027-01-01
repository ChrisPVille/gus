# GUS: UX observations of a new user without documentation

## 1. What was reviewed, and how

**Program.** GUS 0.2.0-alpha2-dev, the Unix edition built in `build/v2/host` (the binary reports `GUS 0.2.0-alpha2-dev`). The DOS edition and the sample documents were taken from the release archives of 0.2.0-alpha1 (`dist/0.2.0-alpha1/`), unpacked under `build/ux/`.

**Terminals.**

| Presentation | How | How much |
|---|---|---|
| Colour xterm, 80x24 | `TERM=xterm`, `LANG=en_US.UTF-8` | Most of the review |
| Colour xterm, 132x43, then resized live to 80x24, 40x10 and back | same | Desk, Write, Print Preview |
| Monochrome VT100, 80x24 | `TERM=vt100` | Desk, Write, Calc, Cal, Show |
| DOS edition under emu2, 80x25 | `GUS.EXE` from the alpha1 zip | Desk, Write, Save As, Open, Help, Settings, File Manager |

**Method.** The review was done by a language model driving the program through a pseudo-terminal with a small script (see the appendix), reading the screen as text plus the colour and attribute of each cell. Nothing under `docs/`, `src/`, `tests/`, `samples/` or `tools/release` was read; neither were the README and TESTING files in the release archives. The program's own help (F1) was used the way a user would, and each use is recorded. All work was done with a scratch home (`build/ux/home`); the product was not changed.

**Limits of the method.** There was no person at a keyboard. Findings that depend on timing, feel, colour perception, legibility of the big slide letters or muscle memory are marked "needs a human to confirm". The screen model is my own, not a real terminal: where a finding could be an artefact of it, the item says so and says what was checked in the raw output.

**Not covered.** The mouse (the program asks the terminal for mouse reports; none were sent). Real printing to a printer. The serial and modem connections of Term, and file transfer. Mail (the Desk has a "Mail" section; no way to it was found). Macros, My Commands, Run Command. Import, templates of Write, mail merge if there is one. Comments and suggestions as an author (only seen in the sample). Crosstabs, filters, validation, names, protection and array formulas in Calc. Categories in Cards, attendees and time zones in Cal, the outline of Plan and of Notes, publishing notebooks. The key maps other than `auto` (so nothing here says whether the `cua` map makes Ctrl+S save). The themes `mono` and `plain`. The CMMC-68 edition. The screen-reader mode (`--linear`). Long documents and performance.

**Severity** in this file: high = blocks the work or loses it, medium = slows or confuses, low = polish. For wins the severity says how much the thing helped.

---

## 2. First ten minutes

1. **Launch.** The Desk appears at once: date, "Recent documents (none)", "Today (none)", "Tasks due (none)", "Mail (none)", a row `[Write] [Calc] [Notes] [Cards] [Cal] [Show] [Plan] [Term] [Files] [Settings]`, and a last line `F10 Menu  F1 Help  Arrows choose  Enter opens`. I knew what to press. I did not know what Cards, Plan, Show and Term were, and the last line does not change as the highlight moves over them. A single `v` in the title line at the right meant nothing to me (much later: it is the zoom mark).
2. **Menus.** F10 highlighted "File" but showed no menu; the last line said `Arrows or letter choose  Enter opens  Esc leaves`. Enter opened it. Every menu line then explains itself in the last line ("Create a new document"). Good. The Tools menu of the Desk is long and half of it meant nothing yet (My Commands, Search Index, History Settings).
3. **Help.** F1 gave "Help: The Home Window", well written. Some words were blue; Tab moved a highlight over them and Enter followed one. I found `b` for Back by trying the marked letter. Esc did not close the window; nothing on the last line said how to move in help or how to leave. Ctrl+F4 (from the Window menu) closed it. "Contents" listed Keys, Menus, Dialogs and so on, but none of the programs.
4. **Write.** Enter on `[Write]` gave an empty page and I typed a letter. Word wrap, the red mark on a misspelt word and Undo all behaved as expected. The last line read `Pg    Par   5 Ln 1 Col 13 p       INS*`: "Pg" with nothing after it, and a `p` I only later understood as the paragraph style.
5. **Saving.** I looked in the File menu: Save is Ctrl+W. (Later I pressed Ctrl+S out of habit in another session: the screen froze until Ctrl+Q. See UX-008.) Save As opened in the home directory, not in the `gus` directory that GUS had just made there. I typed `letter`, got `letter.gw`.
6. **Esc.** I pressed Esc to drop a selection. The last line showed `Esc - press a letter for Alt+letter, Es` (cut off), and the next arrow key did nothing. Esc is not "get me out" in a document: it is the first half of Alt.
7. **A table and a list.** Format > Table > New asked for rows and columns and drew a real table; Tab went from cell to cell and made a new row at the end. Alt+L and Alt+N (found in Format > Paragraph) made lists. All without help.
8. **PDF.** Ctrl+P offered PostScript, PCL, Epson and plain text, no PDF. I guessed File > Export: PDF was the first choice, and the last line said `Exported letter.pdf (pages: 1)`.
9. **Leaving and coming back.** Alt+X asked `Save the changes to letter.gw?`. On the next start the Desk showed `letter.gw` under Recent documents, already highlighted: Enter and I was back in the letter.

The moments of real confusion in these ten minutes were Esc, the frozen screen after Ctrl+S, the cut-off hints on the last line, and how to move in help.

---

## 3. Summary

### The five best things

1. **The last line tells you the keys, in the words of your terminal.** `Enter Edit  Ins New  Del Delete  Ctrl+F Find  F4 Category` in Cards, `PF1 Menu  PF2 Help` and `Esc 7 New  Esc 8 Delete` on a VT100, and every menu shows the key that this terminal really has (UX-038, UX-076, UX-083).
2. **It is hard to lose work in a named document.** Undo everywhere I tried, a question for every changed document at exit, a version for every save, and after `kill -9` the message `GUS ended without saving letter.gw. 24 changes were restored.` (UX-011, UX-013, UX-064).
3. **The programs know of each other.** A range copied in Calc is pasted into Write as a table; Quick Note and Quick Task work from anywhere and say where the thing went; tasks show up in the calendar and the day's events on the Desk; Find in Files looks through letters and notes alike (UX-029, UX-030, UX-065, UX-092).
4. **Commands can be found.** Menu lines explain themselves, and the command palette (Alt+F10) filters as you type and shows each command's key (UX-005, UX-027).
5. **The same program on every screen.** Colour xterm, VT100, 132 columns, a live resize down to 40x10, DOS: the same layout and the same words everywhere (UX-019, UX-038, UX-041).

### The five worst things

1. **Accented letters typed on a UTF-8 terminal become `??` and are stored wrong** (UX-009). A French, German or Spanish tester on any modern terminal meets this in the first sentence.
2. **Ctrl+S freezes the screen** until Ctrl+Q, on xterm and on VT100 (UX-008). Save is Ctrl+W; the habit of thirty years makes the program look dead.
3. **A document that was never saved is gone after a crash or a closed terminal window**, with no word about it at the next start (UX-012). Named documents are recovered very well, which makes the gap more surprising.
4. **Esc.** In a document it is half of Alt and eats the next key; in a dialog it cancels; in a chart it closes the window; in Calc on xterm it does nothing and on VT100 it swallows the next key; it does not leave Find in Cards or close Help (UX-007, UX-040).
5. **Hints cut off, and rules that change from program to program.** The last line's hints are overwritten by the position fields exactly where they matter (UX-006); "new" is Ctrl+N in Notes and Ins elsewhere, and Ctrl+N in Cards makes a new address book (UX-022); Notes save themselves, Cards, Cal and Plan do not (UX-023).

### Recurring themes

- **Text that does not fit is cut, without a sign.** Status hints, help lines, the calculator's hint, a key in the palette, a document title in the title line, the Print Preview at 80 columns (UX-006, UX-028, UX-048, UX-063, UX-066, UX-108).
- **Short codes without a legend.** `p`, `th`, `ol`, `INS*`, `INS+`, `v`, `^`, `*` before events, `x` before a ticked menu line (UX-003, UX-035, UX-057, UX-090).
- **Syntax you must know.** `[[Title]]` for links in Notes, `/friday @List !high` for tasks, `@object chart kind=bar` in a deck, `2026-12-29` for dates. The task dialog prints its syntax where you type, and that works; the others do not (UX-077, UX-093, UX-097).
- **The 8-bit view of the terminal.** Everything that is not ASCII goes wrong on a UTF-8 terminal: typing, the character table, the binary viewer (UX-009, UX-105, UX-109).
- **Wrong keys are silent.** Letters on the Desk, Del on an empty day, a letter that is no hot letter in a menu, Ctrl+W while the menu bar is active: nothing happens and nothing is said (UX-017, UX-091).
- **Wording is plain and mostly good**, sometimes unusual: "Put there:" for the replacement, "values parted by commas", "A name that DOS takes; Save again to use it". Error messages name the thing and often the remedy (UX-068, UX-084, UX-104).

---

## 4. The list

## General and Desk

### UX-001 · Desk · win · high
**Tried:** Start GUS for the first time with an empty home directory.
**Saw:** The Desk at once, with `[Write] [Calc] [Notes] [Cards] [Cal] [Show] [Plan] [Term] [Files] [Settings]` and the last line `F10 Menu  F1 Help  Arrows choose  Enter opens`. No questions, no set-up.
**Expected:** This.
**Keep:** The first screen that needs no explanation, and the four hints on the last line.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-002 · Desk · observation · medium
**Tried:** Find out what the ten entries of the launcher row are.
**Saw:** Only the names. The last line stays `F10 Menu  F1 Help  Arrows choose  Enter opens` whichever entry is highlighted. "Cards", "Plan", "Show" and "Term" I had to open to understand (contacts, tasks, slides, a serial terminal).
**Expected:** A few words about the highlighted entry, as the menus give for every line.
**Suggestion:** Show a description of the highlighted launcher entry on the last line, e.g. "Cards: names and addresses".
**Confidence:** high
**Done (Phase 2A):** the last line describes the highlighted entry ("Cards: names, addresses, telephone"), keys at the right (`t_links`, `test_home_gold`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-003 · General · observation · low
**Tried:** Understand the title line of a window.
**Saw:** A single `v` near the right end (`──── GUS Desk ────…──v──`). After Tile it became `^`. It is the zoom mark, which I only worked out from Window > Zoom. On VT100 and DOS there is no such mark.
**Expected:** Either nothing, or something that reads as "zoomed".
**Suggestion:** Explain it in the help page "Windows" at least; consider `[^]`/`[v]` or dropping it where there is no mouse.
**Confidence:** medium (I did not use the mouse; it may be a click target)
**Also raised by the owner:** OWN-10 (section 5).
**Done (Phase 2A):** the help page Windows explains the mark; the mark itself is unchanged.
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-004 · General · complaint · low
**Tried:** Open the menu with F10.
**Saw:** "File" is highlighted, no menu drops. Right moves along the bar, still nothing drops; Enter or Down opens. Leaving takes one Esc per level: from a submenu three Escs, and after the second one the bar is still active, where Ctrl+W is silently ignored.
**Expected:** F10 opens the first menu, and Right moves from open menu to open menu.
**Suggestion:** Drop the File menu on F10; let one Esc from a top-level menu return to the document.
**Confidence:** medium; needs a human to confirm how it feels
**Also raised by the owner:** OWN-06 (section 5).
**Done (Phase 2A):** F10 drops the first menu at once, Left closes one level and Esc all of it, also alone on a VT100 (t_tui_menu: test_keys, test_vt_keys).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-005 · General · win · high
**Tried:** Understand menu lines I did not know.
**Saw:** Each highlighted line is explained on the last line: `Create a new document`, `Write down a note without leaving what you do`, `Make a chart of the selection`. Menus also show the key of each command.
**Expected:** This.
**Keep:** The one-line explanation for every menu line.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-006 · General · complaint · medium
**Tried:** Read the hints on the last line in Write, Notes and Show.
**Saw:** The position fields are drawn over the hint. In Write: `Show the headings only, to fold, move a Pg  1 Par   5 Ln 1 Col 13 p       INS*`, `Arrows or letter choose  Enter opens  E Pg  1 …`, and the one that matters most: `Esc - press a letter for Alt+letter, Es Pg  1 Par  16 …`. In Notes: ``F6 List  Alt+O Follow link  F9 Outline  Alt+` Par   2 Ln 1 Col 49 p       INS*``. In Show: `to an audience, from the first Slide   1/1    Title       IN`.
**Expected:** A hint is shown whole while it is shown; the position can wait.
**Suggestion:** While a hint or message is up, give it the whole line (or shorten these texts to the space that is left at 80 columns).
**Confidence:** high (xterm and VT100, 80 columns)
**Also raised by the owner:** OWN-09, OWN-14 (section 5).
**Done (Phase 2A):** The last line shows one thing at a time: a hint or a message has the whole line, and the fields leave out what matters least on a narrow screen (`t_tui_loop`: test_status, test_status_narrow).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-007 · General · complaint · medium
**Tried:** Press Esc to "get out": to drop a selection in Write, to leave Find in Cards, to close Help.
**Saw:** In Write, Notes, Cards and Help, Esc arms a prefix (`Esc - press a letter for Alt+letter, Esc to cancel` where it fits) and the next key is used up: Esc then Left does nothing, Esc then a letter is Alt+letter. The selection stays, the Find line stays, Help stays. In dialogs Esc cancels. In a Calc chart window Esc closes the window. In Calc's sheet on xterm Esc shows nothing and the next letter is typed into the cell; on VT100 see UX-040.
**Expected:** Esc backs out of what I am in; at least the same thing in every program.
**Suggestion:** On terminals that have Alt (xterm, DOS) do not make a lone Esc a prefix; let it drop the selection, clear a Find line and close Help. Keep the prefix for VT100.
**Confidence:** high for what happened; needs a human to confirm how often it bites
**Also raised by the owner:** OWN-06, OWN-13 (section 5).
**Done (Phase 2A):** Where there is Alt a lone Esc is never a prefix: it drops a selection, ends a search or filter and closes help; on a VT100 Esc Esc does that; the setting "Esc key" can change it (`t_tui_loop`, `t_ed_tty`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-008 · General · defect · high
**Tried:** Save with Ctrl+S, as in most other programs.
**Saw:** The screen stops changing. What I typed afterwards (`zzz`) did not appear; after Ctrl+Q it appeared at once. Nothing on the screen says what happened. Reproduced on xterm (132x43) and on VT100. Save is Ctrl+W in GUS.
**Expected:** Ctrl+S saves, or at least does no harm and says "Save is Ctrl+W".
**Suggestion:** Switch off XON/XOFF on output for terminals that do not need it (xterm and the like) and make Ctrl+S save; where flow control must stay (a real VT100), nothing can be done but a line in the Keys help.
**Confidence:** high in the pty of the driver, reproduced on two terminal types; needs a human to confirm on a real terminal emulator
**Also raised by the owner:** OWN-15 (section 5).
**Done (Phase 2A):** Flow control is off on terminals that do not need it, so Ctrl+S saves; where it stays (setting "Flow control") Save is `Esc -`, and when a stopped screen goes on the last line says that Ctrl+S had stopped it and what Save is (`t_keys`, `make smoke`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** Think about ways to clearly communicate this to VT100 users, who may not be as expierenced, on CMMC-68 flow control presumably is visible to the OS via the register. If you need to, file a note for the OS to have a facility to inform user progrms, so you could present something on screen. Maybe the general case for systems too. 

### UX-009 · General · defect · high
**Tried:** Type `café naïve Zoë €5 — ok` in Write on a UTF-8 terminal (`TERM=xterm`, `LANG=en_US.UTF-8`).
**Saw:** `caf?? na??ve Zo?? ???5 ??? ok`: two or three question marks for each such character, also after Ctrl+L. Saved and exported to PDF, the text reads `cafÃ© naÃ¯ve ZoÃ« â‚¬5€” ok`. Backspace removes half a character. Settings > Terminal type offers auto, vt100, vt102, vt220, ansi, xterm, linear: nothing about the character set. The help page "Characters" (reached through "accents" in the Index) says only that a terminal without a character shows a question mark "but the character is right in your document", which is not the case here.
**Expected:** The letters I typed, on the screen and in the file.
**Suggestion:** Read and write UTF-8 when the locale or the terminal says so, or offer the character set in Settings and say so on first start when the locale is UTF-8.
**Confidence:** high (reproduced; the driver sends and decodes UTF-8 as modern terminals do). A human should confirm on their own terminal.
**Done (Phase 2A):** GUS finds out what the terminal shows (or Settings says it), takes typed UTF-8 as characters, writes documents in UTF-8, and shows what the terminal lacks as an underlined look-alike with its name on the last line (`t_scr_chars`, `t_scr_key`, `t_ioch`, `make smoke`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** This is really complicated. VT100 cannot represent these characters at all. VT220 has some of them and is an acceptable sub-set. Reality is you're going to need a dynamic translation layer, storing files with an expanded character set and substituting for what the user can see dynamically, I'm not sure what else is possible considering VT100 has strict ASCII, CP437 has its Latin-1 like set, VT220 has several but the traditional DEC international set mostly overlaps with CP437. This will need a detailed proposal and implementation plan to figure how A. How you're going to store them on disk for multi-platform systems, especially DOS. B. How you're going to present them to different users. TeX is smart here to use named ascii tags to show non-ascii, and maybe there's wisdom there

### UX-010 · General · defect · low
**Tried:** Delete a contact in Cards, and one date of a repeating event in Cal.
**Saw:** `Deleted Carla Zimmer   ~Ctrl+Z~ takes it back` and `Deleted Choir practice   ~Ctrl+Z~ takes it back`: the tildes are on the screen. Reproduced three times (twice in Cards, once in Cal).
**Expected:** `Ctrl+Z takes it back`, with the key highlighted as elsewhere on the last line.
**Suggestion:** Run this message through the same code that highlights keys in the other hints.
**Confidence:** high
**Done (Phase 2A):** A tilde marks a key in the text of the program only and never reaches the screen; the messages end in `Ctrl+Z Undo` (`t_tui_loop`, `t_cards`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** Agree, but "takes it back" is such a weird thing to say, "undo"?

### UX-011 · General · win · high
**Tried:** Kill GUS (`kill -9`) with unsaved changes in `letter.gw`, start again and open the letter.
**Saw:** `Recovery: GUS ended without saving letter.gw. 24 changes were restored. They are not saved in the file yet.` The text I had typed was there.
**Expected:** At best this.
**Keep:** The recovery, and this exact message: it says what happened, how much came back, and what state the file is in.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-012 · General · complaint · high
**Tried:** The same with documents that had never been saved: an "Untitled 1" in Write when the terminal went away (SIGHUP, while the question "Save the changes to Untitled 1?" was on the screen), and a "Workbook 1" in Calc at `kill -9`.
**Saw:** At the next start nothing: no message on the Desk, no recovery when Write or Calc was opened again. The text was gone.
**Expected:** After UX-011, the same care for untitled work; or at least a word that there was some.
**Suggestion:** Keep the journal of an untitled document in the settings directory and offer it at the next start.
**Confidence:** medium (two cases, different signals; I did not look for a file to recover from by hand)
**Done (Phase 2A):** A document that was never saved keeps its journal in the settings directory; after a crash, a kill or a hangup the Desk says how many there are, and a list opens or discards them (`t_docstray`; `t_appdoc`: test_unsaved).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** 

### UX-013 · General · win · high
**Tried:** Leave with Alt+X while documents had changes.
**Saw:** `Save the changes to letter.gw?` with Yes, No, Cancel; then the same for the next changed document, one after the other. With nothing changed, GUS ends at once.
**Expected:** This.
**Keep:** One clear question per document, and no question when there is nothing to ask.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-014 · Desk · win · high
**Tried:** Come back "the next day" and go on where I was.
**Saw:** "Recent documents" lists the last ones with the newest highlighted: Enter opens it. "Today" shows `19:00-20:30  Choir practice`; Enter on it opens the calendar. For the sample report the list shows its title ("The Garden in Its Firs>") in place of the path.
**Expected:** This.
**Keep:** The Desk as the place where yesterday's work and today's dates are one Enter away.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-015 · Desk · observation · low
**Tried:** Tell two recent documents apart by where they are.
**Saw:** At 80 columns the path column shows the beginning and cuts the end: `letter.gw      /home/chris/git/gus/bu>` for every file. The File Manager cuts paths the other way (`>host-linux-x86_64/share/examples/gus`), which is the useful way.
**Expected:** The end of the path, or `~/…`.
**Suggestion:** Cut paths on the left as the File Manager does, and write the home directory as `~`.
**Confidence:** high
**Done (Phase 2A):** paths are cut on the left with `>` and the home directory is `~` on Unix (`t_desk_home`, `test_paths`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-016 · Desk · observation · low
**Tried:** Move between the sections of the Desk.
**Saw:** Tab goes Recent, Today, launcher row and round again; Down runs through them too. Shift+Tab does nothing. The Desk remembers the section that was used last, also over a restart, so "Tab, Right, Enter" opened a different thing each time I came back.
**Expected:** Shift+Tab goes back; the highlight starts in the same place each time, or at least Home and End are predictable.
**Suggestion:** Make Shift+Tab work here as in dialogs and in help.
**Confidence:** high for Shift+Tab; whether remembering the section is good needs a human
**Also raised by the owner:** OWN-04 (section 5).
**Done (Phase 2A):** Shift+Tab goes to the section before, round the end as Tab does (t_desk_home: test_moving).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-017 · Desk · observation · low
**Tried:** Type `w` for Write, `c` for Calc; press F2, F3, F4, F5, F7, F9, F12; type a word.
**Saw:** Nothing at all, no sound either (the driver counts bells; there was none).
**Expected:** The first letter chooses a launcher entry; a wrong key gives some sign.
**Suggestion:** Let a letter move the highlight to the entry that begins with it.
**Confidence:** high
**Done (Phase 2A):** A letter moves the highlight to the next entry of the launcher row that begins with it, Enter starts it, and a letter with no entry rings the bell (t_desk_home: test_moving).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-018 · Desk · observation · low
**Tried:** Read the right half of the Desk after making tasks.
**Saw:** "Tasks due (none)" while two tasks were due in two and three days. "Mail (none)" although no program for mail is on the launcher row or in a menu. The help for the Desk speaks of "once the modules for them are installed".
**Expected:** "Tasks due" either says "today" or shows the next ones; no section for something that is not there.
**Suggestion:** Name the section "Due today" or show the next few with their dates; hide "Mail" while there is no mail.
**Confidence:** medium (I do not know what "due" is meant to cover)
**Done (Phase 2A):** "Due soon" shows tasks with their dates for the next 7 days, or as many as Settings says; Mail is hidden until a program provides it (`t_links`, `test_home`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** Since we have a fixed section, I'm fine with "Due soon". Maybe desk should be customizable in terms of widgets/what is shown

### UX-019 · General · win · medium
**Tried:** Work with several documents: a second document, switching, both on the screen; then change the size of the terminal.
**Saw:** Alt+0 lists the windows with digits; Ctrl+F6 goes round; Tile puts them one below the other. Resizing 132x43 to 80x24 to 40x10 and back redrew everything correctly each time, the table in the letter was narrowed to fit.
**Expected:** This.
**Keep:** The window list with digits, and the clean redraw at any size.
**Confidence:** high
**Also raised by the owner:** OWN-10, OWN-16 (section 5).
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-020 · General · observation · low
**Tried:** Close a window from the Window menu with the letter C.
**Saw:** All windows were cascaded: `c` is Cascade. By then seven windows were open (every program and every search result stays open until closed), drawn one over the other. Zoom is kept per window, so after zooming one, the next still appears small.
**Expected:** C closes; or one would not open the menu for it at all.
**Suggestion:** Give Close the letter C and Cascade another; consider zooming all windows together.
**Confidence:** high for what happened; low on whether a person would make the same slip
**Also raised by the owner:** OWN-16, OWN-20 (section 5).
- [ ] Accept  - [x] Reject  - [ ] Already known
**Owner's notes:** This is a little complicated, more of a hotkey issue than anything else.

### UX-021 · General · observation · low
**Tried:** Go back to the Desk, or to the File Manager, from each program by menu.
**Saw:** Write, Cal and Show have "Home Alt+G" and "File Manager Alt+A" in the View menu (Notes has only Home there); Calc has them in the Window menu (and has no View menu); Term has neither. The Desk's own View menu offers Calendar, Plan, Notes and Terminal, but not Write, Calc, Cards or Show.
**Expected:** The same place in every program.
**Suggestion:** Put Home and File Manager into the Window menu everywhere (it exists in all programs), and list all programs or none in the Desk's View menu.
**Confidence:** high
**Done (Phase 2A):** Home and File Manager are in the Window menu of every program; the View menu of the Desk lists all programs (`grc_test.py`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** It is interesting we have a partially duplicated list of programs in view. Home should certainly be everywhere to go back, file manager is a good idea

### UX-022 · General · complaint · medium
**Tried:** Make a new thing in each program.
**Saw:** Notes: Ctrl+N makes a new note. Cards, Cal, Plan: Ins makes a new contact, event, task. Ctrl+N in Cards opens "New Address Book" with a file dialog and the name `book2.grf`. In Write, Calc, Show Ctrl+N is a new document.
**Expected:** One key for "a new one of what I am looking at".
**Suggestion:** Let Ins and Ctrl+N both make a new item in Notes, Cards, Cal and Plan, and move "new file" to the File menu without a key.
**Confidence:** high
**Also raised by the owner:** OWN-03, OWN-15 (section 5).
**Done (Phase 2A):** Ctrl+N and Ins make a new item in Notes, Cards, Cal and Plan alike (`t_keys`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-023 · General · complaint · medium
**Tried:** Understand when my contacts, events, tasks and notes are saved.
**Saw:** Notes says (in help) that notes are saved when you leave them. Cards, Cal and Plan show `changed` at the right of the last line until Ctrl+W, then `being written`, then `saved`. A task added with Quick Task from another program said `Added to your tasks: Post the letter`, and at exit GUS asked `Save the changes to plan.grf?`.
**Expected:** Lists of small things save themselves, as the notes do; or all of them ask.
**Suggestion:** Save Cards, Cal and Plan after each change (undo and versions are there to go back).
**Confidence:** high for what happened; the intent needs the owner
**Also raised by the owner:** OWN-15 (section 5).
**Done (Phase 2A):** Cards, Cal and Plan save by themselves after each change, in idle slices through the document service; the last line says `!` or "file not written" when the file cannot be written, in Notes too (`t_docpow`, `t_recpow`, `t_cards`, `t_notes_save`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-024 · General · observation · low
**Tried:** Copy in Write and in Calc.
**Saw:** Calc says `Copied` on the last line. Write says nothing.
**Expected:** The same small confirmation in both.
**Suggestion:** Say `Copied` in Write (and wherever Ctrl+C works).
**Confidence:** high
**Also raised by the owner:** OWN-15 (section 5).
**Done (Phase 2A):** Copy says `Copied` in every program (`t_ed_edit`, `t_calc_ui`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** In general, the status line should have clear and consistent verbage between all the programs

### UX-025 · General · observation · low
**Tried:** Use F11 after reading in the Notes help that "F11 (Esc *) opens the page of today everywhere in GUS".
**Saw:** On the Desk F11 opened today's journal page. In Calc F11 is "New Chart..." (Data menu) and opened the chart dialog.
**Expected:** What the help says, or a help text that says "except in Calc".
**Suggestion:** Give one of the two another key.
**Confidence:** high
**Done (Phase 2A):** F11 (`Esc *`) opens the page of today everywhere; New Chart in Calc is Alt+F1 and Alt+B (`t_keys`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** Clear and consistent hotkeys between programs

### UX-026 · General · observation · low
**Tried:** Use the keys I know from other programs.
**Saw:** Save is Ctrl+W, Italic is Ctrl+T, Typewriter is Ctrl+K, Replace is Alt+/, Find Next is F3. All are shown in the menus, so they can be learned; none is where a user of other office programs looks first. Settings has a key map `cua` (not tried).
**Expected:** Nothing else from a program that also runs on a VT100; but a first-day user will stumble.
**Suggestion:** If the `cua` map gives Ctrl+S and Ctrl+I, say so on the Keys help page; see also UX-008.
**Confidence:** medium (key maps not tested)
**Also raised by the owner:** OWN-15, OWN-20 (section 5).
**Done (Phase 2A):** The map `modern` has Ctrl+S, Ctrl+I, Ctrl+H, F5 and the other usual keys, with a second key where a terminal cannot send the first; the old set is the map `classic`, and the Keys page of the help names both (`t_keys`, `t_tui_keys`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** Yes this I absolutely expect to be corrected. Ctl-I italic, Ctl-B Bold, etc. Office/LibreOffice standard hotkeys as the default is absolutely the way to go. People are using this program in the 21st century, so historic hotkeys should not be the default. We already have hotkey personalities, leave the old style hotkeys few people know there, make the defaults the modern set.

### UX-027 · General · win · high
**Tried:** Find a command without knowing its menu (Alt+F10, "Command Palette").
**Saw:** A list of all commands with their keys; typing `word` left `Word Count...`, `Delete Word Left  Ctrl+Bksp`, `Word Left  Ctrl+Left` and so on; Enter ran the first.
**Expected:** This.
**Keep:** The palette, the filtering, the keys beside the names.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-028 · General · observation · low
**Tried:** Read the palette.
**Saw:** A middle column of internal names (`acc.calculator`, `edit.select.wordright`, `app.palette`) and a key cut off: `Shift+Ctrl+Righ`.
**Expected:** Names for people only, and whole keys.
**Suggestion:** Drop or dim the internal names (or show them only in My Commands), and give the key column the room.
**Confidence:** high
**Done (Phase 2A):** The palette shows names and whole keys, no internal names (`t_tui_std`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-029 · General · win · high
**Tried:** Search for something I wrote, without knowing where (Tools > Find in Files, Alt+\).
**Saw:** A dialog whose fields explain themselves ("part of it, or with * and ?", "(empty: your documents)"). `tulips` gave `2 found, 11 files read` with both notes and the line of text; `dinner` found the letter in the home directory. Enter opened the document; the last line read `Enter opens  F3 View  Space Stop or continue  Alt+\ New search`.
**Expected:** This.
**Keep:** One search over everything, with the hints inside the dialog.
**Confidence:** high
**Done (Phase 2A):** opening, importing, exporting, packets and the manual now show the same progress box as saving, sorting and printing did, and Esc stops them; it comes only for work of more than a second and is painted at most four times a second (`t_tell`, `t_tui_std`, golden screen `progress_vt100`).
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:** We may want to consider progress bars here and in any long operations that open if it takes more than set time like 2 seconds. Probably need a general scrub through long operations to understand where that makes sense, search, save, open, etc.

### UX-030 · General · win · medium
**Tried:** Write down a thought and a task while in another program (Alt+!, Alt++).
**Saw:** A small dialog each; afterwards `Kept in the notebook general` and `Added to your tasks: Post the letter` (the `/tomorrow` I typed was understood), and I was where I had been.
**Expected:** This.
**Keep:** Both, and the message that says where the thing went.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-031 · General · win · medium
**Tried:** Get back something I had copied earlier (Alt+F9, Clipboard History).
**Saw:** `Copied, the latest first:` with `calc    Item Jan Feb Total`, `calc    1210.5`, `write   one`, and buttons Paste, Forget, Forget All.
**Expected:** More than I expected.
**Keep:** The history with the program each piece came from.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-032 · General · complaint · medium
**Tried:** Save the first letter and find it again.
**Saw:** Save As starts in the directory GUS was started from (here the home directory; in the DOS edition `C:/`, the program's own directory), although GUS had made a directory `gus` in the home directory, where cards, calendar, plan and notes go. Beside each saved document a hidden file appears (`.letter.gw.gj`, 5 KB for a 400-byte letter).
**Expected:** Documents go where GUS keeps the rest, unless I say otherwise.
**Suggestion:** Start Save As in the documents directory of GUS when the program was started without a file argument.
**Confidence:** medium (the intent may be "the current directory, as Unix does")
**Also raised by the owner:** OWN-17 (section 5).
**Done (Phase 2A):** File dialogs begin in GUS's documents directory if GUS was started in the home directory without a file; started in another directory they begin there, as a Unix user expects. The setting `home.dir` goes before both. Later they begin in the directory used last in the session (`t_app`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-033 · General · win · low
**Tried:** Look at Tools > Usage Statistics, wary of the name.
**Saw:** `Nothing was counted yet.` and one box: `[ ] Count on this machine what I use (it stays here)`, off.
**Expected:** This.
**Keep:** Off by default, and the four words in brackets.
**Confidence:** high
**Done (Phase 2A):** On by default; commands are counted in memory, a typed letter costs nothing, and the file is written in idle time and at the end (`t_admin`, `test_watch` in `t_tui_std`).
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:** Collect statistics by default, clean up checkbox, "Store statistics (local only)". You may want to assess performance impact first though in case it's significant

### UX-034 · General · observation · low
**Tried:** Find out which version I am testing, from inside the program.
**Saw:** The Help menu has This Window, Contents, Keys, Accessories, Print Manual, Save Manual As. No "About", no version on the Desk. Outside, `gus --version` says `GUS 0.2.0-alpha2-dev`.
**Expected:** The version somewhere on the screen; testers must name it in every report.
**Suggestion:** Add "About GUS" to the Help menu, or put the version on the Desk's first line.
**Confidence:** high (I looked through every menu of the Desk)
**Also raised by the owner:** OWN-23 (section 5).
**Done (Phase 2A):** Help > About GUS, and the version in the first line of the Desk (`t_desk_home`, `test_about`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-035 · General · observation · low
**Tried:** Read a ticked menu line.
**Saw:** `│xZoom           Ctrl+F10 │`, `│xSpelling Marks      │`, `│xBars              │`: a letter x against the name, in the column of the border's padding.
**Expected:** A mark that cannot be read as part of the word.
**Suggestion:** Use `*` or `√` (where the terminal has it), or a column of its own.
**Confidence:** high; how it looks in colour needs a human
**Done (Phase 2A):** A ticked line has a diamond in a column of its own, `*` where there are only ASCII characters; linear mode still says on and off (t_tui_menu: test_keys, golden screen tuiticks_vt100).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** All character sets and terminals have the diamond, most have the ball, probably better than "x" in general

### UX-036 · Settings · win · medium
**Tried:** Change a setting: the theme and my name.
**Saw:** One small dialog (Screen and keys, Printing, You). Theme `dark` was applied the moment I pressed OK; the name appeared at the top right of the Desk and later in the "By" column of Versions.
**Expected:** This.
**Keep:** Few settings, applied at once.
**Confidence:** high; how the themes look needs a human
**Also raised by the owner:** OWN-04, OWN-12 (section 5).
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-037 · Settings · observation · low
**Tried:** Read the Settings dialog as a newcomer.
**Saw:** `FPU card: none` beside the theme (on a Linux PC), terminal type `linear`, printer drivers by short name (`ps`), and a second place for settings, Tools > History Settings, that I found only later.
**Expected:** Only what I can act on, in words I know.
**Suggestion:** Show the FPU line only on the machines where it means something; write "PostScript" for `ps`.
**Confidence:** high
**Also raised by the owner:** OWN-04 (section 5).
**Done (Phase 2A):** the FPU card shows on a CMMC-68 only, names are written out, and a button History opens the other settings (`t_desk_home`, `test_settings_more`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-038 · General (VT100) · win · high
**Tried:** Use GUS with `TERM=vt100`.
**Saw:** The last line reads `PF1 Menu  PF2 Help`; Cal offers `Esc 7 New  Esc 8 Delete`; the menus show `Esc 9`, `Esc X`, `Esc +`, `Esc Enter` where xterm shows function and Alt keys; misspelt words are bold and underlined in place of red; slides present with big letters in reverse video.
**Expected:** Less.
**Keep:** Showing the keys this terminal has, everywhere.
**Confidence:** high; legibility on a real VT100 needs a human
**Also raised by the owner:** OWN-13 (section 5).
**Done (Phase 2A):** Kept: menus and hints name keys that this terminal can send, now also for a VT220 with its F6 to F12 (`t_keys` tries every key of every menu on six kinds of terminal).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** Dont't forget, we support VT220 too which has Fn keys

### UX-039 · General (VT100) · observation · low
**Tried:** Think through moving between xterm and a VT100-type terminal with a PC keyboard.
**Saw:** On xterm F1 is Help and F10 the menu. With `TERM=vt100`, PF1 is the menu and PF2 is Help; a PC keyboard's F1 sends the code of PF1, so F1 opens the menu and F2 opens Help.
**Expected:** Help on the same key if the keyboard has it.
**Suggestion:** None for a real VT100. For emulators that announce vt100 but send F-keys, a note in the Keys help.
**Confidence:** medium; needs a human with such a set-up
**Also raised by the owner:** OWN-15, OWN-20 (section 5).
**Done (Phase 2A):** The first session on a terminal without Alt says once that Esc and then the key stand for Alt and that PF1 is the menu and PF2 help, and the help has a page on VT100 keys (`make smoke`, `t_desk_home`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** Maybe a note somewhere one time that VT100 mode substitudes Fn keys for Esc. Not sure how to make it visible enough without annoying VT100 users

### UX-040 · General (VT100) · defect · medium
**Tried:** In Calc on VT100, use the keys the menu shows: `Esc H` for New Chart, and `Esc G` for Home, pressing Esc, then the letter a third of a second later.
**Saw:** After Esc the last line shows just `Esc`; the letter is then used up and nothing happens (no chart dialog, still in the sheet). Sent without a pause (as one burst) the same keys work. In Write on the same terminal the slow way works (`Esc -` closed the window, `Esc G` went Home). With a selection made by PF3 (mode `EXT`), Esc ended the selection and the `h` that followed was typed into the cell, replacing the 280 that was there. Reproduced three times.
**Expected:** "There is no hurry", as the Keys help says: Esc, then the letter, at any speed, in every program.
**Suggestion:** Make Calc treat a lone Esc as the other programs do, and show the full hint.
**Confidence:** high in the driver; a human should confirm at a real keyboard
**Done (Phase 2A):** Calc treats Esc as the other programs do: at any speed the next key goes with it, and the last line has the full hint (`t_calc_ui`, `t_tui_loop`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-041 · General (DOS) · win · medium
**Tried:** Save a document as `myletterlong` in the DOS edition.
**Saw:** The name became `MYLETTER.gw` in the field, with the line `A name that DOS takes; Save again to use it`. One more Enter saved it: `Saved MYLETTER.gw`. Everything else looked and worked as on Unix (double lines in the title, arrows in the scroll bars).
**Expected:** An error message; this is better.
**Keep:** Offering the corrected name. (The sentence could be plainer: "Shortened for DOS. Press OK again to save under this name.")
**Confidence:** high under emu2
**Done (Phase 2A):** Long names are used where the DOS has them, and a name is shortened, with a plainer sentence, only where it has not (`t_lfn`, against a simulated DOS: no DOS with long names was at hand).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** Some DOS also has LFN, so be sure shortening in user software is necessary, if so, then prompt, otherwise use the OS LFN support

### UX-042 · General (DOS) · observation · low
**Tried:** Read paths in the DOS edition.
**Saw:** `In C:/` in Save As and `C:/` in the File Manager, with a forward slash; file names in mixed case (`MYLETTER.gw`).
**Expected:** `C:\` and one case.
**Suggestion:** Show paths with backslashes on DOS.
**Confidence:** high under emu2
**Done (Phase 2A):** Paths have backslashes on DOS in dialogs, the file manager, Recent and messages; typed ones may have either (`t_lfn` on DOS).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-043 · General (DOS) · observation · low
**Tried:** Watch the last line while typing in Write in the DOS edition.
**Saw:** After typing 44 characters the last line still read `Pg    Par   1 Ln 1 Col  1 p       INS` (no `*`); after the next command it read `Col 45`. On Unix the fields follow each key.
**Expected:** The same as on Unix.
**Suggestion:** None until confirmed.
**Confidence:** low: seen once, may be the emulator or my waiting time; needs a human on a real DOS machine
**Done (Phase 2A):** The fields follow 0.3 s after the last key, as on Unix, and no longer up to a second (`t_tui_loop`: test_pause).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:** Check for it, I didn't see that, but I'm running interactively with different settings

## Help

### UX-044 · Help · win · high
**Tried:** Press F1 wherever I was.
**Saw:** A page about that window: "The Home Window", "Notes", "Write" (with its own list of sub-pages). Plain sentences, key tables with a PC and a VT100 column, blue words that are links, `b` goes back to the place I came from, up to 16 pages.
**Expected:** This.
**Keep:** Help by context, and the writing.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [x] Already known
**Owner's notes:**

### UX-045 · Help · complaint · medium
**Tried:** Move around in the help window and leave it, from what the screen says.
**Saw:** The last line is only `F10 Menu  F1 Help`. The line `Contents   Index   Back   Close` has marked letters, which is how I found `c`, `i`, `b` and `l`; that Tab chooses a link, Enter follows it and Space pages I found by trying. All of it is on the page "Using Help", the tenth entry of Contents.
**Expected:** The keys of the help window on its last line, as every other window has.
**Suggestion:** Last line in help: `Tab Link  Enter Follow  B Back  C Contents  I Index  L Close`.
**Confidence:** high
**Done (Phase 2A):** the last line of the help window and of the help box gives the keys (`t_tui_help`, screen `tuihelp_vt100`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-046 · Help · complaint · medium
**Tried:** Find the help for Write, Calc and the other programs from "Contents".
**Saw:** Contents lists Keys, Menus, The command palette, Dialogs, Choosing files, Windows, Macros, Accessories, Lines for screen readers, Using help, Index. No program. (Looked at twice.) The pages exist: F1 inside Write shows "Help: Write"; the Index has "Calc", "Calendar", "Cards".
**Expected:** The programs at the top of Contents.
**Suggestion:** Add the nine programs and the File Manager to the Contents page.
**Confidence:** high
**Done (Phase 2A):** Contents begins with the programs, the File Manager and Settings (`t_tui_help`, `test_links`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-047 · Help · observation · low
**Tried:** Close help with Esc.
**Saw:** Opened with F1 from a window, Esc does not close it (it arms the Alt prefix, UX-007); `l` or Ctrl+F4 does. Opened from a dialog or a menu, the help is a smaller box and Esc closes it. "Using Help" says so.
**Expected:** Esc closes help, always.
**Suggestion:** See UX-007.
**Confidence:** high
**Done (Phase 2A):** Esc closes help however it was opened (on a VT100 Esc Esc, or L) (`t_tui_help`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-048 · Help · defect · low
**Tried:** Read help pages at 80 columns.
**Saw:** Lines that run under the scroll bar and are cut. Help: Notes: `type       only notes with these words in title or tags; #word: with this ta▒`. Help: Dialogs, in the smaller box that opens from a dialog: `Enter             press the button drawn bold, usually OK, or the b▒`.
**Expected:** Every line whole.
**Suggestion:** Wrap the second column of key tables, or check the help source for lines too long for the narrow box.
**Confidence:** high (static text)
**Done (Phase 2A):** the last column of a table is wrapped, and the build refuses lines that cannot fit (`t_tui_help`, `test_wrap`; `grc_test.py`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-049 · Help · observation · medium
**Tried:** Get help on one thing: F1 on a highlighted menu line (File > Import), and F1 inside the Characters dialog.
**Saw:** "Help: Menus" (how menus work) and "Help: Dialogs" (how dialogs work). The Help menu's own line promises `Explain the current window or command`.
**Expected:** The page about Import, and the page about Characters (which exists: I reached it through the Index).
**Suggestion:** Let F1 on a menu line or in a dialog open the page of that command when there is one.
**Confidence:** high for these two cases
**Done (Phase 2A):** F1 on a menu line or in a dialog opens the help at that command or dialog; `make help-check` lists what has no place (`t_tui_help`, `test_context`; `t_calc_ui`, `test_help`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-050 · Help · observation · low
**Tried:** Use the Index.
**Saw:** One long alphabetical list mixing page titles and lower-case keywords (`calculate`, `Calculator`, `crosstab`, `Crosstabs`, `blind`, `braille`, `diamond`), with "Export and Import" twice running. No way to type a few letters to jump (a letter is a command: `c` is Contents).
**Expected:** A list I can search by typing.
**Suggestion:** Tell entries with the same title apart ("Export and Import (Calc)"); let `/` or typing search the index.
**Confidence:** high
**Done (Phase 2A):** entries that read the same name their program, and letters typed in the index find an entry (`t_tui_help`, `test_index`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

## Write

### UX-051 · Write · win · high
**Tried:** Write a letter.
**Saw:** An empty page at once, lines wrap, Enter ends a paragraph, a misspelt word (`afterone`) turns white on red as I go, Ctrl+Z and Ctrl+Y take back and bring back a word or so at a time, `There is nothing to undo` when there is not.
**Expected:** This.
**Keep:** No dialog before the first word; undo in sensible steps.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-052 · Write · win · high
**Tried:** Make a small table.
**Saw:** Format > Table > New asks `Rows: 3`, `Columns: 3`; the table is drawn with lines; Tab goes to the next cell and makes a new row after the last one. Down from the last row leaves the table. The Table menu has rows, columns, sort, header row.
**Expected:** This.
**Keep:** Tab making the next row.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-053 · Write · observation · low
**Tried:** Press Enter inside a table cell.
**Saw:** A new row was added below (I typed `Extra`, Enter, `x`: `x` stood in the first cell of a new row).
**Expected:** A second line in the same cell, or the cell below.
**Suggestion:** None, if cells are meant to hold one paragraph; otherwise let Enter go down a cell.
**Confidence:** medium (seen once)
**Done (Phase 2A):** A cell holds one paragraph: Enter goes to the cell below, in the last row it makes a new one, and the dialog for a new table says so (t_ed_table test_enter).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-054 · Write · win · medium
**Tried:** Make a bulleted and a numbered list.
**Saw:** Format > Paragraph shows `Bullets Alt+L`, `Numbers Alt+N`. Each Enter makes the next item; Enter on an empty item ends the list. In the PDF the `*` of the screen is a real bullet.
**Expected:** This.
**Keep:** Ending the list with an empty Enter.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-055 · Write · observation · low
**Tried:** Make a sub-item in a bulleted list with Tab.
**Saw:** `*         Brie`: a wide gap after the bullet, same level. The Format menu has Raise Level and Lower Level (Shift+Alt+Left and Right), which I did not connect with lists at first.
**Expected:** Tab at the start of an item lowers it a level.
**Suggestion:** Let Tab and Shift+Tab at the start of a list item change its level.
**Confidence:** medium (I did not try Lower Level on a list)
**Done (Phase 2A):** Tab and Shift+Tab in front of a list item lower and raise its level, in Write and Notes; elsewhere in it Tab is a tab (t_wr test_styles, t_notes test_tab).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-056 · Write · win · medium
**Tried:** Check spelling (F7), count words.
**Saw:** A dialog with `Not known: afterone`, `Change to: after one`, a list of suggestions, and Change, Change All, Ignore, Ignore All, Add. Word Count gives words, sentences, "Reading ease" and "School grade".
**Expected:** This.
**Keep:** Both.
**Confidence:** high
**Also raised by the owner:** OWN-11 (section 5).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-057 · Write · observation · medium
**Tried:** Read the right half of the last line.
**Saw:** `Pg    Par   5 Ln 1 Col 13 p       INS*`. "Pg" is empty until something makes Write count pages, then `Pg  1`. The letter after Col is `p`, `h1`, `h2`, `ol`, `th`, `tr` as I move (the style, I gather). After a save the end reads `INS+`, before it `INS*`, in a fresh document `INS`.
**Expected:** Words, or a legend one key away.
**Suggestion:** Write the style's name ("Body", "Heading 2", "Table"); explain `*` and `+` on the Write help page or show "changed".
**Confidence:** high; I never learned what `+` means
**Also raised by the owner:** OWN-08, OWN-09, OWN-14 (section 5).
**Done (Phase 2A):** The style has its name ("Body", "Heading 2"), and the last word is Changed, Saving, Saved or Not saved; the page Write of the help explains the line (`t_wr`: test_fields).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-058 · Write · win · medium
**Tried:** Find a word (Ctrl+F) from the end of the document.
**Saw:** `The end of the document is reached. Go on from the beginning?` Yes: the word is found and highlighted.
**Expected:** This.
**Keep:** Asking before wrapping.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-059 · Write · observation · low
**Tried:** Find Next (F3) when the word occurs once.
**Saw:** The same question again; after Yes the same place, no word that this is the only one.
**Expected:** "No other place found."
**Suggestion:** Say so when the search comes back to where it started.
**Confidence:** high
**Done (Phase 2A):** The search says when it is back where it began, and when the present place is the only one (t_wr_find test_round).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-060 · Write · observation · low
**Tried:** Read the Find, Replace, Print and Export dialogs.
**Saw:** `[ ] Also deleted text` in Find and Replace, `Suggestions:  marked  v` in Print and Export: both belong to suggested changes, which a new document does not have. Replace asks `Find what:` and `Put there:`.
**Expected:** These choices only when the document has suggestions; "Replace with:".
**Suggestion:** Hide or grey both when there are no suggestions.
**Confidence:** high
**Also raised by the owner:** OWN-13 (section 5).
**Done (Phase 2A):** "Also deleted text" is disabled in a document without suggestions, as the choice in Print and Export was already (t_wr_find test_deleted).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-061 · Write · win · high
**Tried:** Make a PDF of the letter.
**Saw:** File > Export, PDF is the first and chosen format, the name is `letter.pdf`, the last line then says `Exported letter.pdf (pages: 1)`. The PDF holds the text, the table and the lists (checked with a PDF tool).
**Expected:** This, once found.
**Keep:** PDF as the first choice and the message with the page count.
**Confidence:** high
**Also raised by the owner:** OWN-17, OWN-23 (section 5).
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-062 · Write · observation · low
**Tried:** Look for PDF in the Print dialog (Ctrl+P), where I looked first.
**Saw:** `Print as`: PostScript, PCL (LaserJet), Epson FX, Epson LQ, Plain text. `Printer: (empty: the usual one)`.
**Expected:** PDF, or a pointer to Export.
**Suggestion:** A line in the Print dialog: "For a PDF file use File > Export".
**Confidence:** high
**Also raised by the owner:** OWN-17 (section 5).
**Done (Phase 2A):** The Print dialogs say "For a PDF file use File > Export" (t_show_tty, t_calc_ui: golden screens).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-063 · Write · defect · medium
**Tried:** Look at the letter in Print Preview (Ctrl+F9) at 80 columns.
**Saw:** The page is wider than the window and is cut on the right: `Thank you for the lovely dinner last week. I wanted to write and say` and on the next line `ask whether you would like to come to us in January.`; the words "how much we enjoyed it, and to" cannot be seen. Right and Left do not move the page. `w` (Full Width, from the View menu) made the left margin wider and cut more. At 132 columns the whole line shows.
**Expected:** The whole width of the page, or a way to move sideways, or a sign that there is more.
**Suggestion:** Scroll sideways with Left and Right, and mark the cut edge.
**Confidence:** high (80 columns twice, 132 columns once)
**Done (Phase 2A):** Left and Right scroll a page that is wider than the window, `<` and `>` mark a cut edge; the normal mode is the one that fits (t_wr_page test_sideways, golden write_preview_vt100).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-064 · Write · win · high
**Tried:** Look at File > Document > Versions after an evening of saving.
**Saw:** A list `Saved / By / Changes / Comment` with one line per save, and View, Compare, Restore, Save New.
**Expected:** Nothing of the kind.
**Keep:** A version per save without asking for it.
**Confidence:** high (I only opened the list; Restore not tried)
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-065 · Write · win · high
**Tried:** Move numbers from Calc into the letter: select A1:D4 in Calc, Ctrl+C, go to the letter, Ctrl+V.
**Saw:** A table of four columns and four rows with the values, drawn like one made in Write.
**Expected:** Text with tabs.
**Keep:** This.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-066 · Write · observation · low
**Tried:** Read the title line of the sample report.
**Saw:** `report.gw - The Garden in Its First Yea`: the title is cut in a word, with room to spare on both sides at 80 columns.
**Expected:** The whole title (it fits) or `...`.
**Suggestion:** Use the room there is; mark a cut with `>` as the Desk does.
**Confidence:** high
**Done (Phase 2A):** A title uses the whole line, what does not fit ends in `>`, and the number of the view and `(read only)` are never cut off (`t_tui_win`: test_caption).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-067 · Write · observation · low
**Tried:** Select text.
**Saw:** Shift+End and Shift+arrows select on xterm. F8 starts selecting with the arrows and says `Move the cursor to extend the selection`. Esc does not end the selection (UX-007); moving the cursor does.
**Expected:** This, but for Esc.
**Suggestion:** See UX-007.
**Confidence:** high
**Also raised by the owner:** OWN-07, OWN-09 (section 5).
**Done (Phase 2A):** Esc drops the selection and ends the mode of F8 (`t_ed_tty`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

## Calc

### UX-068 · Calc · win · high
**Tried:** A small budget: labels, numbers, `=B2+C2`, `=sum(b3:c3)`.
**Saw:** Typing starts an entry, arrows and Enter end it and move on, lower-case formulas are taken and shown in capitals, results at once. The corner of the last line says `READY`, `ENTER`, `EDIT`. A wrong formula is not taken: the entry stays open with `There is no such cell`, `A parenthesis is missing, or there is one too many`, `Something else is expected here`. `=sum` alone gives `#NAME?`.
**Expected:** This.
**Keep:** Refusing a broken formula with a sentence, and keeping what I typed.
**Confidence:** high
**Also raised by the owner:** OWN-25 (section 5).
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-069 · Calc · defect · low
**Tried:** Mend `=sum(b2:c3` after the message about the parenthesis by typing `)`.
**Saw:** The cursor had been put just after the `=`: the result was `=)sum(b2:c3`. Reproduced.
**Expected:** The cursor where the parenthesis is missing (the end), or where it was.
**Suggestion:** For this message leave the cursor at the end of the entry.
**Confidence:** high
**Also raised by the owner:** OWN-25 (section 5).
**Done (Phase 2A):** After an error the cursor is where the formula is wrong, at the end if a parenthesis is missing (t_calc_fhelp, t_calc_ui).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-070 · Calc · win · medium
**Tried:** Copy a formula to the next column.
**Saw:** Ctrl+C: `Copied`. Ctrl+V in C4: `=SUM(C2:C3)`, the references moved with it.
**Expected:** This.
**Keep:** The word on the last line.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-071 · Calc · observation · low
**Tried:** See what I have selected with Shift+arrows.
**Saw:** The line above the sheet shows only the cell with the cursor (`C3       280`) while A1:C3 is selected; the last line shows no range either. The chart dialog then showed `Cells: A1:C3`.
**Expected:** The range, e.g. `A1:C3`, where the cell's name is.
**Suggestion:** Show the range and its size while a selection is extended.
**Confidence:** medium (the cells themselves are highlighted in colour, I take it; needs a human)
**Also raised by the owner:** OWN-07 (section 5).
**Done (Phase 2A):** Chart and the other range dialogs begin with the selected range, which the entry line names as well (t_calc_rui).
**Done (Phase 2A):** The last line shows the range, its size and its sum, `A1:C3  3x3  Sum 1,284.50` (`t_calc_ui`: test_last_line).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-072 · Calc · win · high
**Tried:** A chart of the budget.
**Saw:** Data > New Chart (F11) opens one dialog: kind (Bars, Lines, Scatter, Pie), `Cells: A1:C3` filled in, `[X] First row: names`, `[X] First column: names`, titles, scale. OK draws bars with an axis, labels and a legend in the window, also on VT100. The chart's own menu changes the kind.
**Expected:** Less in a terminal.
**Keep:** The dialog that is already right when it opens.
**Confidence:** high; how readable the bars are needs a human
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-073 · Calc · observation · low
**Tried:** Find the chart command, and the chart again later.
**Saw:** Charts are in the Data menu, not in an Insert or Chart menu; Esc in the chart window closes it and the chart is then only under Data > Charts...
**Expected:** Either is fine once known.
**Suggestion:** None, or a hint in the chart window's last line: `Esc Back to the sheet`.
**Confidence:** medium
**Also raised by the owner:** OWN-17 (section 5).
**Done (Phase 2A):** The chart window's last line says `Esc Back to the sheet  Enter Change  Del Delete` (t_calc_chart: test_window, golden screens calc_chart and calc_chart_vt100).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-074 · Calc · win · medium
**Tried:** Show the numbers with two decimals (Format > Number, Alt+1).
**Saw:** A list of formats with `Code:` and `Example:  2390.5` for the current cell; `#,##0.00` gave `1,800.00`. Sort asks `Rows of  B2:D4`, `[ ] The first row has titles: leave it`, three keys.
**Expected:** This.
**Keep:** The example line.
**Confidence:** high (Sort only opened, not run)
**Also raised by the owner:** OWN-24 (section 5).
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-075 · Calc · observation · low
**Tried:** Read File > Export and the File menu.
**Saw:** Export: CSV, TSV, PDF, PostScript, PCL, line printer, then a check box `[ ] CSV and TSV: hidden rows, too` in the middle of the radio buttons, then 1-2-3 (WK1), SYLK, dBase III. The wording "values parted by commas". The File menu has `Versions...` and `Document Title...` as lines of their own, where Write has a submenu `Document >` with Title, Versions, Save as Template.
**Expected:** The check box below the list; the same File menu in both programs.
**Suggestion:** Move the check box to the end; make the two File menus alike.
**Confidence:** high
**Also raised by the owner:** OWN-17 (section 5).
**Done (Phase 2A):** Calc exports through the dialog that all programs share, with "Hidden rows, too" beside the list and only for CSV and TSV (t_tui_std test_export, t_calc_123); the File menus are a matter of the menus.
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

## Notes

### UX-076 · Notes · win · high
**Tried:** Write two notes.
**Saw:** A list on the left, the text on the right, last line ``Type to find  Enter Edit  Ctrl+N New  Del Delete  Alt+` Tags``. Ctrl+N asks for a title and I type. No file names, no saving: the help says "NOTES ARE SAVED WHEN YOU LEAVE THEM".
**Expected:** This.
**Keep:** No file names and no Save.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-077 · Notes · complaint · medium
**Tried:** Link one note to another.
**Saw:** The Note menu has Follow Link, Linked From, Copy Link, but nothing that makes a link. F1, two pages down, "See also Links", there: "Write the title of another note with two [ before it and two ] after it." Five steps; the way back (Ctrl+F4) was easy.
**Expected:** A command "Link to Note..." that lists the notes, or the hint where I type.
**Suggestion:** Add Note > Insert Link... (a list of titles), and mention `[[Title]]` on the first screen of the Notes help.
**Confidence:** high
**Done (Phase 2A):** Note > Insert Link... lists the titles and narrows as you type; a selection becomes a link itself (t_notes test_insert_link, golden notes_link_vt100), its key in a note is Ctrl+K, and the first screen of the Notes help explains both ways to a link.
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-078 · Notes · win · high
**Tried:** Follow a link to a note that does not exist yet (Alt+O on `[[Seed list]]`).
**Saw:** `There is no note "Seed list". Make it?` Yes: I am in the new note. Below its text: `Linked from: Garden plan`. Alt+$ lists the notes that link here.
**Expected:** An error.
**Keep:** Making the note from the link, and the "Linked from" line.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-079 · Notes · observation · low
**Tried:** See the link in the text.
**Saw:** `Link: [[Seed list]] here` in one colour, the same as the text around it (xterm, default theme).
**Expected:** Links stand out, as in help.
**Suggestion:** Show `[[...]]` in the colour of help links.
**Confidence:** medium (colour as reported by the terminal model; needs a human)
**Done (Phase 2A):** Links in the text look like those of the help: its colours, underlined on monochrome (t_notes test_link_marks, golden notes_list_vt100).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-080 · Notes · complaint · medium
**Tried:** Find a note by a word in it: type `tul` in the list (both notes contain "tulips").
**Saw:** `Find: tul_` and `No such note`, while the right half still shows the note "Garden plan" with the word in it. The help says the list looks in titles and tags only. Find in Files (Alt+\) found both.
**Expected:** "Type to find" finds what is in the notes.
**Suggestion:** Look in the text too, titles first; or say "Type to find a title" and offer Alt+\ in the "No such note" line.
**Confidence:** high
**Done (Phase 2A):** Notes whose text has the words follow those found by title or tag, in idle time; if there is none Enter goes to Find in Files (t_notes test_texts and test_none, golden notes_none_vt100).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-081 · Notes · observation · low
**Tried:** Read the File menu of Notes.
**Saw:** `New Note...` without a key, although Ctrl+N works and the last line says so. `Save  Ctrl+W` in a program that saves by itself.
**Expected:** The key beside the command.
**Suggestion:** Show Ctrl+N in the menu.
**Confidence:** high
**Done (Phase 2A):** New Note shows its key (Ctrl+N) in the File menu, Save is "Save Now", and every menu shows the key of each command that has one (`t_notes`, `t_keys`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-082 · Notes · win · medium
**Tried:** F11 (Journal Page).
**Saw:** A notebook `days2026` with a page `2026-12-30` made from a template: "Today", "To Do", `[ ]`. Shift+F9 ticked the item: `[x] water plants`.
**Expected:** Nothing; a pleasant find.
**Keep:** The day's page on one key.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

## Cards

### UX-083 · Cards · win · high
**Tried:** Enter three contacts.
**Saw:** Last line `Enter Edit  Ins New  Del Delete  Ctrl+F Find  F4 Category        0 of 0  saved`. Ins opens one form with all fields; the list shows `Berg, Anna       Acme Ltd         555 1234` and the right half the filled fields only.
**Expected:** This.
**Keep:** The last line; showing only the fields that have something in them.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-084 · Cards · observation · low
**Tried:** Enter a birthday as `12 March 1980`.
**Saw:** `Birthday: enter a date such as 2026-12-29, 12-29, today or +7.` The message names the field and gives examples, and the cursor is back in the field afterwards. But "today or +7" reads oddly for a birthday, and a written-out date is not taken. The field is short: the text scrolled (`ch 19801980-03-12`).
**Expected:** `12 March 1980` or `12.3.1980` understood; examples that fit a birthday.
**Suggestion:** Take a few more date forms; for birthdays give `1980-03-12` as the example.
**Confidence:** high
**Also raised by the owner:** OWN-24 (section 5).
**Done (Phase 2A):** One reader for all date fields takes the written and the numeric forms, and an error gives an example that suits the field (t_tui_date, t_recfile, t_recform).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-085 · Cards · observation · low
**Tried:** Empty a field of the form with Ctrl+U to type it anew.
**Saw:** Nothing; my new text was added to the old (`12 March 19801980-03-12`). In the Find line of Notes, Ctrl+U clears (its help says so). Some fields elsewhere replace their content when I start typing (times in Cal, the path in Go to Directory).
**Expected:** One rule for all fields.
**Suggestion:** Select the content of every dialog field when it gets the focus, so typing replaces it.
**Confidence:** high
**Done (Phase 2A):** What is in a field is selected whenever it gets the focus, also after an error message, and typing takes its place (t_tui_dlg, t_recform, t_calc_ui). Ctrl+U no longer clears the Find line of Notes: Ctrl+A shows all notes, as in Cards and Plan (t_notes: test_filter).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-086 · Cards · win · medium
**Tried:** Delete a contact.
**Saw:** No question; the last line says who was deleted and that Ctrl+Z takes it back (with the tildes of UX-010). Ctrl+Z brought her back.
**Expected:** A question; this is better.
**Keep:** Undo in place of "Are you sure?".
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-087 · Cards · complaint · medium
**Tried:** Find a contact (Ctrl+F), then get the whole list back.
**Saw:** `Find: 555` filters the list as I type and looks in all fields: good. Then Esc armed the Alt prefix, Enter left the `Find: 555` line standing with the list still filtered (`2 of 3`), and only deleting the text letter by letter brought `All contacts` back. The last line gives no hint.
**Expected:** Esc ends the search.
**Suggestion:** Esc (or an empty Enter) clears the filter; say so on the last line while a filter is on.
**Confidence:** high
**Done (Phase 2A):** While not all contacts are shown the line above the list names the key that shows all, and Enter on an empty Find line does so too (t_cards, cd_find_vt100). Esc clears the filter in Cards, Notes and Plan, and the last line says so while one is on (`t_cards`, `t_notes`, `t_plan_ui`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

## Cal

### UX-088 · Cal · win · high
**Tried:** An appointment every Wednesday evening.
**Saw:** Ins opens "New Event": title, place, start and end (typing a time replaces the one shown), `Repeats: never v` with every day, Monday to Friday, every week, every 2 weeks, every month, every year. After OK the month shows `*19:00 Cho` on each Wednesday; `a` (Agenda) lists `Wed 01-06 19:00-20:30 * Choir practice, Church hall` for the weeks to come.
**Expected:** This.
**Keep:** The short list of repeats; the agenda.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-089 · Cal · win · high
**Tried:** Delete one date of the repeating event.
**Saw:** `Delete a Repeating Event`: `Only Wednesday, 2027-01-06`, `All its dates`, `This one and all later dates`.
**Expected:** This.
**Keep:** The three choices in these words.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-090 · Cal · observation · low
**Tried:** Read the smaller signs of Cal.
**Saw:** The last entry of the Repeats list is `as below`, with nothing below it in the dialog (there is a `< Change... >` button beside it). Events carry a `*` before the time or the title (`*19:00 Cho`, `* Choir practice`), tasks a `t`; `Calendar:  * cal`. In the month at 80 columns an event has ten characters: `*19:00 Cho`.
**Expected:** "other..." for the last entry; a legend for `*` and `t`.
**Suggestion:** Rename `as below` to `other...` and open the Change dialog from it; drop the minutes `:00` in the month to gain room.
**Confidence:** medium (I did not open Change...)
**Also raised by the owner:** OWN-18 (section 5).
**Done (Phase 2A):** The last entry of Repeats is "other..." and opens the Change dialog; full hours have no ":00" in the month (t_cal, cal_month_vt100).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-091 · Cal · observation · medium
**Tried:** Type a sentence while the calendar had the focus (I thought I was in Write).
**Saw:** No text anywhere; the view changed several times and the calendar ended in the agenda, another time on 2027-02-10: `d w m a t g n p j f` are all commands, and each letter of my sentence did something.
**Expected:** Hard to say; but nothing told me what had happened or how to get back to today (`t`, as the View menu shows).
**Suggestion:** Show `t Today` on the last line beside `d w m a View`.
**Confidence:** high
**Done (Phase 2A):** The last line of Cal shows `t Today` and the keys of the views (`t_cal`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-092 · Cal · win · medium
**Tried:** See how Cal and Plan meet.
**Saw:** In the month, the days on which tasks are due show `t Pay rent`, `t Buy seed`.
**Expected:** Nothing.
**Keep:** Tasks in the calendar.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

## Plan

### UX-093 · Plan · win · high
**Tried:** A to-do list with deadlines.
**Saw:** Ins asks for one line and prints its grammar below it: `In the same line: /friday /12-31 /+3 (due), @List, #tag, !high, !low`. `Pay rent /friday !high @Home` became a task with list Home, a `!`, due `01-01`; the right half says `Due  2027-01-01 (in 2 days)`. Keys 1 to 4 switch List, Outline, Board, Chart, named at the top right; the Board has To do, Doing, Waiting, Done; the Chart is a time line.
**Expected:** A form with six fields; the one line is quicker.
**Keep:** The grammar printed where it is needed; "(in 2 days)".
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-094 · Plan · observation · low
**Tried:** Use a word the task line does not know: `Call Anna /someday`.
**Saw:** A task with the title `Call Anna /someday`, no date, no message. (The help says a word "that means nothing of this kind stays in the title".)
**Expected:** A word that it was not understood.
**Suggestion:** After adding, say `No date: /someday is not a day` on the last line.
**Confidence:** high
**Done (Phase 2A):** Plan says "No date: /someday is not a day" after the task is added (t_plan, t_plan_ui).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-095 · Plan · observation · low
**Tried:** Mark a task done with Space.
**Saw:** It left the list at once ("Open tasks"), the count went from 3 to 2, nothing was said. It is in the Done column of the Board.
**Expected:** A line like Cards gives: "Done: Call Anna. Ctrl+Z takes it back", or the task staying, ticked, until I leave.
**Suggestion:** Say it on the last line.
**Confidence:** medium (I did not try Ctrl+Z here)
**Done (Phase 2A):** Plan says "Done: <title>" and the key for Undo (t_plan_ui).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

## Show

### UX-096 · Show · win · high
**Tried:** A short deck, and presenting it.
**Saw:** Show opens as an outline with `# ` and the cursor after it: the title of the first slide. Alt+I (Slides > New) starts the next; Enter after its title gives `  * ` for points. View > Slide shows the slide with the title in big block letters; Alt+S presents on the whole screen, Space brings one point after the other, Esc ends.
**Expected:** Much more effort.
**Keep:** The outline as the way to write slides.
**Confidence:** high; whether the big letters read well needs a human
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-097 · Show · observation · medium
**Tried:** Read the outline of the sample deck.
**Saw:** Between the titles and points: `@object chart kind=bar labels="Jun;Jul;Aug;Sep" names="Kilograms"`, `v1=35;80;110;78`, `@object table file=budget.gc range=A3:F10`, and `Note: ...`.
**Expected:** A line I can read, such as `[Chart: Kilograms, Jun to Sep]`, with Enter opening its dialog.
**Suggestion:** Show objects as one readable line in the outline and keep the source for a "source" view.
**Confidence:** high for what is shown; I did not try Slides > Chart... to see what it writes
**Also raised by the owner:** OWN-11 (section 5).
**Done (Phase 2A):** The outline shows a chart or linked table as one readable line, Enter opens its dialog, and Object Source in the View menu shows the words (t_show_chart test_lines, golden show_objects_vt100).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-098 · Show · observation · medium
**Tried:** Go through the sample deck in a presentation with PgDn.
**Saw:** Each slide appeared with its title only. Slides 4 and 5 (the chart and the table) looked empty; with Space the chart appeared. PgDn goes to the next slide without showing what the current one still holds.
**Expected:** PgDn shows whole slides, Space the steps; or PgDn the same as Space.
**Suggestion:** Let PgDn show the next slide complete.
**Confidence:** medium (seen on two slides; the intent needs the owner)
**Done (Phase 2A):** PgDn and PgUp show whole slides, Space and Enter go through the steps (t_show_tty test_whole).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-099 · Show · observation · low
**Tried:** Leave a running presentation without knowing how.
**Saw:** Nothing on the screen but the slide and `2/2`. Esc ended it. A file `presenting` (empty) stayed in the settings directory afterwards.
**Expected:** Fine for the audience; a first-time presenter may want one hint at the start.
**Suggestion:** Show `Space next  Esc end` for two seconds when a presentation starts.
**Confidence:** medium
**Done (Phase 2A):** The keys are shown for two seconds at the start, once in linear mode, and the file `presenting` is removed at the end or by the next session (t_show_tty, t_lin_show, golden show_keys_vt100).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

## Term

### UX-100 · Term · observation · low
**Tried:** Find out what Term is.
**Saw:** A dialog "Connections": `Serial line  /dev/tty01  9600 8N1`, `Modem  /dev/tty02  9600 8N1`, `This machine`, with Connect, New, Change, Delete. "This machine" gave a shell.
**Expected:** On a PC of today, a shell at once; the serial lines are for another kind of machine.
**Suggestion:** Put "This machine" first where there is one, and hide lines that do not exist on this computer.
**Confidence:** medium (I did not try the serial entries)
**Also raised by the owner:** OWN-19 (section 5).
**Done (Phase 2A):** "This machine" is first, lines that are not there are hidden and counted (`t_term`, `test_hidden`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-101 · Term · win · medium
**Tried:** Work in the shell and come back.
**Saw:** Last line `F10 Menu  Other keys are sent` and `Connected` at the right: Alt+G went to the shell, as announced, and F10 gave the menu. After `exit`: `The other side has ended the connection.` and `Ended`.
**Expected:** This.
**Keep:** The five words "Other keys are sent".
**Confidence:** high
**Also raised by the owner:** OWN-19 (section 5).
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

## Files

### UX-102 · Files · win · high
**Tried:** Look around, copy the samples to my directory.
**Saw:** Two directories side by side, last line `F3 View  F5 Copy  F6 Move  F7 Dir  F8 Delete  F9 Tree`. Ctrl+G asks for a directory and typing replaces the one shown. Space tags and moves down. The line below the list shows the title of the highlighted document (`The Garden in Its First Year` for `report.gw`). F5: `Copy 3 files to:` the other side; afterwards `Files copied: 2, to /home/...`. Enter on a document opens it in its program.
**Expected:** This.
**Keep:** The document's title under the list.
**Confidence:** high
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-103 · Files · complaint · medium
**Tried:** Copy a directory (the sample `notes`) together with two files.
**Saw:** `notes is a directory. Only files can be copied.` with OK and Cancel; OK copied the two files.
**Expected:** The directory copied with what is in it.
**Suggestion:** Copy directories; until then say what to do ("Enter it and copy its files").
**Confidence:** high
**Done (Phase 2A):** Directories are copied and moved with all that is in them; Esc stops it and GUS says what was copied; not into themselves, and a path that would be too long is told before anything is copied (`t_desk_files`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-104 · Files · observation · low
**Tried:** Copy the sample `budget.gc` over my own `budget.gc`, which was open in Calc.
**Saw:** `Cannot copy budget.gc: chris on anzu has it open to change it, since 2026-12-30 23:27.` It does not say that this is about the file on the other side, nor what to do.
**Expected:** "...is open in Calc. Close it there first."
**Suggestion:** When the one who has it open is this very session, say "it is open in a window of this GUS".
**Confidence:** high
**Done (Phase 2A):** It says "it is open in a window of this GUS" and offers to go there (`t_desk_files`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-105 · Files · defect · medium
**Tried:** Open `letter.pdf` (through File > Open on the Desk).
**Saw:** A viewer: `Binary file, 1708 bytes, 2026-12-30`, a hexadecimal dump with a text column. In that column the bytes above 127 are sent to the terminal as they are: on a UTF-8 terminal `%PDF-1.4.%����.1`, and where two such bytes happen to form a character the line becomes one column shorter. After the next window was opened over it, two of its lines were a column short at the right (`Yours, Chris … ▒` with the scroll bar in column 79, `┐▒`) until Ctrl+L. The misplaced lines were seen once and traced in the recorded output to these bytes; the `�` signs were seen every time.
**Expected:** A dot for every byte that is not plain ASCII, as for control characters.
**Suggestion:** In the text column print `.` for bytes above 126 unless the terminal is known to be 8-bit.
**Confidence:** medium; depends on the terminal, needs a human to confirm
**Done (Phase 2A):** The text column of the hexadecimal view has a dot for every byte that is not printable ASCII, and the text view shows characters as the terminal has them (`t_desk_tty`, golden screen desk_hex_vt100).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-106 · Files · observation · low
**Tried:** Open a file that is not there, and see what Recent does with a viewed file.
**Saw:** `Cannot open nosuch.gw: it was not found.`: clear. The viewed `letter.pdf` then stood first under Recent documents, where Enter opens the hexadecimal view again.
**Expected:** Only documents GUS can edit under Recent documents.
**Suggestion:** Leave files that were only viewed out of the list.
**Confidence:** high
**Done (Phase 2A):** Files that were only viewed do not come into Recent documents, and those of before are left out (`t_desk_home`: test_viewed).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

## Accessories

### UX-107 · Accessories · win · medium
**Tried:** The calculator (Alt+F7) from within Write.
**Saw:** `12*(3+4) = 84`, then `ans/0 = #DIV/0!`, a tape of what I did, and buttons =, Insert, Copy, Close.
**Expected:** This.
**Keep:** The tape, and Insert.
**Confidence:** high (Insert not tried)
- [ ] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-108 · Accessories · defect · low
**Tried:** Read the hint in the calculator.
**Saw:** `Like in Calc, ANS is the last result: 12*(3+4), AN│`: cut by the border of the dialog.
**Expected:** The whole sentence.
**Suggestion:** Shorten the text or widen the dialog.
**Confidence:** high (seen each time the dialog was open)
**Done (Phase 2A):** the hint is shorter and fits the box (`t_acc`, `first_result`).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

### UX-109 · Accessories · defect · medium
**Tried:** Insert an accented letter from Characters (Alt+F8), second page "Accents and Symbols".
**Saw:** Six rows of `�` on a UTF-8 terminal; the line below names the one under the cursor (`240 (hexadecimal F0), eth`). The page is changed with Ctrl+PgUp and Ctrl+PgDn according to the help; in the dialog nothing says so (I got there with Shift+Tab and Right).
**Expected:** The letters.
**Suggestion:** Same as UX-009; and show `Ctrl+PgDn next page` in the dialog.
**Confidence:** high in the driver's UTF-8 terminal; needs a human to confirm
**Done (Phase 2A):** The table shows each character as the terminal has it, or a marked look-alike, with the 27 that were missing and the name and the two signs for Compose below; a line names the key for the other page (`t_acc`, test_characters and test_more_characters).
- [x] Accept  - [ ] Reject  - [ ] Already known
**Owner's notes:**

---

## 5. The owner's own observations

Taken over on 2026-12-31 from the owner's file of loose notes ("noted where seen, not necessarily the only place"), one item for each note, in the owner's words as far as possible. Where a note meets something the scripted review found, both are named, and the review's item points back here. These were not covered by the scripted review at all: everything about the mouse, legibility of colours, and speed as felt.

The boxes here are for the decision what to do, since the owner raised the items himself.

### OWN-01 · General · mouse · complaint · medium
**What:** Clicking a menu name that is already open should close it.
**Owner saw:** On xterm, clicking a menu name opens the menu, which is good. Clicking the same name again does not close it, as it does by convention.
**Expected:** A second click on the open menu's name closes it.
**Related:** none in the review
**Done (Phase 2A):** A click on the name of the open menu closes it (t_tui_menu: test_xterm).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-02 · Write · mouse · defect · medium
**What:** Submenus blink closed and open again.
**Owner saw:** In Write, with the mouse, submenus close for a moment and open again.
**Expected:** A submenu stays open while the pointer or the click is on it.
**Note:** Not seen by the scripted review, which sent no mouse events. To be reproduced on xterm and Konsole.
**Related:** none in the review
**Done (Phase 2A):** Reproduced with the mouse reports of an xterm: a press on the line of an open submenu closed it and letting go opened it again; now it stays open (t_tui_menu: test_xterm).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-03 · Desk · mouse · complaint · medium
**What:** One click on a document type in New does not start it.
**Owner saw:** When making a new document, clicking on the document type does not start it; it takes a double click or Enter.
**Expected:** One click chooses and starts, or the dialog makes plain that a click only selects.
**Related:** UX-022
**Done (Phase 2A):** One click starts a document type; everywhere a click selects and a double click opens, and only in lists there for nothing but choosing does one click choose (t_tui_std: test_prompt; t_desk_home, t_desk_files, t_find_desk, t_notes, t_wr_struc, t_show).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-04 · Desk · complaint · medium
**What:** Down in Settings opens the settings menu instead of moving to the next item.
**Owner saw:** The Desk has unconventional keyboard controls. Pressing Down in Settings opens the settings menu instead of moving to the next item.
**Expected:** Arrows move between items; Enter goes into an item, as is convention.
**Related:** UX-016, UX-036, UX-037
**Done (Phase 2A):** In every dialog the arrows go past a drop-down to the next item, and Space or Alt+Down opens it; Enter means OK there, too (t_tui_dlg: test_lists; t_desk_home: test_settings).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-05 · withdrawn
The owner's unfinished sentence was going to ask for hotkeys in the dialog for a new document. That is OWN-13; nothing separate to track here.

### OWN-06 · General · complaint · medium
**What:** Esc in a tree of menus goes back one level at a time; it should close all of it.
**Owner saw:** "ESC backs out of submenus one at a time instead of backing out of the whole menu tree."
**Expected:** Decided by the owner on 2026-12-31: this is a complaint. By tradition Left closes one level and Esc closes the whole menu.
**Note:** The reviewer found Esc inconsistent in general (UX-007); this rule is one part of settling it.
**Related:** UX-007, UX-004
**Done (Phase 2A):** Left closes one level and Esc the whole menu, and the next key goes to the document (t_tui_menu: test_keys, test_vt_keys).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-07 · Write · complaint · medium
**What:** The end of a selection cannot be seen: the cursor's letter does not blink.
**Owner saw:** On xterm, the current letter of a highlighted block does not blink, so it is unclear where the selection ends. This may be the terminal; ANSI and VT100 have a blink attribute.
**Expected:** The cursor's place stands out inside or at the end of a selection on every terminal.
**Note:** The reviewer noted the same uncertainty about where a selection ends (UX-067, and UX-071 for Calc).
**Related:** UX-067, UX-071
**Done (Phase 2A):** The cell of the cursor in a selection has a look of its own on every terminal, in Write and in Calc (`t_wr`: test_fields; golden `calc_sheet`).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-08 · Write · observation · medium
**What:** Bold, italic and the like seem to have no effect on xterm.
**Owner saw:** Bold, italic and so on seemed to have no effect in the owner's xterm session. Perhaps not a defect: the palette there was non-standard, and with a better palette some of it shows. Bold certainly exists on VT100 and ANSI terminals.
**Expected:** Bold shows as bold where the terminal has it; other styles are told apart without depending on a palette (see OWN-14).
**Note:** To be checked: whether GUS sends the bold attribute on xterm or only a colour.
**Related:** UX-057
- [ ] Do now  - [x] Later  - [ ] Drop
**Owner's notes:** Bold is possible, but others aren't, so we need something consistent

### OWN-09 · Write · observation · low
**What:** With several characters selected only the head's position is shown.
**Owner saw:** Selecting several characters shows the character number of the head of the selection only. May be all right, may need tweaking.
**Expected:** Perhaps the length of the selection as well, e.g. "Col 12 (+8)".
**Related:** UX-057, UX-067, UX-006
**Done (Phase 2A):** A selection shows as "Col 12-25", and the same way for lines, paragraphs and pages (`t_wr`: test_fields).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:** Or Col 12-25

### OWN-10 · General · observation · medium
**What:** A new window on a document shows the same content, without saying why.
**Owner saw:** "Making a new window on a document creates a window but it has the same content?"
**Expected:** It is meant as a second view of the same document; that should be plain, e.g. "report.gw:2" in the title and a line in the hint, or the command named "Second View".
**Note:** The reviewer used two windows and counted it a win (UX-019) but also had to work out the title line (UX-003).
**Related:** UX-019, UX-003
**Done (Phase 2A):** The command is New View, a message says "New view of report.gw: a change shows in both", and the titles are numbered `:1` and `:2` (`t_wr`: test_windows; `t_tui_win`: test_caption).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-11 · Write · complaint · low
**What:** The style guide shows spelling errors in its generated table.
**Owner saw:** The style guide is a document and shows spelling errors for the generated table. Not ideal; since it is a document it is hard to say whether exceptions are right.
**Expected:** Generated text (tables of styles, contents, index, fields) is not spell-checked.
**Note:** Object lines in Show were excepted from spelling in 922b10e for the same reason; this is the same rule applied to generated parts.
**Related:** UX-056, UX-097
**Done (Phase 2A):** Contents, index, fields, formulas, linked tables and the report of the style checker are skipped by the marks and by F7 (t_spellwr test_made).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-12 · General · colour · complaint · medium
**What:** Some colours and menu items are hard to read; OK is white on light grey.
**Owner saw:** On xterm some colours and menu items are hard to read. For example the OK button in many dialogs is white on light grey, nearly impossible to see. Perhaps not a defect (palette).
**Expected:** Every pair of colours in the default theme has clear contrast on the usual xterm, Konsole and VT100 palettes; the default button is told by more than colour.
**Note:** Needs a person: the scripted review could read attributes but not judge legibility. It did try the theme setting (UX-036) and did not try the themes mono and plain.
**Related:** UX-036
**Done (Phase 2A):** every pair of colours of every theme, also of text, cells, charts and slides, is checked against the colours of xterm, Konsole, the Linux console and the PC; what failed has other colours, and the button of Enter is marked `<<  OK  >>` as well as coloured (`t_tui_color`, and test_contrast in `t_tui_dlg`, `t_calc_ui` and `t_show`).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-13 · General · complaint · medium
**What:** Most dialog boxes have no hotkeys.
**Owner saw:** Dialog boxes do not have hotkeys in most cases.
**Expected:** Every field and button of a dialog has a marked letter, and the letter works on every terminal.
**Note:** Related finding of the review: on VT100-type terminals Esc cancels a dialog, so Alt+letter (sent as Esc, letter) cannot work there at all; the dialogs were read in UX-060.
**Owner added on 2026-12-31:** the dialog for a new document is one of them (this was the unfinished note OWN-05).
**Related:** UX-060, UX-007, UX-038
**Done (Phase 2A):** Every field and button of every dialog has a marked letter, and `tools/grc.py` refuses a dialog without (OK and Cancel excepted, which are Alt+O and Alt+C); without Alt it is F10 or PF1 and then the letter (`grc_test.py`, `t_tui_dlg`).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-14 · Write · complaint · medium
**What:** Formatting shown only by colour should be named somewhere.
**Owner saw:** Scrolling through formatted text (which is coloured) should absolutely indicate somewhere what that formatting is, maybe just b, i, su, ss and so on: anything to be clear without memorising the colours.
**Expected:** The status line names the formatting at the cursor in short letters (b i u su ss), and the style.
**Note:** The reviewer found the right half of Write's last line hard to read as it is (UX-057) and hints overwritten by it (UX-006): the fields there need one design.
**Related:** UX-057, UX-006
**Done (Phase 2A):** The last line names the formatting at the cursor in letters (b i u t x su ss) beside the style, and Show Marks shows it in the text itself by tags in the same letters (`t_wr`: test_fields, test_marks; golden `write_marks_vt100`).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:** Pretty essential for mono displays

### OWN-15 · General · complaint · high
**What:** Hotkeys differ between the programs.
**Owner saw:** Hotkeys seem different between the different apps. There should absolutely be one unified, conventional and expected set for common operations.
**Expected:** One table of keys for new, open, save, close, find, copy, cut, paste, undo, print, help and leaving, the same in every program and the conventional ones where the terminal lets them through.
**Note:** The review found the same from several sides: New differs between programs (UX-022), saving differs (UX-023), copying differs between Write and Calc (UX-024), familiar keys do something else (UX-026), and Ctrl+S freezes the terminal (UX-008). These six should be settled together.
**Related:** UX-022, UX-023, UX-024, UX-026, UX-008, UX-039
**Done (Phase 2A):** One key map, `modern`, is the default on every terminal: Ctrl+N, O, S, W, P, F, C, X, V, Z, Y and F1 mean the same in every program, and `tools/keycheck.py` (part of `make test`) holds the maps to the table in docs/phase2a/keys.md; the keys of before are the map `classic` (`t_keys`).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-16 · General · complaint · medium
**What:** Not clear how windows are moved without a mouse.
**Owner saw:** It is not clear how windows are moved without a mouse.
**Expected:** The Window menu offers Move and Size with the keys shown, as is convention.
**Note:** The reviewer arranged two documents on the screen (UX-019) and used the Window menu (UX-020) without finding a move command either.
**Related:** UX-019, UX-020
**Done (Phase 2A):** Move and Size are in every Window menu and work for windows that fill the screen too, which is where they were always grey; the last line names the keys (t_tui_win: test_move_zoomed, golden screen tuimove_vt100).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-17 · Calc · Show · complaint · medium
**What:** Charts cannot be exported as pictures; export gives no guidance on types.
**Owner saw:** It should be possible to export charts as images, and there should be some guidance on that export without having to try and fail with an extension or read the help. Maybe a type field? Unix does not use extensions anyway. Probably good general advice.
**Expected:** Export dialogs have a field of types to choose from, everywhere; charts can be written as a picture (which formats is to be decided: EPS and PostScript exist in the print path).
**Note:** The reviewer looked for PDF in the wrong dialog first (UX-062), read Calc's Export (UX-075) and found saving the first letter harder than it should be (UX-032).
**Related:** UX-075, UX-062, UX-061, UX-032, UX-073
**Done (Phase 2A):** Every export dialog has a list of types with plain names, and the name follows the type and the type the name; a chart of Calc or Show is written as PDF, EPS, BMP or PBM, on Unix also PCX and XBM (t_tui_std test_export, t_prpic, t_chart, t_calc_chart, t_show_chart).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-18 · Cal · defect · low
**What:** The selected day is highlighted on its first digit only.
**Owner saw:** The calendar view highlights the first digit of the date. The whole selected line should be uniform.
**Expected:** The whole cell of the selected day is highlighted.
**Note:** Visible in the release's own picture docs/images/screens/cal-month-colour.png, where "13*" is highlighted unevenly.
**Related:** UX-090
**Done (Phase 2A):** The whole cell of the selected day is highlighted, in colour and mono, and the whole row in the other views in colour (t_cal, cal_month_vt100).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-19 · Term · defect · high
**What:** Term is very slow, above all on Enter.
**Owner saw:** Term is very slow, even native on a very fast host, especially when pressing Enter. Be exceptionally careful with remote features that in any way involve a terminal.
**Expected:** Typing and output in Term are as fast as in the terminal it runs in.
**Note:** The reviewer worked in the shell in Term (UX-101) and, driving it by script, could not feel speed. To be measured before anything else is built on it.
**Related:** UX-101, UX-100
**Done (Phase 2A):** The line wakes the program as soon as something comes, where it waited up to 0.3 s after each key (`t_term`: test_soon).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-20 · Write · defect · medium
**What:** Ctrl+F4 does not close the window on Konsole.
**Owner saw:** Close with Ctrl+F4 does nothing in an open Write window on Konsole.
**Expected:** It closes, or the menu shows a key that this terminal can send.
**Note:** Probably Konsole sends another sequence for Ctrl+F4 than xterm, or keeps it for itself; to be checked with the key shown by the menu there. The reviewer closed windows through the Window menu (UX-020).
**Related:** UX-020, UX-026, UX-039
**Done (Phase 2A):** Close is Ctrl+W, which every terminal sends, and the menu shows it; Ctrl+F4 as Konsole sends it is understood, too (`t_scr_key`, `t_keys`).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-21 · Desk · defect · medium
**What:** History lists "file written; no history" for folders that were only browsed.
**Owner saw:** Desk History shows a huge number of "file written; no history" on folders the owner browsed, perhaps because browsing touches their access time. Browsing files without explicit interaction should not appear there.
**Expected:** The activity view lists what the user or a program did to documents, not directories that changed or were looked at.
**Note:** Cause not established.
**Related:** none in the review
**Done (Phase 2A):** The list has only documents that somebody changed; what was listed, looked at or opened and left alone is not in it (`t_desk_more`: test_browsing).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-22 · Desk · complaint · medium
**What:** Closing the activity page is slow.
**Owner saw:** Closing the activity page is slow, even native on a fast machine.
**Expected:** It closes at once.
**Note:** Cause not established; perhaps the same scan as in OWN-21.
**Related:** none in the review
**Done (Phase 2A):** Closing does not wait until the directories are read, and Esc stops the reading (`t_desk_more`: test_activity_stop).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-23 · Printing · complaint · low
**What:** A PDF names only "GUS" as its generator.
**Owner saw:** The PDF export gives just "GUS" as the generator (said on 2026-12-31, after the notes file).
**Expected:** The version as well, e.g. "GUS 0.2.0-alpha1", in the PDF's Producer or Creator entry; the same in the header comments of PostScript output.
**Related:** UX-061, UX-034
**Done (Phase 2A):** Creator and Producer of a PDF file and %%Creator of PostScript and EPS are "GUS" and its version (t_print, t_prpic).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-24 · Calc · complaint · medium
**What:** A formula that adds to a date shows a day number, not a date.
**Owner saw:** One cell has `=TODAY()` formatted as a date. The next cell is that cell + 1. The result is shown as the day number instead of taking on the format of the cell it refers to.
**Expected:** A cell without a format of its own takes the format of what its formula refers to where that makes sense: date + number shows as a date (and date - date as a number of days), as other spreadsheets do.
**Related:** UX-074, UX-084
**Done (Phase 2A):** A formula cell without a format of its own shows its result in the format that the formula implies (t_calc_kind, t_calc_file).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

### OWN-25 · Calc · suggestion · medium
**What:** A formula helper that pops up while typing.
**Owner saw:** Suggestion: some sort of popup formula helper.
**Expected:** While a formula is typed, a small window offers the functions that match what has been typed, and for the function at the cursor shows its arguments in order with the present one marked, and a line on what it does.
**Related:** UX-068, UX-069
**Done (Phase 2A):** A box under the entry line lists functions, names and sheets while one types, and then the arguments (t_calc_fhelp, calc_functions, calc_arguments).
- [x] Do now  - [ ] Later  - [ ] Drop
**Owner's notes:**

---

## 6. Appendix

### Questions I could not answer from the screen

| Question | What I tried |
|---|---|
| What does the `+` in `INS+` mean (Write, after a save)? | Watched it change from `*` to `+` on Ctrl+W; looked at the Write help page's first screen. |
| How do I type é on a UTF-8 terminal? | Typing it, the Characters accessory, Settings > Terminal type, the help pages "Characters" and "Keys". |
| How do I see the right-hand part of the page in Print Preview at 80 columns? | Left and Right, `w` (Full Width), the View menu of the preview. |
| Where is Mail? | The launcher row, all menus of the Desk, the command line's list of modules. |
| How do I get back an untitled document after a crash? | Started GUS again, opened Write and Calc; nothing was offered. |
| How do I make a sub-item in a list in Write? | Tab at the start of the item. (Raise and Lower Level are in the Format menu; not tried on a list.) |
| How do I move to another notebook and back in Notes after F11? | Saw File > Notebook... but did not go through it. |
| Does any key map make Ctrl+S save? | Saw `cua` in Settings > Key map; not tried. |
| What is the `*` before an event, and `* cal`? | Compared events and tasks in the month and the agenda; no legend found. |
| What are "My Commands", "Run Command", "Filter Through", "Search Index", "History Settings"? | Read their one-line explanations; did not open them. |
| How do I leave a search in Cards other than by deleting the text? | Esc, Esc Esc, Enter. |
| Is there a key that goes straight to a program from anywhere (as Alt+@ does for Notes)? | The Desk's View menu shows keys for Home, File Manager and Notes only. |

### How to repeat this

The driver is one Python script without dependencies. It starts GUS on a pseudo-terminal in the background, keeps a model of the screen (characters, colours, attributes), and takes keys over a socket.

- Script: `/tmp/claude-1000/s/669111639997/scratchpad/ux/ux.py` (this directory may be cleared; a copy is kept in `/home/chris/git/gus/build/ux/driver/ux.py`, with the wrapper `k`, my raw notes `notes.txt` and the logs of all sessions `a.log`, `w.log`, `v.log`, `d.log`: every key sent and every screen that came back).
- Scratch home: `/home/chris/git/gus/build/ux/home`. Delete it for a first launch.

```
cd /home/chris/git/gus/build/ux/driver
python3 ux.py start a                              # xterm, 80x24
python3 ux.py start w --cols 132 --rows 43         # wide
python3 ux.py start v --term vt100                 # VT100 (F1..F4 of the driver are PF1..PF4)
python3 ux.py start d --dos --rows 25              # DOS edition under emu2, C: = build/ux/dos/GUS
./k a Enter "t:Dear Anna," Enter                   # keys, then the screen is printed
./k a -a F10                                       # -a adds colours and attributes, row by row
./k a -d Down                                      # -d prints only the rows that changed
./k a size:40x10                                   # resize the terminal
./k a C-w  A-x  S-Tab  C-F4  A-F10  'A-\'          # Ctrl, Alt, Shift names
python3 ux.py stop a
```

Keys are named `Enter Esc Tab BS Up Down Left Right Home End PgUp PgDn Ins Del F1..F12`, with `C-`, `A-`, `S-` in front; `t:text` types text, `x:1b48` sends bytes, `sleep:2` waits. After `Esc` the driver waits a third of a second before the next key, as a person would. The script uses the Unix binary `build/v2/host/bin/gus` with `GUSLIB=build/v2/gen`; change `TOP` and the paths in `main()` for another build.

# Phase 2A: the interface, after the first review

Phase 2A comes between Phase 2 (the standalone suite, released as 0.2.0-alpha1) and Phase 3 (the server). It adds no program. It puts right what the first two reviews of the interface found: the scripted review of a new user without documentation, and the owner's own notes. Both are in [UX-OBSERVATIONS.md](UX-OBSERVATIONS.md) with the owner's marks; this plan is made from those marks as they stood on 2027-01-01.

The specification does not name this phase. It is the owner's addition, and the specification's own text is not changed by it.

## What went in

| Mark | Items | What happens |
| --- | --- | --- |
| Accept (review) | 71 | In this plan |
| Do now (owner's notes) | 23 | In this plan |
| Later | 1 (OWN-08) | Listed under "Not in this phase", and partly met by package C |
| Reject | 1 (UX-020) | Not done as written; its cause goes into package A |
| Already known | 13 wins | Kept; two carry a note with new work (UX-029, UX-033) |
| Not marked | 30 wins | Kept as they are |

Every accepted item is named in exactly one package below. An item is closed when it has a test that fails without the change, passes on the three targets, and the owner or a second scripted review has seen it.

## Rules the owner has set

These come from the owner's notes and decide several items at once.

1. **The default keys are the modern ones.** Save, bold, italic and the rest are where Office and LibreOffice have them. The keys GUS has now stay as a key map that can be chosen; they are no longer the default (UX-026).
2. **One set of keys in every program** for the common operations, and one wording on the last line in every program (OWN-15, UX-024, UX-025).
3. **Left closes one level of a menu, Esc closes the whole menu** (OWN-06).
4. **Formatting must be readable without colour**, which is essential on monochrome screens (OWN-14). What is shown must be consistent between terminals, since bold exists almost everywhere and the other styles do not (OWN-08).
5. **Characters outside ASCII need a proposal before any code** (UX-009): how they are stored for every platform, DOS above all, and how each terminal shows what it cannot draw.
6. **The VT220 is supported too**, with its function keys (UX-038).

## Work packages

### A. Keys

One table of keys for the whole suite, written first as a document and then carried into the resource files, the menus, the help and the tests.

| Item | Work |
| --- | --- |
| OWN-15, UX-026 | The default key map becomes the modern one: Ctrl+S save, Ctrl+O open, Ctrl+N new, Ctrl+P print, Ctrl+F find, Ctrl+H replace, Ctrl+Z and Ctrl+Y, Ctrl+X, Ctrl+C, Ctrl+V, Ctrl+A, Ctrl+B, Ctrl+I, Ctrl+U. The present map is kept under a name of its own |
| UX-008 | Flow control is switched off on terminals that do not need it, so Ctrl+S reaches GUS. Where it must stay on, GUS says so; see "Questions" below for the real VT100 |
| UX-022 | "New" makes a new item in Notes, Cards, Cal and Plan with the same key, and Ins does the same. "New file" moves to the File menu |
| UX-025 | F11 has one meaning everywhere; the chart command in Calc gets another key |
| UX-081 | Menus show the key of every command that has one |
| OWN-13 | Every field and button of every dialog has a marked letter, the dialog for a new document included. `grc` refuses a dialog without them |
| OWN-20 | Close works on Konsole: find what it sends for Ctrl+F4, and give Close a second key that every terminal can send |
| UX-038, UX-039 | VT220 function keys are used where the terminal has them. A note, shown once and in the Keys help, says that a VT100 uses Esc and a digit for the function keys |
| UX-040 | Calc treats a lone Esc as the other programs do; Esc and a letter work with a pause between them |

UX-020 was rejected as written. The owner's reason, that it is a matter of hotkeys, is met here: the letters in the Window menu are checked with the rest.

### B. Esc, menus and the mouse

| Item | Work |
| --- | --- |
| OWN-06, UX-004 | F10 drops the first menu. Left closes one level, Esc closes the whole menu |
| UX-007, UX-047, UX-067, UX-087 | On terminals that have Alt, a lone Esc is not a prefix: it drops a selection, clears a Find line or a filter, and closes help. The prefix stays for terminals without Alt |
| OWN-04, UX-016, UX-017 | In Settings and on the Desk the arrows move between items and Enter goes in. Shift+Tab goes back. A letter moves to the entry that begins with it |
| OWN-01 | A click on the name of an open menu closes it |
| OWN-02 | Submenus in Write do not close and open again under the mouse |
| OWN-03 | One click on a document type in the New dialog starts it |
| OWN-16 | The Window menu has Move and Size, worked with the arrows |
| UX-035 | A ticked menu line carries a diamond or a ball in a column of its own, not an `x` |
| UX-073 | The chart window says how to go back to the sheet |

### C. The last line

One design for the last line of every program: what stands where, what gives way when a hint is shown, and the same words for the same thing.

| Item | Work |
| --- | --- |
| UX-006 | A hint or a message has the whole line while it is shown |
| UX-057, OWN-14 | Write names the style in words and shows the formatting at the cursor in letters (b, i, u, su, ss). `*` and `+` are explained or replaced by a word |
| OWN-09, UX-071 | A selection shows both ends: "Col 12-25" in Write, the range and its size in Calc |
| OWN-07 | The end of a selection can be seen on every terminal: the cursor's cell is drawn differently from the rest of the block |
| UX-024, UX-095, UX-094, UX-059 | The same short confirmations everywhere: Copied, Done, "No date: /someday is not a day", "Only one found" |
| UX-010 | Key names in these messages are drawn as keys, without tildes, and the word is "Undo", not "takes it back" |
| UX-002 | The Desk's last line describes the entry under the highlight |
| UX-091, UX-099 | Cal shows `t Today` beside the view keys. A presentation shows its keys for two seconds when it starts |
| UX-003, OWN-10 | The title line is plain: the zoom mark is explained or dropped where there is no mouse, and a second window on a document is named as a second view of it |
| UX-066 | A title is cut only when there is no room, and the cut is marked |
| UX-028 | The command palette gives the key column its room and drops the internal names |
| UX-043 | Check on DOS whether the position fields lag behind typing; the owner did not see it |

### D. Characters

Nothing is built here until the owner has accepted the proposal.

| Item | Work |
| --- | --- |
| UX-009 | **Proposal first.** It must answer: (a) how text is stored so that one file reads the same on NetBSD, DOS and any later system; (b) how each kind of screen shows it: strict ASCII on a VT100, the DEC sets on a VT220, code page 437 on a PC, UTF-8 on a modern terminal; (c) what the user sees for a character the screen cannot draw, with named ASCII tags in the manner of TeX as one candidate; (d) how such characters are typed; (e) the cost in memory and time on both targets |
| UX-109 | The Characters accessory shows only what this screen can draw, by the same rule, and names its page keys |
| UX-105 | The viewer for binary files prints a dot for bytes the terminal cannot take |

### E. Saving and files

| Item | Work |
| --- | --- |
| UX-012 | A document that was never saved is recovered like a named one: its journal is kept in the settings directory and offered at the next start |
| UX-023 | Cards, Cal and Plan save after each change, as Notes does |
| UX-032 | Save As starts in the documents directory when GUS was started without a file |
| UX-041 | On DOS, use long file names where the system has them. Shorten and ask only where it does not |
| UX-042 | Paths on DOS are shown with backslashes |
| UX-103 | The File Manager copies directories |
| UX-104 | "It is open in a window of this GUS" when the holder of a lock is this session |
| UX-106 | A file that was only viewed does not enter Recent documents |
| OWN-21 | The activity view lists what was done to documents, not directories that were looked at |
| OWN-22 | The activity view closes at once; find what it is doing |
| OWN-17, UX-075, UX-062 | Export dialogs have a list of types to choose from, so that no one has to guess an extension. Charts can be written as a picture. The Print dialog points to Export for PDF. Calc's Export dialog is put in order |
| OWN-23 | PDF and PostScript name "GUS" with its version as the generator |

### F. Help

| Item | Work |
| --- | --- |
| UX-045 | The last line of the help window gives its keys |
| UX-046 | Contents lists the nine programs and the File Manager |
| UX-048, UX-108 | No help line or hint is cut by a border; the build checks the width of help text |
| UX-049 | F1 on a menu line or in a dialog opens the page of that command |
| UX-050 | The index tells entries of the same name apart and can be searched by typing |
| UX-034 | "About GUS" in the Help menu, with the version |

### G. The Desk and Settings

| Item | Work |
| --- | --- |
| UX-015 | Recent documents cuts paths on the left and writes the home directory as `~` |
| UX-018 | The section is named "Due soon" and shows the next tasks with their dates. Mail is hidden until there is mail. Whether the Desk's sections can be chosen by the user is a question below |
| UX-021 | Home and File Manager are in the same menu in every program |
| UX-037 | Settings shows the FPU line only where it means something and writes names in full |
| UX-100 | Term lists "This machine" first and hides lines this computer does not have |
| OWN-12 | Every pair of colours in the default theme is checked for contrast on the usual palettes of xterm and Konsole, the OK button first. The default button is marked by more than colour |

### H. The programs

| Item | Program | Work |
| --- | --- | --- |
| UX-053 | Write | Decide what Enter does in a table cell, and say it in the hint |
| UX-055 | Write | Tab and Shift+Tab at the start of a list item change its level |
| UX-056 | Write | Keep the spelling dialog and the word count as they are |
| UX-060 | Write | The options for suggested changes are hidden when a document has none |
| UX-063 | Write | Print Preview scrolls sideways and marks a cut edge |
| OWN-11 | Write | Generated text (the table of styles, contents, index, fields) is not spell-checked |
| UX-069 | Calc | After the message about a parenthesis the cursor is at the end of the entry |
| OWN-24 | Calc | A cell without a format of its own takes the format its formula implies: a date plus a number is a date |
| OWN-25 | Calc | A helper while a formula is typed: matching function names, then the arguments in order with the present one marked |
| UX-077, UX-079 | Notes | Note > Insert Link, with a list of titles. Links are drawn as links |
| UX-080 | Notes | The list's Find looks in the text as well, titles first |
| UX-084, UX-085 | Cards and all dialogs | More forms of a date are taken. A field's content is selected when it gets the focus, so typing replaces it |
| UX-090, OWN-18 | Cal | "as below" becomes "other..." and opens the dialog. The whole cell of the selected day is highlighted |
| UX-097, UX-098 | Show | Objects are one readable line in the outline. PgDn shows the next slide complete |
| OWN-19 | Term | Measure typing and Enter in Term on the host and on the CMMC-68, find the cause, and set a budget for it. This comes before any remote feature is built on Term |
| OWN-19, budget | Term | With a shell of the same host in it (`tools/rig/termspeed.py BUILDDIR --check`, medians): the echo of a letter within 20 ms, Enter to the next prompt within 30 ms, 2,000 lines of output within 1 s, the menu within 150 ms while text pours in, at most 60 bytes to the outer terminal for a line of 27 characters that scrolls the window. What pours in is painted at most every 150 ms. Not yet measured on the CMMC-68 |

### I. Two notes on items already known

| Item | Work |
| --- | --- |
| UX-029 | Any operation that can take more than two seconds shows its progress: go through search, save, open, print, export, pack and index, and give each a bar or a count |
| UX-033 | Usage statistics are collected by default, and the check box reads "Store statistics (local only)". Measure the cost on the CMMC-68 first; if it is felt, report before changing the default |

## Order

1. **The documents that decide many items**: the key table (A), the design of the last line (C), and the proposal for characters (D). These go to the owner before the code that depends on them.
2. **Faults that lose work or stop it**: UX-012, UX-008, UX-040, OWN-19, OWN-21, OWN-22, OWN-20, OWN-02.
3. **Packages A, B and C**, since nearly every screen changes with them, and the tests and the pictures must follow once, not three times.
4. **Packages E to I**, which are independent of one another and can be built side by side.
5. **Package D**, when the proposal is accepted.
6. **A second scripted review** by a fresh agent without documentation, this time with the mouse, and the owner's own pass. Then the release.

## Limits that bear on this phase

- **DOS has 4,430 bytes of resident memory free.** The key table, the last line and the dialogs are resident code. Each package reports its resident size, and what does not fit goes into overlays or is left out of the DOS edition and listed.
- **The keystroke budget stands** (200,000 cycles on the CMMC-68). A richer last line is drawn on every key; it is measured with the G1 bench before it is accepted.
- **The gates must follow.** G1, G2 and the smoke tests type the present keys and read the present last line. They are changed with packages A to C, and must pass on the three targets when the phase ends.
- **The pictures and the testers' documents** are made again at the end.

## Decided by the owner (2027-01-01)

The six questions of the first draft of this plan were answered; the owner agreed with each proposal.

1. **Ctrl+I, Ctrl+H and Ctrl+M on terminals.** A plain terminal sends the same byte for Ctrl+I and Tab, for Ctrl+H and Backspace (on many), and for Ctrl+M and Enter. GUS asks the terminal to tell them apart where it can (DOS always can; xterm and its relatives can when asked). Elsewhere, and on a VT100 or VT220 always, italic and replace keep a second key that the menu shows.
2. **Ctrl+S on a real VT100.** Flow control stays on only for terminal types that need it. There GUS shows the second key for Save and says once why. A request goes to the NetBSD session for a way to learn that output was stopped from the terminal, so that GUS can say "Output stopped: press Ctrl+Q" on the last line.
3. **Ctrl+W closes the window** in the modern map, as Ctrl+F4 does.
4. **A Desk the user can arrange** is a later item, not in this phase.
5. **Chart pictures.** EPS and PDF from the print path, and a bitmap from the simplest rasteriser that can be had or written. Unix may offer more formats than DOS.
6. **The release of this phase is 0.2.0-alpha2.**

## Not in this phase

- **OWN-08** (Later): bold, italic and the like drawn on the screen in a way that is the same on every terminal. Package C gives the letters on the last line, which is the part that monochrome screens need; the drawing itself waits.
- **UX-020** (Reject): no change to the Window menu's letter for Close beyond the check in package A.
- Anything of Phase 3.

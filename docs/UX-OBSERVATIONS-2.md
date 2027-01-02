# UX observations, second review

Second review of GUS by a first-time user without documentation. One file, for the owner and the testers. Every numbered entry has boxes to tick and a line for the owner's note.

## 1. What was reviewed, and how

**Version.** `GUS 0.2.0-alpha2-dev`, as the Desk and `gus --help` give it. PC edition built from the working tree on 2027-01-01 into `build/ux2` (`make B=build/ux2 build/ux2/host/gus`, later also the dictionary, thesaurus, phrase and template files, which the single target leaves out), and the DOS edition (`make B=build/ux2 dos`, GUS.EXE) run under the emu2 emulator.

**Who.** An office worker who knows Word, Excel, LibreOffice and a little DOS, and has never seen this program. Until the last section was written I read nothing of the project: no README, no docs, no source, no tests, no help sources, no commit messages, not the first review. What I knew came from the screens, the menus, the last line, the dialogs, F1 and the Help menu, and `gus --help`, `gus keys --list`, `gus help --export text`.

**Terminals.**

| Terminal | Size | Locale | Used for |
|---|---|---|---|
| xterm, colour, SGR mouse | 80x24 | en_US.UTF-8 | everything; the main terminal |
| xterm, colour | 132x43, and resized live to 60x18, 40x10, 20x5 and back | UTF-8 | Write, Cal, Desk |
| vt100, monochrome, no Alt, no function keys | 80x24 | UTF-8 | Desk, Write with formatted text, Calc and its chart, Cal, Show, Plan, menus, dialogs |
| xterm, colour | 80x24 | C (one-byte) | Write, characters |
| DOS edition under emu2 | 80x25 | code page of the emulator | Desk, Write, spelling, PDF, Calc, Settings, Print dialog |

**Method.** The program ran on a pseudo-terminal under a small script of mine that sends keys and mouse reports and keeps the screen as a grid of cells with their attributes and colours (appendix). I "saw" the screen as text and as lists of attributes, and PDF files as pictures. The home directory was a scratch directory (`build/ux2/home`); the real home was never touched. No network. Printing went only to a queue that does not exist.

**Limits.** Nobody looked at a real screen. Where colours, contrast or the look of block letters matter, the entry says "needs a human to judge". Timing is that of a script: I cannot say how the program feels at 9600 baud or on a slow PC. My terminal emulator answered as a plain xterm, so keys that need xterm's modifyOtherKeys or the kitty protocol (the program asks for both) were not tried. Mistakes that were mine and not the program's are left out or named as mine.

**Not covered.** Write: thesaurus, style checker, templates, mail merge, versions, comments and suggestions (seen only in the sample), contents and index, pictures, sections, import of other formats. Calc: several sheets, names, validation, conditional formats, subtotals, crosstab, goal seek, the 1-2-3 slash menu. Show: charts and tables on slides, presenter notes. Cards: groups, duplicates, own fields. Cal: week and agenda views in depth, several calendars, .ics, invitations. Plan: time log, repeating tasks. Term: real serial lines, dialling, file transfer, scripts. The modules for synchronising, archives, floppies and administration. The print queue with a real printer. WordStar and 1-2-3 key maps in use. The DOS edition on real hardware, its mouse, its printers, its COM ports. Dragging a scroll bar thumb.

**Counts.**

| kind | high | medium | low | all |
|---|---|---|---|---|
| defect | 1 | 4 | 6 | 11 |
| complaint | 0 | 22 | 14 | 36 |
| observation | 0 | 6 | 42 | 48 |
| win | 10 | 38 | 21 | 69 |
| all | 11 | 70 | 83 | 164 |

Nothing crashed. No saved file was damaged by the program on its own; three things change or lose what the user wrote without telling him: UX2-159, UX2-040, UX2-075; and one habit key pastes where a menu was expected: UX2-004.

## 2. First ten minutes

1. `gus`. A blue screen: date, version and my user name at the top, "Recent documents (none)", "Today (none)", "Due soon (none)", and at the bottom a row `[Write] [Calc] [Notes] [Cards] [Cal] [Show] [Plan] [Term] [Files] [Settings]`. The last line: "Write: letters, reports and other texts          Enter Open  F10 Menu  F1 Help". I know what to do: Enter. (UX2-024)
2. An empty window, a menu bar `File  Edit  View  Format  Tools  Window  Help`, a last line with "Pg  Par 1 Ln 1 Col 1 ... Body ... INS". I type an address, a greeting, two paragraphs. It wraps, Enter makes a paragraph, Backspace works. Nothing surprises. (UX2-034)
3. Ctrl+B, a word, Ctrl+B: the word is bright. Ctrl+I for italic: a gap appears in my line. It was a tab. I open the Format menu with Alt+O: nothing. F10, Right, Right, Right: Format, and "Italic  Ctrl+T". So Alt+T is Format. (UX2-035, UX2-003)
4. Ctrl+S: a dialog "Save As", the name field ready; I type "letter", Enter. The last line says "Saved letter.gw" and the title bar has the name. Good. (UX2-006)
5. I want today's date at the top. Format > Insert > Date: the word "date" appears on a red ground. I wonder whether it failed. (It had not: UX2-038.)
6. Ctrl+P, to see what printing offers: a dialog with printer, pages, PostScript / PCL / Epson, and the line "For a PDF file use File > Export". I press F1 in it: a help page on exactly this dialog; Esc brings me back. File > Export, Enter: "Exported letter.pdf". The PDF is a proper letter, with the date in it. (UX2-009, UX2-020)
7. Ctrl+Z several times, Ctrl+Y several times: every step goes and comes back. I notice that the position on the last line is not where the cursor is. (UX2-045, UX2-046)
8. F7: a spelling dialog like the one in Word, with good suggestions. (UX2-041)
9. Alt+G, found in the Window menu, takes me home; the Desk now lists letter.gw. I press c and Enter for Calc, type a few numbers and "=sum(b2:b5)": it works, columns and all. Later the same "c, Enter" opens Cards instead. (UX2-064, UX2-025)
10. Ctrl+Q. "Save the changes to Workbook 1?" Yes / No / Cancel. I press n, and I am back at the shell with a clean terminal. (UX2-002)

After ten minutes: I could write, save, export and leave without help, and I trusted the last line. What I did not have was a feel for Alt+letter, and I did not know yet that some of my typing could vanish (UX2-159).

## 3. Summary

**Recommended now**

The architect's recommendation stands under each entry, checked against the code on master of 2027-01-02. This table has all entries marked "Do now".

| Module | Entry | What to do | Effort |
| --- | --- | --- | --- |
| General | UX2-003 | Tools is Alt+L in every program | small |
| General | UX2-004 | Say "Pasted: ..." after every paste into cells | small |
| General | UX2-008 | Home and End do not change a closed list | small |
| General | UX2-011 | Ask for the name of the macro, not for an "Argument" | small |
| General | UX2-012 | REC on the last line while recording | small |
| General | UX2-016 | << >> around the default button in question boxes | small |
| General | UX2-017 | Shorten the two hints that are still cut | small |
| General | UX2-018 | Try the ending of the program when a name has none | small |
| Desk | UX2-025 | One marked letter for each program on the Desk | small |
| Desk | UX2-028 | Keep "(late)" when a title is cut | small |
| Write | UX2-036 | Underlined text looks different from italic | small |
| Write | UX2-049 | Keys on the last line of the preview | small |
| Write | UX2-052 | Name the printer when printing fails | small |
| Calc | UX2-071 | Sort: blanks are no column, and the message names the field | small |
| Calc | UX2-073 | The filter takes only the rows that were selected | small |
| Show | UX2-079 | One line of instruction while a deck is empty | small |
| Show | UX2-080 | Help of Show: Alt+I, not Ctrl+M | small |
| Notes | UX2-094 | Fill in the title in "Saved %s" | small |
| Cal | UX2-105 | Explain the sign before an event in the help | small |
| Cal | UX2-106 | A reminder stays until a key | small |
| Term | UX2-119 | Clear words for connections that are not shown | small |
| Files | UX2-122 | Copy goes on without the directory that cannot be copied, and says so | small |
| Files | UX2-123 | An entry for the trash in the File menu | small |
| Settings | UX2-132 | Line mode says what it is and how to leave it | small |
| Help | UX2-136 | "Esc Close" on the last line of the help | small |
| Help | UX2-137 | No doubled headings in the manual as text | small |
| Help | UX2-138 | Three wrong places in the help | small |
| Mouse | UX2-140 | A double click selects the word in Write | small |
| Mouse | UX2-141 | The wheel moves the view, not the cursor | small |
| Mouse | UX2-142 | Wheel and double click in Calc | small |
| DOS | UX2-147 | The same as UX2-036 on DOS | small |

**Totals:** 31 entries: 31 small, 0 medium, 0 large. Small means under a day for each, with its tests. UX2-036 and UX2-147 are one repair, and UX2-080 is part of UX2-138. The small step (a+) under UX2-159 comes on top, if the owner wants it.

**All recommendations:** Do now 31, Later 40 (30 small, 9 medium, 1 large), Reject 12, Already done 11, Keep 70; together 164. "Keep" is for the wins. Keep, Reject and Already done ask for no work and have no effort.

**The ten most important complaints and defects**

1. UX2-159: characters outside Windows-1252 vanish when typed, without a sound.
2. UX2-040: the spelling check glues a footnote to the word before it and its own suggestion moves text out of the note.
3. UX2-003: Alt+letter for menus differs between programs and is often not the first letter; Alt+C opens Settings where Chart or Contact was meant.
4. UX2-004: Alt+V, the View menu elsewhere, pastes into Calc without a word.
5. UX2-025: the letter c on the Desk opens Calc, Cards or Cal depending on where the highlight was.
6. UX2-008: drop-downs do not open with Down but change value with End; one slip put the program into "Lines only" mode.
7. UX2-046: after undo and redo the last line shows the place and the Saved/Changed flag of one step before.
8. UX2-075: cells pasted into Write lose their number format (0.02171945701357466 for 2.17%).
9. UX2-142 and UX2-141: the wheel does nothing in Calc and moves the cursor instead of the view in Write.
10. UX2-106: a reminder is a bell and a line that is gone in five seconds.

Close behind: UX2-067, UX2-036 with UX2-153, UX2-096, UX2-039, UX2-038, UX2-049, UX2-072, UX2-123, UX2-118.

**The ten most important wins**

1. UX2-001: after SIGHUP and SIGKILL all work came back but the last second.
2. UX2-045: deep, exact undo and redo, past a save.
3. UX2-020: PDF output one can send.
4. UX2-152: on a VT100 the program says how the keys work there and changes every hint.
5. UX2-133 with UX2-009: F1 knows where one is, also inside a dialog.
6. UX2-069: a chart in three keys, also in the PDF and in monochrome.
7. UX2-139: the mouse works in menus, dialogs, lists and windows.
8. UX2-002: leaving with unsaved work asks for each document and loses nothing on Cancel.
9. UX2-126 and UX2-086: finding text in all documents and linking notes.
10. UX2-006: short, true messages on the last line, with "Ctrl+Z Undo" where it applies.

Also: UX2-013, UX2-015, UX2-019, UX2-010, UX2-129, UX2-161.

## 4. Observations by area

## General

### UX2-001 · General · win · high
**What:** Work survives the death of the program. After a hangup (SIGHUP) with 134 unsaved changes in a named document, and after SIGKILL with a new document that never had a name, everything but the last second of typing came back. (was UX-011, UX-012)  
**Steps:** (a) Write: open report.gw, add a heading, a footnote and a table, do not save; close the terminal (the pty master was closed, the program got SIGHUP). Start gus again, Enter on report.gw in Recent documents. (b) Ctrl+N in Write, type "This text was never saved. Second sentence typed just before the kill." Enter "Edit in chars too", then `kill -9` at once. Start again.  
**Expected / got:** Expected to lose the work, as in most terminal programs. Got (a) a box "GUS ended without saving report.gw. 134 changes were restored. They are not saved in the file yet." with the table and footnote intact; (b) on the Desk a line under the date "1 unsaved document from last time", File > Unsaved Documents lists "Write 2027-01-01 16:53 51 changes", Open gives back "This text was never saved. Second sentence typed ju": only the last 37 characters, typed within the last second, were lost.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Keep exactly this. See UX2-047 and UX2-031 for the two small gaps.  
**Recommendation:** Keep · no work · This is the promise of the program: work survives a hangup and a kill. t_docrec (recovery, torn_tail), t_docpow, t_appdoc (unsaved) and the power leg of gate G2 guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-002 · General · win · high
**What:** Leaving with several unsaved documents is safe: one question for each document, with that document shown behind the question, and nothing is thrown away until every question is answered. (was UX-013)  
**Steps:** Three unsaved windows (Untitled 1, Untitled 2 in Write, Workbook 1 in Calc). Ctrl+Q; answer n, n; at the third question press Esc. Alt+0.  
**Expected / got:** Expected the first two to be gone already. Got the window list with all three still open and still "Changed". The question is "Save the changes to Workbook 1?" with Yes / No / Cancel, and y / n work as keys.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** The dialog is titled "Close" also when the whole program is being left; "Exit" would say what is happening.  
**Recommendation:** Keep · no work · One question for each document, and nothing thrown away before the last answer. t_appdoc guards parts of it; no test was found that names the order of the questions. The title "Exit" in place of "Close" can go with the work on UX2-016.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-003 · General · complaint · medium
**What:** The Alt+letter of a menu is often not its first letter, and the same Alt+letter means different things in different programs. Format is Alt+T and Tools is Alt+L in Write, Calc and Show; on the Desk and in the File Manager Tools is Alt+T. Task is Alt+K, Chart is Alt+T, Contact and Event are Alt+N. The cause is visible: Alt+C (Settings), Alt+A (File Manager), Alt+G (Home), Alt+R (Run Command), Alt+Z (My Commands) are taken for the whole suite. (was OWN-15)  
**Steps:** Desk: Alt+T opens Tools. Write (w Enter): Alt+T opens Format, Alt+O and Alt+I do nothing, Alt+L opens Tools. Plan, chart view: Alt+C, meaning the Chart menu, opens the Settings dialog. Chart window of Calc: Alt+C likewise.  
**Expected / got:** Expected Alt+O / Alt+T for Format / Tools as in Office, or at least the same letter for Tools everywhere. Got the menu bar "File  Edit  View  Forma[t]  Too[l]s  Window  Help" (letter in red) in Write against "File  View  [T]ools  Window  Help" on the Desk.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Give Tools one letter in every program (L everywhere would do), and think again about whether Settings needs Alt+C more than Chart, Contact and Calendar need their C.  
**Recommendation:** Do now · small · Make Tools Alt+L in every program: three labels in src/res/desk.grc (Desk, File Manager, viewer) change, and L is free in all menus. Do not move Settings, File Manager or Run: Alt+C, Alt+A and Alt+R everywhere are decided (keys.md, section f.2), so Chart, Contact and Event keep their second letters. Alt+O for Format is not possible in all programs: Notes and Calc use it. On a VT100 the same letters follow Esc.  
**Done:** grc_test.py (the menus Tools) · Tools is Alt+L in every program: also in the home window, the File Manager, the viewer and the compare window. Gate scripts g2vige follow.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-004 · General · complaint · medium
**What:** Alt+V is the View menu in Write, Show, Notes, Cards, Cal, Plan and the File Manager, but in Calc (which has no View menu) it is Paste Values. Pressed by habit it pastes the clipboard over the cells at the cursor without any question.  
**Steps:** Write: select the end of report.gw, Ctrl+C. Desk, c, Enter (new workbook). Press Alt+V to look for a View menu, Esc.  
**Expected / got:** Expected a menu or nothing. Got the copied text and table in A1:C11 of the new workbook; nothing on the last line said that something had been pasted, and I found it minutes later ("A1 of beds as it is. A bed costs 25 a year; ..."). Ctrl+Z takes it back, if one notices.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** A message "Pasted 11 rows" on the last line after every paste into cells would have told me; or keep Alt+V free in Calc.  
**Recommendation:** Do now · small · Say "Pasted: 11x3 cells   Ctrl+Z Undo" after every paste into cells. Since 1799d26 (t_calc_ui, test_paste_over) this is said only when filled cells are replaced; over empty cells nothing is said still. It lands in src/calc/cacmd.c. Leave the key Alt+V: the message is enough.  
**Done:** t_calc_ui (test_paste_over) · Every paste says how much it was: "Pasted: 2x2 cells   Ctrl+Z Undo", and over filled cells "Pasted: 2x2 cells. Replaced: 2".  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-005 · General · complaint · medium
**What:** The last line has a different layout in every program, so the eye cannot learn where to look. Desk: explanation left, keys right ("Write: letters, reports and other texts          Enter Open  F10 Menu  F1 Help"). Write and Calc: "F1 Help" left, then the position, flags right ("F1 Help   Pg   1 Par   9 Ln  2 Col 52       Body       b         INS Changed"). Cards, Notes, Cal, Plan, File Manager: keys left, count and flag right ("Enter Edit  Ctrl+N New  Del Delete  Ctrl+F Find         4 of 4       Saved"). Show: "F1 Help  F6 Slide  F9 List  Slide 1/3     Title                  INS Saved". Term: "F10 Menu  Other keys are sent                          Connected". Preview: only "F1 Help  F10 Menu". (was UX-006)  
**Steps:** Open each program from the Desk and read line 24.  
**Expected / got:** Expected one scheme: for instance keys on the left, state in the middle, Changed/Saved at the right end, F1 and F10 always in the same place. Got F1 Help at the left end in four programs, at the right end on the Desk, and absent in Cards, Notes, Cal, Plan and the File Manager; "F10 Menu" is shown on the Desk and in Preview, in Write only when the screen is 132 columns wide.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Fix the place of "F1 Help  F10 Menu" (or drop both everywhere and say it once at the start), and always end the line with the Changed/Saved word.  
**Recommendation:** Reject · no work · The layout is decided and built (lastline.md, accepted by the owner; 175ee7b): fields before keys, the state always in the last 9 columns, help stays, and "F10 Menu" is the first to go when there is no room. At 80 columns the fields of Write leave no room for more.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-006 · General · win · medium
**What:** Messages on the last line are short, true and stay long enough. "Saved letter2.gw" stays for three seconds and then the line goes back to the position with the flag "Saved"; after an action that can be taken back the message says how: "Sorted   Ctrl+Z Undo", "Deleted Second reminder   Ctrl+Z Undo"; at the ends of the history "There is nothing to undo" / "There is nothing to redo"; for a command that has no meaning in a window "Save is not available here" with a bell. (was UX-010, UX-024)  
**Steps:** Write: Ctrl+S. Calc: Data > Sort. Cards: Del. Write: Ctrl+Z until it stops. Desk: Ctrl+S, Ctrl+P.  
**Expected / got:** Got the quoted lines; none was cut at 80 columns. The longest I met, "The list can be filtered now: go to a column and choose Filter by This Column", is 77 characters and just fits.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Short, true messages that name the way back. t_tui_loop (test_status, test_status_stays) guards how long they stay.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-007 · General · complaint · low
**What:** Results that need no decision come as a box with an OK button ("11 replaced.", "The spelling check is complete."), and while the box is up everything typed ahead is swallowed without a sound.  
**Steps:** Write, letter2.gw: Ctrl+\, Find what "crates", Replace with "boxes", click Replace All; without looking type Ctrl+Z Ctrl+Z Ctrl+Y.  
**Expected / got:** Expected the count on the last line like "Saved ...", and my keys to act. Got the box "11 replaced." with "<   OK   >"; the three keys did nothing and rang no bell, the last line still read "Tab Next  Enter OK  Esc Cancel  F1 Help".  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Say such results on the last line; keep boxes for questions.  
**Recommendation:** Later · small · Next round of interface work: counts such as "11 replaced." go to the last line, with "Ctrl+Z Undo". It is STR_WR_REPLACED in Write and the end of the spelling check (src/write/wrmui.c, wrspell.c). Boxes that ask something stay.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-008 · General · complaint · medium
**What:** A drop-down field shows one value and a "v". Down does not open it but goes on to the next field; Space, Alt+Down or a click open it. Home and End, however, change its value while it is closed, without showing the list. So a wrong value is easy to set and hard to notice. (was OWN-04)  
**Steps:** Plan: Alt+C (I wanted the Chart menu, got Settings, see UX2-003), then End and Enter, thinking I was still in a menu. Later: Calc, Data > Filter > By This Column, Shift+Tab to "equal to v", Down (the focus moves on), Space (the list opens).  
**Expected / got:** Expected Down to open a list, and no key to change a value I cannot see the choices for. Got, from End + Enter in Settings, "Terminal type: Lines only" saved, and the next start of the program in the line mode for screen readers ("Window: GUS Desk" / "Recent documents" / "report.gw  The Garden in Its First Year  ~/gus, 1 of 6") with no hint how to get the screen back. (Alt+C, Home, Enter, restart did it, because the dialog is read out line by line: "Terminal type: Automatic, 1 of 7".)  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Let Home and End do nothing on a closed list, or open it; and let line mode say once at the start how to leave it.  
**Recommendation:** Do now · small · Home, End, PgUp and PgDn must not change a closed list; let them do nothing there. Today everything but the arrows goes on to tui_ctl_list_key() (src/tui/tui_dlg.c, RC_COMBO). Down going to the next field is the owner's decision (OWN-04) and stays. This slip can change a setting without the user seeing it.  
**Done:** t_tui_dlg (test_lists) · Home, End, PgUp and PgDn do nothing on a closed list; Space or Alt+Down opens it, a letter still chooses. Down goes to the next field, as OWN-04 has it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-009 · General · win · medium
**What:** F1 inside a dialog opens the help page of that dialog, in a window over it, and Esc returns to the dialog with its contents untouched. (was UX-049)  
**Steps:** Write: Ctrl+P, F1. Alt+C, F1.  
**Expected / got:** Got "Help: Printing" explaining every field of the Print dialog, and "Help: Settings" explaining Terminal type, Character set, Mark look-alikes, Theme, Key map, Esc key and Flow control in the order of the dialog.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Help for the dialog one is in, with the dialog untouched behind it. t_tui_help (test_context) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-010 · General · win · medium
**What:** The command palette (Alt+F10) finds any command by a part of its name and shows the key beside it; it also finds by meaning ("spell" lists Spelling..., Thesaurus..., Spelling Marks). (was UX-028)  
**Steps:** Alt+F10, type "spell"; Esc; Alt+F10, "word count", Enter; Alt+F10, "page setup", Enter.  
**Expected / got:** Got the right dialogs each time. This is how I found Page Setup and Word Count faster than in the menus.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Commands are found by name and by meaning. t_tui_std (test_palette) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-011 · General · complaint · low
**What:** Commands that need a name ask for it, when run from the palette, in a box that says only "Argument:".  
**Steps:** Write: Alt+F10, "record", Enter.  
**Expected / got:** Expected "Name of the macro:". Got a dialog titled "Record Macro..." with the one field "Argument:"; the same for "Play Macro...".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Ask for what is needed: "Name of the macro:". That text is there already (STR_MACRO_NAME); the palette asks with the general STR_ARGUMENT first (src/tui/tui_pal.c). Commands with no text of their own keep "Argument:".  
**Done:** t_tui_std (test_palette) · Record Macro and Play Macro from the palette ask for the "Name of the macro".  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-012 · General · observation · low
**What:** Recording and playing a macro works, with two rough spots: nothing on the screen shows that recording is still going on, and the message at the end is "Ready: the macro".  
**Steps:** Write: Alt+F10 "record" Enter, "regards" Enter; type "Kind regards," Enter Ctrl+B "Zoë" Ctrl+B; Alt+F10 "stop rec" Enter; Enter Enter; Alt+F10 "play" Enter "regards" Enter.  
**Expected / got:** Got "Recording: Stop Recording in the Tools menu ends it" for three seconds, then the ordinary status line with no REC word; "Ready: the macro" after stopping; the replay typed both lines with the bold name.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** A word such as "REC" at the right end of the last line while recording; "Recorded regards" when it ends.  
**Recommendation:** Do now · small · Show REC in the place of INS on the last line while tui_macro_recording() is true, and end with "Recorded regards" (STR_MACRO_DONE, src/res/dialogs.grc; src/edit/edstat.c). It fits the 9 columns of the state and needs no colour.  
**Done:** t_wr (test_status), t_tui_help (test_play) · REC in the place of INS in Write, Notes and Show while a macro is recorded; at the end "Recorded: regards". Programs without INS (Calc, Cards, Cal, Plan, Desk) have no such place.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-013 · General · win · medium
**What:** The program follows the size of the terminal at once and never broke, from 132x43 down to 20x5 and back.  
**Steps:** In Write and then in Cal, resize the terminal to 132x43, 60x18, 40x10, 20x5, 80x24.  
**Expected / got:** Expected garbage or a crash at the small sizes. Got at 132 columns a wider month grid with longer titles ("*17:05 Call the p") and in Write the fuller status line "F1 Help  F10 Menu ... Pg   1 Par   5 Ln  1 Col 4"; at 40x10 a compact month ("4+1  5    6 ..."); at 20x5 three lines of calendar and "2027-01-01  2 event"; back at 80x24 the full screen. At 40 columns the menu bar simply ends after "Window" (Help is cut off; F1 still works).  
**Terminal:** colour xterm, 132x43 resized live down to 20x5 and back  
**Recommendation:** Keep · no work · The screen follows the size of the terminal and nothing breaks. t_tui_win (test_resize) and t_cal_tty guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-014 · General · win · medium
**What:** Several windows at once work well from the keyboard. Alt+0 lists them with numbers, Window > Tile lays seven windows out in two columns and every program redraws itself sensibly in a 40x6 window, Ctrl+F7 / Ctrl+F8 move and size with the arrows and the last line says so. (was OWN-16)  
**Steps:** Open Write, Desk, Cal, Cards, Notes, Plan, Show. Alt+0. Alt+W, t. Ctrl+F7, arrows, Enter. Ctrl+F8, arrows, Enter. Ctrl+F10.  
**Expected / got:** Got in the tiled calendar "4+1  5    6    7 ..." (day and number of events), a two-line Desk, a three-line slide list; while moving "Arrows Move  Enter OK  Esc Cancel", while sizing "Arrows Size  Enter OK  Esc Cancel".  
**Terminal:** colour xterm 80x24 and 132x43  
**Recommendation:** Keep · no work · Windows can be listed, tiled, moved and sized from the keyboard. t_tui_win (test_arrange, test_move, test_order) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-015 · General · win · medium
**What:** A document open in one session cannot be changed from a second one, and the message says who has it and since when; after the first session died the lock was gone without any cleaning up.  
**Steps:** Session 1 (xterm) has letter2.gw and the calendar open. Session 2: open letter2.gw; open Cal. Then end session 1 by hangup and open letter2.gw again.  
**Expected / got:** Got "letter2.gw is being changed by chris on anzu, since 2027-01-01 17:13. You can read it, or save it under another name." and the title "letter2.gw (read only)"; for the calendar "calendar.grf is being changed by ... You can look at it, but not change it." and the flag "Read only" on the last line. After the hangup the file opened normally.  
**Terminal:** two sessions, colour xterm and vt100  
**Recommendation:** Keep · no work · A document has one writer, and the message names him. t_docrec (test_locks, test_killed_holder) and t_docpair guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-016 · General · observation · low
**What:** In question boxes none of the buttons carries the << >> that marks the default button elsewhere; the button that Enter will press is shown only by its colour (white on black), in monochrome by reverse video. (was OWN-12)  
**Steps:** Write with unsaved text: Ctrl+W. Compare with Ctrl+O.  
**Expected / got:** "<  Yes   >  <   No   >  < Cancel >" against "<<  OK  >>    < Cancel >". Enter means Yes. Needs a human to judge whether the colour alone is enough on a real screen.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Draw << >> around the default button in question boxes too, as in all other dialogs (OWN-12). The buttons are made in tui_msgbox (src/tui/tui_std.c); the golden screens with boxes change. Without colour it is the only mark besides reverse video.  
**Done:** t_tui_std (tuimsg_vt100.scr) · In a message box the button that Enter presses has << >>, as in dialogs, and the marks go along with the cursor.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-017 · General · defect · low
**What:** Four texts are cut off by the edge of their box. (1) Format > Table > New...: "Tab goes to the next cell, Enter" / "to" and nothing more. (2) Characters (Alt+F8), last line: "Ctrl+PgDn: the other page.  Ctrl+], then two signs, ty". (3) Term, Line menu, hint for Local Echo on the last line: "Show what you type, for lines that do not". (4) Settings, list of "Esc key": the entry "Before a k". (was UX-048, UX-108, UX-109)  
**Steps:** Write: Alt+T, End, Up, Enter, Enter. Anywhere: Alt+F8. Term: F10, Right, Down to Local Echo. Alt+C, Tab to Esc key, Space.  
**Expected / got:** Expected whole sentences. Got the quoted fragments on an 80x24 screen.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · (1) and (4) are done: d3ddb4d, 0fb8e71; tools/grc.py now refuses a dialog text that does not fit (grc_test.py). Left are the last line of Characters (src/app/appaccch.c, src/res/acc.grc) and the hint of Local Echo (src/res/term.grc). Shorten both, and let grc.py check hints as well.  
**Done:** t_acc (test_more_characters), grc_test.py · Both texts are shorter and whole. tools/grc.py refuses a command help that does not fit the last line (78 characters); it found one more, that of Merge in Write.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-018 · General · complaint · medium
**What:** The Open and Save dialogs list only the files of the program one is in and have no way to change that; the name field takes neither a pattern nor a part of a name, and a name without its ending is not found on opening although saving adds the ending by itself. (was UX-032)  
**Steps:** Write: Ctrl+O. The list shows notes/, letter.gw, letter2.gw, report.gw but not budget.gc. Type "rep", Enter. Then "rep*", Enter. Then from Calc: Ctrl+O, type "report.gw", Enter.  
**Expected / got:** Expected the list to narrow to report.gw while typing, or Tab to complete, or "rep" to open report.gw. Got "Cannot open rep: it was not found." and "Cannot open rep*: it was not found." A full name of another program's file does work: Calc's Ctrl+O with "report.gw" opened it in Write, which is good and not discoverable.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Narrow the list while the name is typed; try the program's ending when the name has none; a "Files of type" choice with "All documents".  
**Recommendation:** Do now · small · When the name has no ending and there is no such file, try the ending of the program: add_ext() in src/tui/tui_file.c does this for saving already. Narrowing the list while typing, and "All documents", are a second step of medium size for later.  
**Done:** t_tui_std (test_open), t_desk_home (test_open_new) · A name without an ending is tried with all endings of the program, in their order; Open of the Desk tries gw, gc, gs, grf, txt and md. A name that is there as typed comes first.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-019 · General · win · medium
**What:** Export is the same dialog in every program: a list of types, a name already filled in, the choice remembered for the next time, a question before a file is replaced. (was OWN-17, UX-075)  
**Steps:** Write: Alt+F, Export..., Enter. Calc: the same, choose PDF; again.  
**Expected / got:** Got letter2.pdf, mybudget.pdf, mydeck.pdf, contacts.vcf without typing a name; the second export from Calc stood on "PDF document" again and asked "mybudget.pdf exists already. Replace it?".  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** The file list in this dialog is three rows high on 80x24; and the message is "Exported mybudget.pdf" for PDF but "Saved mybudget.csv" for CSV.  
**Recommendation:** Keep · no work · One export dialog everywhere, with the name filled in. t_tui_std (test_export) guards it. "Saved" for CSV and "Exported" for PDF can become one word when the texts are next touched.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-020 · General · win · high
**What:** The PDF files are of print quality, not screen dumps: proportional type with real bold, italic and underline, bullets, page numbers, a drawn bar chart under the sheet, landscape slides with large titles; accented letters are right.  
**Steps:** Export letter2.gw, mybudget.gc (with its chart) and mydeck.gs as PDF; look at them with pdftotext and as pictures.  
**Expected / got:** Expected typewriter pages. Got a letter I would send, a sheet with the chart "Budget by month" and its legend, and three A4 landscape slides.  
**Terminal:** any (the PDF files)  
**Recommendation:** Keep · no work · PDF files that can be sent as they are. t_print (test_pdf), t_print_layout and t_calc_print guard them.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-021 · General · win · low
**What:** A text field that already has a content is selected when one enters it, so typing replaces the old content: this works the same in Rename, in the date and time of an event, in the sort column. (was UX-085)  
**Steps:** File Manager: F2, type "h2o.gw", Enter. Cal: Ctrl+N, Tab to the date, type "12 Jan".  
**Expected / got:** Got the new name and the new date without deleting the old one first.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · A full field is selected when one enters it, so typing replaces. t_tui_dlg (test_edit, test_focus) guards the fields.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-022 · General · win · low
**What:** The command line tells a newcomer a lot: `gus --help` lists all modules, `gus keys --list` prints every key of a key map, `gus help --export text -o FILE` writes the whole manual.  
**Steps:** Run the three commands.  
**Expected / got:** Got a 600-line key list and a 5,800-line manual, which I used to look things up during this review.  
**Terminal:** the shell  
**Recommendation:** Keep · no work · Help, keys and manual from the command line. t_man (test_text, test_keys, test_round_trip) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-023 · General · win · low
**What:** Shift+F10 and the right mouse button open a menu at the cursor.  
**Steps:** Write: click into the text, Shift+F10; Esc; right click.  
**Expected / got:** Got the Edit menu (Undo ... Go To) beside the cursor or the pointer. It has no entries for the characters or the paragraph, which is what I wanted from it in Write.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · The menu at the cursor. t_tui_menu (test_popup) guards it. Entries for characters and paragraph could be added in src/res/write.grc later.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Desk

### UX2-024 · Desk · win · medium
**What:** The Desk answers "where was I and what is due" on one screen: the documents used last with their titles, the events of today, the tasks that are late or due soon, and a row of programs; the last line says what the highlighted program is for. (was UX-002, UX-015, UX-034)  
**Steps:** Start gus after some work has been done. Move along the bottom row with the arrows.  
**Expected / got:** Got "Recent documents" (mydeck.gs, report.gw "The Garden in Its First", ...), "Today  17:05-18:05  Call the plumber", "Due soon  10-20  Write the yearly report (late)", and on the last line for each program a sentence such as "Cal: appointments and reminders".  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** At 80 columns the title of a recent document is cut without a mark ("The Garden in Its First").  
**Recommendation:** Keep · no work · One screen says where one was and what is due. t_desk_home (test_golden) guards it. A mark ">" where a title is cut is a small addition in src/desk/dkhome.c, to be made with UX2-028.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-025 · Desk · complaint · medium
**What:** A letter chooses the program that begins with it, but three programs begin with C (Calc, Cards, Cal), and the search starts from wherever the highlight was left, so the same two keys open different programs at different times. Twice I typed into the wrong program. (was UX-017)  
**Steps:** Desk, first time: c, Enter opens Calc. Later, with the highlight left somewhere else: c, Enter opens Cards; I then typed "Budget 2027" Enter into the card list. Another time: c, c, Enter, meaning Cal, opened Cards again, and my Ctrl+N "Second reminder" Tab Tab Tab "17:06" made a contact with the last name "Second reminder" and the job title "17:06".  
**Expected / got:** Expected one letter to mean one program, as the red letters in menus do. Got a cycle whose start I could not see.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Mark one letter of each name in the row, as the menu bar does ([W]rite, [C]alc, car[D]s, ca[L], ...), and take the cycle away.  
**Recommendation:** Do now · small · Give each program one marked letter and end the cycle: W, C, N, D (Cards), L (Cal), S, P, T, F, E (Settings). The Desk's View menu uses the first eight already. It lands in letter() in src/desk/dkhome.c; on a VT100 the letter is bold. It changes an accepted item (UX-017, "the entry that begins with it"), so the owner should confirm it.  
**Done:** 8601beb · Each entry of the row has one marked letter (W, C, N, D, L, S, P, T, F, E), bold or bright as it is in the menus; the letter moves the highlight there from anywhere, and Enter starts it (t_desk_row, golden desk_row_vt100).  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-026 · Desk · observation · low
**What:** The View menu of the Desk is a list of the programs (Write, Calc, Notes, Cards, Cal, Show, Plan, Term) followed by Notifications, Print Queue, Activity and Redraw Screen. The last-line text for every program entry is "Create a new document", also for Term and Cal. (was UX-021)  
**Steps:** Desk: Alt+V, move down.  
**Expected / got:** Expected things that change the view of the Desk. The menu works as a second way to start programs; its name and the hint do not say so.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · With the next work on the Desk: let the last line say "Open Cal" and so on in place of "Create a new document" (the entries of the View menu share file.new, src/res/core.grc). The menu itself is a second way in and stays.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-027 · Desk · observation · medium
**What:** "Due soon" on the Desk showed "(none)" although plan.grf in the documents directory had nine open tasks, all of them late; it filled only after Plan had been opened and the plan saved once. The files had been copied into the directory from outside, not made with GUS. (was UX-018)  
**Steps:** Copy samples/plan.grf and calendar.grf into ~/gus. Start gus (several times): "Due soon (none)". Open Plan, add two tasks, go back with Alt+G.  
**Expected / got:** Expected the late tasks at the first start, since the help of the Desk says "the tasks that are due soon, late ones first". Got them only afterwards ("10-13  Invite members to the meeting >"). Needs the owner to say whether a plan that arrives by copying (from a floppy, from the other machine) should be seen.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · medium · Phase 3, step 7 (shared stores), or earlier if the owner wants it. The Desk reads <config>/agenda, which Cal and Plan write when they are open or import (docs/TODO.md says so). Reading every plan at the start would cost disk time on a floppy and a CMMC-68. A cheaper way: compare the date of plan.grf with the agenda and say "Open Plan to bring this up to date".  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-028 · Desk · complaint · low
**What:** In "Due soon" a late task ends with "(late)", but when the title is too long for the column it is cut with ">" and the word "(late)" is cut away with it, so the longest titles look as if they were not late.  
**Steps:** Desk with the sample plan.  
**Expected / got:** Got "10-13  Invite members to the meeting >", "10-14  Repair the gutter of the shed >" above "10-20  Write the yearly report (late)": all of them are late.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Cut the title, not the mark; or show late ones in another attribute.  
**Recommendation:** Do now · small · Cut the title and keep "(late)": entry_text() in src/desk/dkhome.c makes one text with STR_HOME_LATE and cuts its end. Measure the mark first. A word works on every terminal; a colour would not.  
**Done:** t_links (test_home, desk_due_vt100.scr) · The title is cut, and "(late)" stays.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-029 · Desk · observation · low
**What:** On the blue Desk some texts sit in black boxes: "(none)", the version "GUS 0.2.0-alpha2-dev" and the rule above the program row are cyan on black, everything else is on blue. Needs a human to judge; in the cell dump it looks like patches that were forgotten.  
**Steps:** Start gus on a colour xterm, empty home.  
**Expected / got:** The program sends ESC[36;40m for these texts and ESC[37;44m for the ground.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Needs human eyes first. The dim text has a black ground of its own (TR_TEXT_DIM in src/tui/tui_theme.c), because grey on blue could not be read (2993327, t_tui_color). Another pair that passes that test may look better.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-030 · Desk · win · medium
**What:** After a crash the Desk itself says that there are documents which never got a name: a line under the date, and a dialog with date, program and number of changes, with Open, Discard and Close. (was UX-012)  
**Steps:** See UX2-001 (b). File > Unsaved Documents...  
**Expected / got:** Got "1 unsaved document from last time" and "Write      2027-01-01 16:53      51 changes".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Documents without a name are not forgotten after a crash. t_desk_home and t_appdoc (test_unsaved, test_unsaved_gold) guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-031 · Desk · observation · low
**What:** For a document that has a name the Desk says nothing about unsaved changes waiting in its journal; one learns it only on opening the document.  
**Steps:** See UX2-001 (a): after the hangup the Desk shows report.gw in Recent documents like any other.  
**Expected / got:** Expected a mark beside report.gw, or the same line as for unnamed documents.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · With UX2-027: mark a recent document whose journal holds changes. Opening the document restores them, so nothing is lost. The cost is one look at the disk for each name, which is slow on a floppy; look only once at the start (src/desk/dkhome.c).  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-032 · Desk · win · low
**What:** View > Notifications keeps the messages of the session with their time, so a message that went by on the last line can be read again.  
**Steps:** Desk: Alt+V, Notifications...  
**Expected / got:** Got "17:05  2027-01-01 17:05-18:05  Call the plumber", "17:02  Exported contacts.vcf", "17:02  Added: 2", with buttons Print Queue..., Clear, Close.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Messages that went by can be read again. t_desk_more (test_notices) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-033 · Desk · win · low
**What:** Ctrl+N on the Desk asks which kind of document; the keys that have no meaning there say so. (was UX-022)  
**Steps:** Desk: Ctrl+N; Ctrl+S; Ctrl+P.  
**Expected / got:** Got a list "Write, Calc, Cards, Cal, Show, Plan"; "Save is not available here" and "Print... is not available here", each with a bell.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Keys without a meaning say so. t_desk_home (test_open_new) guards the list of Ctrl+N; no test was found for the message on the Desk.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Write

### UX2-034 · Write · win · medium
**What:** Write can be used at once by someone who knows Word: type, Enter ends a paragraph, Ctrl+B / Ctrl+U work, Ctrl+S asks for a name and adds ".gw", the title bar then shows the name, Ctrl+Z / Ctrl+Y, Ctrl+F, Ctrl+P, Ctrl+N, Ctrl+O, Ctrl+W, Ctrl+Q, Ctrl+A, Shift+arrows, F7, F12, Alt+F4 all do what habit expects.  
**Steps:** Desk: w, Enter; type a letter; Ctrl+S, "letter", Enter; F12, "letter2", Enter.  
**Expected / got:** Got letter.gw and letter2.gw; the file is readable text ("@p Dear Ms Müller," ... "\b{delayed delivery}"), which I count as a second win.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Write works by habit, and its file is readable text. t_wr (test_save) and tools/keycheck.py guard the keys and the file.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-035 · Write · observation · low
**What:** Italic is Ctrl+T, because a terminal cannot tell Ctrl+I from Tab; the menu shows Ctrl+T, so one finds it, but the habit key Ctrl+I makes a tab. Likewise Replace is Ctrl+\ because Ctrl+H is Backspace. (was UX-026)  
**Steps:** Write: type "tabbed", Ctrl+I, "after".  
**Expected / got:** Got "tabbed  after" with a tab between. The program switches on xterm's modifyOtherKeys and the kitty key protocol at the start (ESC[>4;2m, ESC[>5u); my driver answered as a plain terminal, so on a real xterm Ctrl+I may well work. Needs a human at a real xterm.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Reject · no work · Decided in keys.md: on a terminal Ctrl+I is Tab and Ctrl+H is Backspace, so the menu shows Ctrl+T and Ctrl+\. Where a terminal tells them apart, both keys work. A look at a real xterm stays a good idea.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-036 · Write · complaint · medium
**What:** On the colour screen italic and underlined text look the same: both are yellow on blue, with no underline. Bold is bright white. A footnote and a field are different again (see UX2-039, UX2-038). (was OWN-14)  
**Steps:** Write: Ctrl+T "very" Ctrl+T, Ctrl+U "replacement parts" Ctrl+U; look at the attributes of the cells.  
**Expected / got:** Expected underlined text to be underlined (xterm can do it) and italic to be italic or a colour of its own. Got ESC[93;44m for both words. The only way to tell them apart is the letter on the last line when the cursor stands in the word: "Body       u" or "Body       b". Needs a human to judge the colours; the sameness is a fact.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Use the underline attribute for underline on terminals that have it.  
**Recommendation:** Do now · small · Give underlined text another look than italic: text_fg[] in src/tui/tui_theme.c has P(14,1) for both in the blue theme. Use a second pair that passes t_tui_color, and on terminals of the xterm class send the real underline too (src/tui/scr_tty.c). On DOS the colour alone does it, which solves UX2-147.  
**Done:** test_under (t_tui_color, t_scr_tty) · Underlined text is grey on black in the blue theme, italic stays yellow on blue; on an xterm, screen, tmux or rxvt underlined text has a real line under it as well. The theme dark had two colours already.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-037 · Write · observation · low
**What:** The last line shows the attribute of the character left of the cursor as one small letter (b, u) far from everything else; with the cursor before the first letter of a bold word it shows nothing. (was OWN-14)  
**Steps:** Write: put the cursor into "delayed" (bold): "Body       b". Put it before the "v" of italic "very": "Body" only.  
**Expected / got:** Expected something like "Bold Italic" or B I U marks as in Office. The single lower-case letter is easy to miss.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Reject · no work · Decided: small letters b i u t x for the formatting (lastline.md, point 2, accepted). The letters are fields of fixed width, and "Bold Italic" would push out the place. That nothing shows before the first bold letter is right: what is typed there is not bold.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-038 · Write · complaint · medium
**What:** Format > Insert > Date puts the word "date" into the text, white on red, not today's date; the date appears only in the preview, the PDF and on paper, and there as 2027-01-01 with no choice of form.  
**Steps:** Write: Alt+T, End, Enter, d.  
**Expected / got:** Expected "1 January 2027" or at least 2027-01-01 in the text of my letter. Got "date". In the PDF: "2027-01-01". The same for Page Number, Title, Author, I assume.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Show the value in the text (in the field colour), and offer a written-out form for letters.  
**Recommendation:** Later · medium · Next round of work on Write: show the value of a field in the text. The editor shows what is stored, and the code of a field is that (wr_field_code(), src/write/wrfield.c); the value has another length, so wrapping and the cursor must know it. A written-out date needs a second field name. Until then the preview is right.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-039 · Write · complaint · medium
**What:** A footnote is shown in the middle of the line, in the same yellow as italic, with no number and no brackets, so the sentence reads as if the note were part of it.  
**Steps:** report.gw, end: type "The tank is the largest purchase", Alt+T, End, Enter, choose Footnote..., type "Quotation from Harlow & Sons, November.", Enter, go on typing " we have planned."  
**Expected / got:** Expected a raised number in the text and the note elsewhere, or at least a visible mark. Got "The tank is the largest purchaseQuotation from Harlow & Sons, November. we have planned." The dialog for the note is a single line 50 characters wide.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Show a footnote as [1] in the text with the note in a line below or in the dialog; at the very least put it in brackets.  
**Recommendation:** Later · medium · With UX2-038, as it is the same work: a footnote as one short mark such as [1], with the note shown when the cursor is on it (src/edit/edpaint.c, edrows.c). The layout of each key runs through this code, so it needs a measurement on the 68010. Until then View > Marks shows where a note begins and ends.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-040 · Write · defect · medium
**What:** The spelling checker does not see the border between the text and a footnote: it takes the last word before the note and the first word of the note as one word, offers to split it, and the change moves the first word of the footnote out of the footnote into the text.  
**Steps:** With the footnote of UX2-039: Ctrl+Home, F7, and at "Not known: purchaseQuotation  Change to: purchase quotation" press Enter (Change). Ctrl+S and look at the file.  
**Expected / got:** Expected the two words to be checked apart and to be right. Got in report.gw: "@p The tank is the largest purchase quotation\fn{ from Harlow & Sons, November.} we have planned." (before: "purchase\fn{Quotation from Harlow & Sons, November.}"). The note lost its first word and its capital; the sentence gained a word. The checker proposed the damage itself, so a user who trusts it loses text.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Treat the start and end of a footnote (and of a field) as the end of a word.  
**Recommendation:** Already done · no work · Fixed in 88f42c9: a footnote and a field end a word, and no change crosses the border. t_spellwr (test_edges, test_edges_sug, test_edge_marks) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-041 · Write · win · medium
**What:** The spelling dialog is the one people know: the sentence, "Not known", "Change to", a list of suggestions, Change, Change All, Ignore, Ignore All, Add, Close; the buttons work with the mouse; the suggestions are good (recieve: receive; Febuary: February; teh: the). View > Spelling Marks shows unknown words white on red while one types.  
**Steps:** Type "We recieve the tank in Febuary and teh work begins." F7. Then View > Spelling Marks and type "Anothr mistke".  
**Expected / got:** Got each word with the right first suggestion, and "Anothr", "mistke" marked at once.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** A split suggestion loses the capital: for "bulletWe" (my typing slip) it offered "bullet we".  
**Recommendation:** Keep · no work · The spelling dialog people know, and marks while typing. t_spellwr (test_dialog, test_marks) guards it. The lost capital in a split suggestion is a small repair in src/write/wrspell.c for later.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-042 · Write · observation · low
**What:** There is one dictionary, American English: "litres" is "Not known" with the suggestion "liters". I found no place to choose another language or British spelling.  
**Steps:** report.gw, F7.  
**Expected / got:** "Not known: litres   Change to: liters".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · large · Recorded as "later, if wanted" (docs/TODO.md, Characters): dictionaries for other languages. British English alone is a second word list and a setting, of medium size. Other languages need a dictionary format that holds accents.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-043 · Write · observation · low
**What:** Built with the target named in my instructions (build/ux2/host/gus) the program has no dictionary, and F7 says "The dictionary is not installed, so spelling cannot be checked." without saying where it looks. After the dictionary file was built the running program still said so; it took a new start.  
**Steps:** make B=build/ux2 build/ux2/host/gus; gus; F7. Then make build/ux2/gen/english.gsd; F7 again; restart; F7.  
**Expected / got:** Expected the message to name the file and the directory it wants.  
**Terminal:** colour xterm 80x24 (a matter of the build)  
**Recommendation:** Later · small · With the next change of the spelling code: name the file that was looked for in STR_WR_NO_DICT (src/write/wrspell.c). It can only happen when the installation is not complete.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-044 · Write · observation · medium
**What:** View > Marks (Alt+*) is the "show formatting" switch. It shows the end of each paragraph as the small CR sign of the line-drawing set, cyan on black, and the start and end of bold and italic as a black-on-green "b" or "i" and "/". It does not mark spaces or tabs. The menu shows a diamond when it is on.  
**Steps:** report.gw: Alt+*. Type a tab and two spaces.  
**Expected / got:** Got "The garden opened in April with [b]twenty beds[/] and ended ...". Expected also a dot for each space and an arrow for a tab, which is what one switches marks on for (to find double spaces and tabs used for lining up). Needs a human to judge whether the CR sign is legible on the real screens.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Next round of work on Write: a dot for each blank while the marks are on (src/edit/edpaint.c); a tab shows as ">" already. On code page 437 and the VT100 the middle dot exists (the VT100 has it in its graphics set).  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-045 · Write · win · high
**What:** Undo and Redo are deep and exact. Thirty undos took back a table, a footnote, a heading and typed words one by one, forty redos brought everything back; a Replace All of 13 places is one step; undo reaches back past a save, and when the text is again what is in the file the flag goes back to "Saved".  
**Steps:** Write: type words, a heading, bullets; Ctrl+S; type more; Ctrl+Z thirty times; Ctrl+Y forty times.  
**Expected / got:** Got the same text as before, "There is nothing to redo" at the end.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Undo is deep and exact, and knows when the text is as saved. t_ed_edit (test_undo) and t_wr (test_status_undo) guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-046 · Write · defect · medium
**What:** After Ctrl+Z or Ctrl+Y the last line is one step behind: it shows the place and the flag that were true before the key, and becomes right only with the next key.  
**Steps:** letter2.gw, saved, cursor at the end (Par 38). Ctrl+\ "crates" to "boxes", Replace All, OK, Ctrl+S. Now Ctrl+Z: the screen jumps to the first replaced place. Ctrl+Y. Left.  
**Expected / got:** After Ctrl+Z the text was changed and the cursor was in paragraph 14, but the line read "Pg   2 Par  38 Ln  3 Col 42 ... INS Saved". After Ctrl+Y (text again as saved, cursor in paragraph 38) it read "Pg   1 Par  14 Ln  3 Col 43 ... INS Changed". After Left: "Pg   2 Par  38 Ln  3 Col 41 ... INS Saved". Also seen with the style name: after an undo that made the paragraph a bullet the line still said "Body".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Already done · no work · Fixed in c109116: after undo and redo the last line is right at once. t_wr (test_status_undo) and t_notes guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-047 · Write · observation · low
**What:** After a recovery the restored changes cannot be undone: the history starts empty.  
**Steps:** After UX2-001 (a): Ctrl+Z.  
**Expected / got:** "There is nothing to undo". To go back one must close without saving; File > Document > Versions may be the answer but I did not try it.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · medium · Not before there is a need: the journal has the changes, but undo lives in memory only. One can go back by closing without saving, and by File > Document > Versions. The message after a recovery could say so; that part is small.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-048 · Write · defect · low
**What:** The page number on the last line is not known until the document has been previewed or printed once: it is blank at first, then "1", also far into the second page. (was UX-057)  
**Steps:** New document, type 13 paragraphs of four lines with blank lines between, a closing and a name (Par 44). Read the last line. Ctrl+F2, Esc. Read it again.  
**Expected / got:** Expected "Pg 2". Got "Pg   1 Par  44" and, after the preview, "Pg   2 Par  44". On reopening a document: "Pg     Par   6".  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Show nothing, or "Pg ?", rather than a wrong number.  
**Recommendation:** Later · small · Next round of work on Write. Tried again: the number is brought up to date in a pause, and until then the old one stands there. The accepted rule is "blank until counted" (lastline.md), so show nothing while wr_pages_valid() says no (src/write/wrwin.c). It should be tried whether the blank flickers.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-049 · Write · complaint · low
**What:** The preview shows the page as it will be printed, but on 80 columns a page is wider than the window: every full line ends in ">". Right and Left move the page sideways (a "<" then marks the left edge), which I found only at the very end of the review, because nothing says so: the last line is just "F1 Help  F10 Menu", and the View menu of the preview (Next Page n, Previous Page p, First Page, Last Page, Go to Page... g, Full Width w) does not name it. "Full Width" (w) moves the text four columns and changes nothing else that I could see. (was UX-063)  
**Steps:** letter2.gw: Ctrl+F2; PgDn; w; Alt+V; Right eight times.  
**Expected / got:** Expected the keys on the last line, and a view that fits the window to begin with. Got "Thank you for your letter of 14 December about the delayed delivery >" and after Right "< of 14 December about the delayed delivery of the greenhouse frames. I am". The title bar is good: "Preview letter2.gw: page 2 of 2", and the preview opens on the page of the cursor.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Put "n Next  p Previous  Arrows Move  Esc Back" on the last line.  
**Recommendation:** Do now · small · Put the keys on the last line of the preview: "n Next  p Previous  Arrows Move  Esc Back" (src/write/wrprev.c, src/res/write.grc; on a VT100 Esc is pressed twice). A page as wide as its print stays wider than 80 columns; that is what the preview is for.  
**Done:** write_preview_vt100 · The last line says "F1 Help  n Next  p Previous  Arrows Move  Esc Back".  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-050 · Write · observation · low
**What:** In the preview some lines that belong together are parted by an empty row and others are not: the page is set in proportional type and the rows of the screen are a rounding of it.  
**Steps:** letter2.gw: Ctrl+Home, Ctrl+F2, PgDn.  
**Expected / got:** Got "Northwind Gardens Ltd." / empty row / "12 Orchard Lane" / "Bristol BS1 4QA", and the third bullet one row away from the second. The PDF has even spacing. Needs a human to judge whether this misleads.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Reject · no work · The preview shows a page in rows of characters. Proportional lines must be rounded to rows, and the order and the breaks of the lines are right. The PDF shows the exact spacing.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-051 · Write · observation · medium
**What:** There is no "print to file" in the Print dialog; a line in it says "For a PDF file use File > Export", and Export also offers PostScript, PCL and "Pages for a line printer", which is the way to get a printer file. The general help still says of Print "on paper or into a file". (was UX-062)  
**Steps:** Write: Ctrl+P; F1; File > Export.  
**Expected / got:** Expected a check box "to a file". The pointer to Export is enough for PDF; that Export is also the way to a PostScript or PCL file I found by reading the list.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Reject · no work · The dialog points to File > Export, and Export has all printer files. A second way in the same dialog would do the same work twice. The wrong sentence in the help is UX2-138.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-052 · Write · complaint · low
**What:** Printing to a queue that does not exist fails with a message that does not say why.  
**Steps:** Write: Ctrl+P, Printer "nosuchq", Enter.  
**Expected / got:** Expected "There is no printer nosuchq". Got, after two seconds, "Cannot print letter2.gw: reading or writing failed". (I did not print to the real default queue of this machine.)  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Name the printer in the message: "Cannot print on nosuchq: ...". The spooler ends with an error, and GUS turns it into the general "reading or writing failed" (src/os/os_unix.c, src/app/appprint.c). GUS cannot know that there is no such printer, only that the spooler refused.  
**Done:** test_spooler (t_appprint) · "Cannot print letter2.gw on nosuchq: the spooler refused" (the document is named as well, since several can wait in the queue). Without a printer given: "Cannot print letter2.gw: the spooler refused".  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-053 · Write · win · medium
**What:** Find and Replace have what is needed: match case, whole words, regular expression, direction, by style and format; F3 repeats; the hit is selected and the last line shows its columns ("Col 37-42"); a selection is offered as the text to find; Replace has "Ask Each" and "Replace All". (was UX-059, OWN-09)  
**Steps:** letter2.gw: Ctrl+F "crates" Enter, F3, F3; Ctrl+\.  
**Expected / got:** Got each hit selected; the Replace dialog came with "crates" filled in.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Find and Replace have what is needed. t_wr_find guards them.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-054 · Write · complaint · low
**What:** "Ask Each" puts its question box over the place in question and shows the sentence again inside the box without marking the word there, so one has to find "crates" in two lines of text by reading.  
**Steps:** Ctrl+\, "crates", "boxes", Enter (Ask Each).  
**Expected / got:** Got "Replace it here?" / ". If anything in the crates is damaged or missing, please tell us within fourteen days and we will" / Yes, No, Cancel. There is no "All the rest" button.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Show the word in the box in reverse video.  
**Recommendation:** Later · small · Next round of work on Write: put the word into brackets in the question ("the [crates] is"), which shows on every terminal, and add "All". A message box cannot show reverse video within a text (src/write/wrmui.c, STR_WR_REPLACE_THIS).  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-055 · Write · win · medium
**What:** Tables are easy: Format > Table > New... asks rows and columns, the table is drawn with lines, Tab goes to the next cell and makes a new row after the last one, the first row is a heading row ("Table head" on the last line), and copying the table to another document keeps it.  
**Steps:** report.gw: Alt+T, Table, New..., Enter; type Item Tab Cost Tab Share Tab Tank Tab 1200 Tab "80 %" Tab ... Tab.  
**Expected / got:** Got a 4x3 table with a fourth row made by the last Tab.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Insert and Table hide under Format; an Office user looks for an Insert menu and a Table menu in the menu bar first.  
**Recommendation:** Keep · no work · Tables by Tab, and they survive copying. t_ed_table guards them. Insert and Table as menus of their own do not fit the menu bar at 80 columns together with the rest.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-056 · Write · observation · low
**What:** Heading 1 and Title are shown in CAPITALS and bold, Heading 2 to 4 in bold like any bold text; there is no empty line above a heading. Which level a heading has is said only on the last line ("Heading 2").  
**Steps:** report.gw; Alt+1 "Heading here" Enter.  
**Expected / got:** Got "HEADING HERE" on the screen (the text itself keeps its small letters: the PDF and the outline show "Heading here"). After Enter the next paragraph is "Body" again, which is right.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · With OWN-08 (the same formatting on every terminal, marked Later by the owner). The level of a heading stands on the last line. A blank line above would not be in the file and would mislead.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-057 · Write · win · low
**What:** Shift+F2 shows the headings as an outline and Enter jumps to the one chosen.  
**Steps:** report.gw: Shift+F2, Down, Down, Enter.  
**Expected / got:** Got "- The Garden in Its First Year / Summary / The Beds / Water / Hours of Work / The Accounts / Next Year"; Enter put the cursor on the heading, which then stood on the bottom row of the window with none of its text in view. The hint "Outline: Tab, arrows, 1-4; Enter: text" is in another form than all other hints.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · The outline leads to each heading. t_wr_struc (test_outline) guards it. After the jump the heading should stand at the top of the window; that is a small repair in src/write/wroutl.c for later.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-058 · Write · win · low
**What:** Alt+B starts bullets, Enter makes the next one, Enter on an empty bullet ends the list and returns to Body. (was UX-055)  
**Steps:** Write: Alt+B, three lines, Enter Enter.  
**Expected / got:** As in Word. Bullets are shown as "*" on the screen (also on a UTF-8 xterm) and as real bullets in the PDF.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Lists work as in Word. t_ed_edit guards the paragraphs and t_wr_style the styles; no test was found for the whole sequence of this entry.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-059 · Write · win · medium
**What:** Copy and paste between documents keeps headings, the table and the footnote; pasting into Calc puts the cells of a table into cells and turns "80 %" into the number 80%.  
**Steps:** report.gw: select the last twelve paragraphs with Shift+Up, Ctrl+C ("Copied"); Ctrl+N, Ctrl+V. Calc: new workbook, paste.  
**Expected / got:** Got the same paragraphs with their styles in the new document; in Calc "Item | Cost | Share", "Tank | 1200 | 80%".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Copying keeps styles, tables and footnotes. t_clip_use (test_text, test_cells, test_looks) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-060 · Write · win · low
**What:** Tools > Word Count gives words, characters with and without spaces, sentences, paragraphs, and a reading ease and school grade.  
**Steps:** letter2.gw: Alt+F10, "word count", Enter.  
**Expected / got:** "Words 806 ... Reading ease 77.8  School grade 5.3".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · A complete word count. t_wr_count guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-061 · Write · win · low
**What:** Page Setup has paper, portrait or landscape, four margins in mm, in or pt, header and footer in three parts with a legend of the codes ("&p page  &P pages  &d date  &t title  && for &"), and the number of the first page.  
**Steps:** Alt+F10, "page setup", Enter.  
**Expected / got:** All on one screen; the default footer "&p" in the centre explains the page number in the PDF.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Page Setup on one screen. t_wr_struc (test_settings) guards parts of it; no test was found for the legend of the codes.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-062 · Write · win · low
**What:** A document opens where it was left: same paragraph and column.  
**Steps:** chars.gw: leave with the cursor in the last line, quit, start, open.  
**Expected / got:** "Par  12 Ln  1 Col 35", the cursor at the same place.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · A document opens where it was left. No test was found that guards it; one should be added to t_wr.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-063 · Write · observation · low
**What:** Tools > Filter Through, Thesaurus, Style Checker, Comments, Suggestions, Versions, Mail Merge, sections, pictures, contents and index exist in the menus; I did not try them. The sample report.gw carries suggested changes ("some 640about 650" with a bar at the right margin), shown white on red for the old and green on black for the new text, which is clear on colour.  
**Steps:** Open samples/report.gw.  
**Expected / got:** Noted for completeness.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Nothing to repair here. Put these commands at the head of the list for the next review.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Calc

### UX2-064 · Calc · win · medium
**What:** Calc behaves like a spreadsheet should from the first key: type and Enter goes down, Tab goes right, formulas begin with "=", function names may be in small letters, "12.5%" and "1,234.50" are understood as numbers with their format, "=B4*10%" works, columns widen by themselves to fit what is typed, F2 edits, and the line above the sheet shows the formula of the cell.  
**Steps:** Desk: click [Calc]. Type a title, a header row and four rows "Rent 1200 1200 1200 =SUM(B4:D4) =E4/$E$8".  
**Expected / got:** Got 3600 and 0.6515837 and so on; "=sum(b6:d6)" gave 410.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Calc is a spreadsheet from the first key. t_calc_ui (test_typing, test_type_ahead) and t_calc_ops (t_entry, t_widen) guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-065 · Calc · win · low
**What:** While cells are selected the last line shows the range, its size and the sum: "F4:F8         5x1  Sum 2". (was UX-071, OWN-09)  
**Steps:** Calc: Shift+Up four times in a column of numbers; Ctrl+G, "A3:D7", Enter (Go To takes a range and selects it).  
**Expected / got:** "A3:D7         5x4  Sum 5,525".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · The range, its size and its sum. t_calc_ui (test_last_line) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-066 · Calc · win · medium
**What:** Format > Number... (Alt+1) is a list of formats with the code and a live example of the cell's own value.  
**Steps:** Select F4:F8, Alt+1, click "0.00%", Enter.  
**Expected / got:** "Code: 0.00%   Example: 65.16%" before I confirmed; the column then showed 65.16%, 25.25%, 7.42%, 2.17%, 100.00%.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Number formats with a live example. t_calc_ui (test_dialogs) and t_formnum guard the dialog and the formats.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-067 · Calc · complaint · medium
**What:** A date is understood only in the form 2027-03-15. "15/3/2027", "3/15/2027" and "15 Mar 2027" go into the cell as text, without a word, although Settings has a "Date order: month/day/year" and the calendar and the address book understand "12 Jan" and "17 May 1980". (was UX-084, OWN-24)  
**Steps:** Calc: in one row type 2027-03-15 Tab 15/3/2027 Tab 3/15/2027 Tab "15 Mar 2027" Tab =TODAY() Enter; below "=B10+30".  
**Expected / got:** Expected at least the form of my Date order setting to become a date. Got the first right-aligned as a date and "=B10+30" = 2027-04-14 (good), the three others left-aligned as text; a formula on them would give an error later.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Take the same forms of dates everywhere in the suite.  
**Recommendation:** Already done · no work · Not as described. Tried today: 3/15/2027 and 15 Mar 2027 become dates, right-aligned, and ISNUMBER says TRUE. Only 15/3/2027 stays text, because the order was month/day; with the other setting it is the other way round (fm_date_parse(), src/form/fmdate.c, there since 488fde6). A day over 12 could be read as a day in any order: small, later.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-068 · Calc · win · medium
**What:** While a formula is typed a small box names the arguments of the function, and a formula with a mistake is not accepted but explained, with the cursor still in it. (was OWN-25, UX-069)  
**Steps:** Calc: type "=SUM(" and wait; Enter.  
**Expected / got:** Got a box "SUM(number, ...)" / "number: a number, or cells" under the cell, and on Enter "A parenthesis is missing, or there is one too many" with the cell still in EDIT.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · The helper names the arguments, and a wrong formula is explained. t_calc_fhelp guards it. It will open a little later by the owner's decision (b4a0172).  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-069 · Calc · win · high
**What:** A chart takes three keys: select the cells, Alt+F1, Enter. The dialog has found by itself that the first row and the first column are names; the chart opens in a window of its own with axis, bars in three patterns and a legend; Enter changes it, Esc goes back to the sheet; it is saved with the workbook and printed under the sheet in the PDF. (was UX-073)  
**Steps:** Calc: Ctrl+G "A3:D7" Enter, Alt+F1, type a title, Enter.  
**Expected / got:** Got "Budget by month" with bars for Rent, Food, Travel, Phone and the legend "Jan  Feb  Mar"; last line "Esc Back to the sheet  Enter Change  Del Delete".  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** The chart window is not in the Alt+0 list and not in the Window menu; Data > Charts... brings it back.  
**Recommendation:** Keep · no work · A chart in three keys. t_calc_chart and t_chart guard it. The chart window is in the list of Alt+0 now ("1 Chart 1 of Sheet1").  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-070 · Calc · win · medium
**What:** Data > Sort... knows the selected range, has a box "The first row has titles: leave it", three keys with "descending", says "Sorted   Ctrl+Z Undo" afterwards, and the formulas in the moved rows still point to their own rows.  
**Steps:** Ctrl+G "A3:F7" Enter; Alt+D, Enter; Tab, "E", Enter.  
**Expected / got:** Got the rows in the order Phone, Travel, Food, Rent; E4 still "=SUM(B4:D4)".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Sorting keeps formulas right and can be undone. t_calc_ops (t_sort) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-071 · Calc · complaint · low
**What:** Sort once refused with a message that does not say which field it means.  
**Steps:** Sort dialog with the range A3:F7: "Sort by" holds "A"; I moved with Tab and pressed Space, which (as far as I could reconstruct) ticked "descending" in a "then by" line whose column was empty; Enter.  
**Expected / got:** "Enter the letter of a column in the range." I looked at the first field, which held a valid "A", and did not understand. Unclear how I got there exactly: the focus in this dialog is hard to follow. Needs a second look by a human.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · The refused field is a "then by" that holds a blank: Space was typed into it. sort_proc() in src/calc/cadlg.c goes to that field but takes the blank for a letter. Skip fields that hold only blanks, and name the field in the message. The focus is right already.  
**Done:** test_sort_fields (t_calc_ui) · Fields with blanks only are passed over, and the message names the field: In "then by (second)" enter the letter of a column in the range. The dialog of subtotals has the same.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-072 · Calc · complaint · medium
**What:** Filtering takes two commands and gives no sign on the sheet. Data > Filter > Filter only answers "The list can be filtered now: go to a column and choose Filter by This Column"; then Data > Filter > By This Column... opens a dialog for one column. The header row gets no arrows or marks, before or after; that rows are hidden can be seen only from the gaps in the row numbers and the message "Shown: 4 of 5".  
**Steps:** Select A3:F7; Alt+D, Down, Enter, Enter. Go to B4; Alt+D, Down, Enter, Down, Enter; choose "greater than", value 100, Enter.  
**Expected / got:** Expected the Office way: one command, then a mark in each header cell that opens the choices. Got the right rows in the end (Travel, Food, Rent), and "All shown" after switching the filter off.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Mark the header cells of a list that can be filtered, and let Alt+Down on them open the dialog (Alt+Down is already "Choose from List...").  
**Recommendation:** Later · medium · Next round of work on Calc: one command that turns the list on and opens the dialog of the column, and a mark in the header cells. The mark needs a cell in the header that the title may fill (src/calc/cafilt.c, cawin.c). Alt+Down on a header is a good idea.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-073 · Calc · observation · low
**What:** The filter took the row below my selection into the list: I had selected A3:F7, the Total row 8 was filtered with it ("Shown: 4 of 5", and Total stayed visible because 1810 is greater than 100).  
**Steps:** As in UX2-072.  
**Expected / got:** Expected the list to be what I selected. A total row straight under the data is common.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Confirmed: A1:B4 was selected, and row 5 was filtered and hidden as well. ca_filter_apply() in src/calc/cahide.c adds filled rows below, which is meant for rows that are typed later. Do not add those that were there when the user made the selection himself. It hides a row he had left out.  
**Done:** test_filter_sel (t_calc_rui) · If the user selected the list and the row right below was filled, the list does not grow downwards, now or with Filter Again; the sheet keeps that as %filterend 1. Else rows typed below later belong to it as before.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-074 · Calc · observation · low
**What:** In the filter dialog the cursor starts in the value field, to the right of the condition ("equal to v"); the condition, which one has to choose first, is reached with Shift+Tab.  
**Steps:** Data > Filter > By This Column...  
**Expected / got:** Expected the focus on the first field of the dialog. Together with UX2-008 it took me three tries to set "greater than".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · With UX2-072: begin on the condition. It is the first field of DLG_CA_FILTER (src/res/calc.grc), but the dialog puts the focus on the value (src/calc/cafilt.c).  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-075 · Calc · defect · medium
**What:** Cells copied from Calc and pasted into Write become a table (good), but numbers arrive with all their digits and not as the sheet shows them: the share column formatted 0.00% is pasted as 0.02171945701357466.  
**Steps:** Calc: Ctrl+G "A3:F8" Enter, Ctrl+C. Ctrl+O "report.gw"; Ctrl+End, Enter, Ctrl+V.  
**Expected / got:** Expected 2.17%, 7.42%, ... as on the sheet and in the PDF and CSV exports. Got a last column "0.02171945 / 701357466" broken over two lines in every cell.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Already done · no work · Fixed in 1f3de5e: numbers arrive in Write as the sheet shows them. t_clip_use (test_looks) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-076 · Calc · observation · low
**What:** After filling a row with Tab, Enter goes down in the last column, not back to the column where the row was begun.  
**Steps:** Type Item Tab Jan Tab Feb Tab Mar Tab Total Tab Share Enter.  
**Expected / got:** Expected A4 as in Excel; got F4. Home brings one back.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Next round of work on Calc: after Tab, Enter goes back to the column where the row was begun (src/calc/cawin.c or caedit.c). It should be a habit of the modern key map only.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-077 · Calc · win · low
**What:** Export offers CSV, TSV, PDF, PostScript, PCL, line printer pages and 1-2-3 (WK1), with the character set and "Hidden rows, too" for CSV; the CSV has the values as shown ("2.17%", "1,234.50" in quotes).  
**Steps:** Alt+F, e, Enter.  
**Expected / got:** "Phone,40,40,40,120,2.17%". The dialog notes "This sheet is written, not the others."  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · All the formats one needs, and CSV as shown. t_calc_imp, t_calc_123 and t_calc_rui guard parts of it; the formatted CSV was not found in a test by name.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-078 · Calc · observation · low
**What:** Not tried: several sheets, names, validation, conditional formats, subtotals, crosstab, goal seek, protection, notes, array formulas, the 1-2-3 slash menu, links into Write.  
**Steps:** -  
**Expected / got:** Noted for completeness.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Nothing to repair here. Put these parts at the head of the list for the next review.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Show

### UX2-079 · Show · complaint · medium
**What:** Show starts with an empty window containing only "#" and the last line "F1 Help  F6 Slide  F9 List  Slide 1/1     Title                  INS". Nothing says that this is an outline, that the first line is the title of a slide and that Enter goes on to bullets. One must press F1.  
**Steps:** Desk: s, Enter.  
**Expected / got:** Expected a title slide with "Click to add title" or one line of instruction on the last line. The help page is short and good once opened.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Put "Type the title, Enter for bullets, F6 shows the slide" on the last line while the deck is empty.  
**Recommendation:** Do now · small · While the deck is empty, say "Type the title, Enter for bullets" on the last line with the keys (STR_SH_HINT, shown in src/show/shwin.c). Text on the slide itself would need to be told from the user's own.  
**Done:** test_outline (t_show) · While the deck is empty: "Type the title, Enter for bullets  F1 Help  F6 Slide  F9 List"; slide and layout are left out to make room.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-080 · Show · defect · low
**What:** The help page of Show says "Ctrl+M     new slide (Esc I)". On a terminal Ctrl+M is Enter, so the key does what Enter does; the menu gives the working key: Slides > New, Alt+I.  
**Steps:** Show: F1. Alt+S.  
**Expected / got:** Help and menu disagree; the menu is right.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Let the help say Alt+I (src/res/help/show.txt). Ctrl+M is Enter on most terminals. Best written so that the help takes the key from the key map, as the menus do.  
**Done:** grc_test.py · With UX2-138: the pages of Show say Alt+I, and that Ctrl+M works on a PC and some terminals.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-081 · Show · observation · low
**What:** The help says Enter on an empty bullet goes a level up "and then a new slide". Doing it left me on the new slide with an empty title and the cursor in a bullet under it, not in the title.  
**Steps:** Show: title, Enter, two lines, Tab, a sub-line, Enter, Enter, Enter, type "Costs".  
**Expected / got:** Expected "# Costs". Got "#" / "  * Costs" with "Slide 2/2  Bullets" on the last line; I had to go up to type the title. Alt+I puts the cursor in the title and is the better way.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Next round of work on Show: a new slide made by Enter begins in its title, as with Alt+I (src/show/shedit.c). Nothing is lost today.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-082 · Show · observation · low
**What:** In the outline the lines under the title of the first slide (the title slide) have no bullet sign, those of other slides have "  *"; titles are marked only by "#" and are not bold or coloured.  
**Steps:** Three slides as above.  
**Expected / got:** "# Garden Plan 2027 / Three tanks instead of two / Twenty-six beds /   * six new along the north wall / # Costs /   * Tank 1200".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Next round of work on Show: titles in bold, which every terminal has (src/show/shwin.c). The lines of a title slide have no bullets on the slide either, so the outline is right there.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-083 · Show · win · medium
**What:** F6 shows the slide as the audience will see it, with the title in large letters built from blocks, and F9 a list of slides beside a small picture; F5 presents on the whole screen.  
**Steps:** mydeck.gs: F6, F9, F5.  
**Expected / got:** Got "GARDEN PLAN / 2027" five rows high, the sub-lines centred under it, on other slides the title, a rule and the bullets, "2/3" in the corner. Needs a human to judge the look of the block letters.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** The last line reads "F6 Slide  F9 List" in all three views; in the slide view it could say "F6 Outline".  
**Recommendation:** Keep · no work · The slide as the audience sees it. t_show (test_views), t_show_tty and t_show_print guard it. "F6 Outline" in the slide view is a small text for later.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-084 · Show · win · medium
**What:** Presenting is simple and safe: the first screen says "Space next  PgDn next slide  q end", bullets come one at a time with Space, a mouse click also goes on, after the last slide one is back in the editor. (was UX-098, UX-099)  
**Steps:** F5, Space five times, click, Space.  
**Expected / got:** As described; the hint line goes away with the first key.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** That bullets appear one by one is a surprise the first time; Format > Reveal Together seems to be the switch.  
**Recommendation:** Keep · no work · Presenting says its keys and comes back to the editor. t_show_tty and t_show_print guard the screens and pages; no test was found for the whole sequence with the mouse.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-085 · Show · win · low
**What:** Export to PDF gives one landscape A4 page for each slide, and the dialog offers "Pages: Slides" with other choices.  
**Steps:** Alt+F, e, Enter.  
**Expected / got:** Three pages, "Costs" in large bold type with the three bullets and the number 2 in the corner.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · One page for each slide. t_show_print guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Notes

### UX2-086 · Notes · win · high
**What:** Notes does links between notes better than most programs I know: Ctrl+K opens a list of the notes to link to (typing narrows it), the link stands in the text as [[Tank quotes]] in cyan, Alt+O follows it, Alt+I lists the notes that link to this one, and a link to a note that does not exist yet can be made. (was UX-077)  
**Steps:** Notes: Ctrl+N "Tank quotes", text; Ctrl+N "Meeting 12 Jan", type "See ", Ctrl+K, choose Tank quotes, Enter; Alt+O; Alt+I.  
**Expected / got:** Got the jump to "Tank quotes" and there, under Alt+I, "Meeting 12 Jan" as a note that points here.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Links between notes, with the way back. t_notes (test_links, test_insert_link, test_link_marks) guards them.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-087 · Notes · win · medium
**What:** Notes are saved by themselves; there is no Save to forget. The flag on the last line goes from "Saving" to "Saved", each note is a small Write file in ~/gus/notes/general.  
**Steps:** Type a note, press Esc to go to the list, look at the directory.  
**Expected / got:** tankquot.gw, meeting1.gw; they open in Write, too.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Notes save themselves. t_notes_save and t_notes (test_crash) guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-088 · Notes · win · medium
**What:** In the list of notes typing letters filters at once, and the last line says so ("Type to find  Enter Edit  Ctrl+N New  Del Delete  F4 Tags"); the pane on the right shows the note under the highlight. (was UX-080)  
**Steps:** Notes list: type "tank".  
**Expected / got:** "Find: tank_" above the list, which shrank from eight notes to "Third tank" and "Tank quotes"; the last line changed to "Bksp Last letter back  Enter Edit  Ctrl+A Show all".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · The list narrows while one types. t_notes (test_browse, test_filter) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-089 · Notes · observation · low
**What:** Notes sees only notebooks: directories under ~/gus/notes. Note files put straight into ~/gus/notes (as I did with the samples) are not shown and nothing says so; the File Manager had to move them into notes/general.  
**Steps:** Copy samples/notes/*.gw to ~/gus/notes. Open Notes.  
**Expected / got:** An empty notebook "general". After moving the files into notes/general they appeared.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Next round of work on Notes: when there are .gw files beside the notebooks, say so once ("3 files are not in a notebook"). src/notes/ntcmd.c lists the notebooks.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-090 · Notes · observation · low
**What:** The file of a note gets a name of at most eight letters made from the title: "Tank quotes" is tankquot.gw, "Ideas for spring" ideasfor.gw. Understandable for DOS; on the PC edition the file names in the File Manager and in Find in Files are harder to recognise than the titles.  
**Steps:** Look at ~/gus/notes/general in the File Manager.  
**Expected / got:** As described.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Reject · no work · The names must fit DOS, 8 letters and 3, because notebooks are carried between the editions on floppies. The list of notes shows the titles, and Enter on a hit of Find in Files opens the right note.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-091 · Notes · complaint · low
**What:** The list is ordered by the time of the last change and reorders itself as soon as a note is touched, so "one up, Enter" opens another note than a moment ago.  
**Steps:** Notes: open the second note, type a letter, Esc; Up, Enter.  
**Expected / got:** Expected the note that had been above. Got the one I had just left, which had moved to the top while the highlight stayed on the row.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Next round of work on Notes: when a changed note moves to the top, the highlight goes with it (src/notes/ntwin.c, nt_select()). The order by date stays; View can sort by title.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-092 · Notes · complaint · low
**What:** The Edit menu of Notes shows Cut, Copy and Paste without their keys, where Write shows Ctrl+X, Ctrl+C, Ctrl+V; the keys do work. (was UX-081)  
**Steps:** Notes, in a note: Alt+E.  
**Expected / got:** Expected the same menu as in Write.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Already done · no work · Not as described: tried again, with the cursor in a note the menu shows Ctrl+X, Ctrl+C, Ctrl+V and all the others (KC_NOTE, src/notes/ntwin.c). They are missing only while the list has the focus, where Ctrl+A and Ctrl+F mean other things. No test was found that looks at this menu.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-093 · Notes · observation · low
**What:** Shift+F9 (Tick) on an ordinary paragraph turns it into a check-list line "[ ] ..."; a second time ticks it. Handy, but it changes the paragraph without a message.  
**Steps:** Notes: cursor in a plain line, Shift+F9.  
**Expected / got:** The line got "[ ]" in front.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Reject · no work · The key is named Tick, the change is seen at once in the line with the cursor, and Ctrl+Z takes it back. A message would say what one sees.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-094 · Notes · defect · low
**What:** Ctrl+S in Notes answers with a message in which the name was not filled in. (was UX-081)  
**Steps:** Notes, in the list or in a note: Ctrl+S.  
**Expected / got:** Expected "Saved Tank quotes" or "Notes are saved by themselves". Got on the last line: "Saved %s".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Confirmed today: "Saved %s". The title is not handed to STR_NT_SAVED (src/notes/ntcmd.c, src/res/notes.grc). Say "Saved Tank quotes".  
**Done:** test_wheel (t_notes) · "Saved Tank quotes".  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-095 · Notes · win · low
**What:** Alt+! from any program takes one line and files it as a note, without leaving what one is doing.  
**Steps:** In another program: Alt+!, type "Ring the county office on Monday", Enter.  
**Expected / got:** "Added to the notebook general" on the last line; the note was in the list afterwards.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · One line becomes a note from anywhere. t_notes (test_capture) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Cards

### UX2-096 · Cards · complaint · medium
**What:** In the form for a contact the fields cannot be seen: an empty field has the same blue as the dialog around it, so the form is a column of labels with nothing beside them, and the length of a field and where to click is guesswork. The same is true of other dialogs (Find, Save As), but the contact form has nineteen fields in two columns. (was OWN-12)  
**Steps:** Cards: Ctrl+N.  
**Expected / got:** Expected fields shown as boxes, underlines or another ground. Got "Last name", "First name", "Company" ... "Web page" and "Street" ... "Anniversary" on plain blue; only the field with the cursor can be found, by the cursor. Needs a human to judge on a real screen; in the cell dump field and ground are both ESC[37;44m.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Draw empty fields with a different ground or with dots.  
**Recommendation:** Already done · no work · Not as described. In the reviewer's own log and today the dialog is black on grey (ESC[30;47m) and the fields are white on blue (ESC[37;44m), so they show as blue bars. Without colour they are underlined. t_tui_dlg (test_contrast) and t_tui_color guard it. A human should confirm it on a real screen.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-097 · Cards · win · low
**What:** A birthday typed as "17 May 1980" is understood and stored as 1980-05-17. (was UX-084)  
**Steps:** New contact, Birthday: "17 May 1980", Enter.  
**Expected / got:** As described; compare UX2-067.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Written-out dates are understood. t_tui_date guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-098 · Cards · win · medium
**What:** Import and export of contacts work with the files other programs use: a vCard with one person and a CSV with a header line and two people came in with all fields in the right places, and export writes VCF, CSV and a PDF list.  
**Steps:** Make zoe.vcf and people.csv by hand outside the program. Cards: File > Import..., choose each. File > Export..., vCard.  
**Expected / got:** "Added: 1", "Added: 2"; contacts.vcf had all the people with name, company, telephone, e-mail and birthday.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · vCard and CSV go in and out with all fields. t_cards_io (test_vcard_read and others) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-099 · Cards · win · medium
**What:** Ctrl+F filters the list while one types, through all fields, and says how to get everything back. (was UX-087)  
**Steps:** Cards: Ctrl+F, "mill".  
**Expected / got:** "Find: mill" and "Ctrl+A shows all" in the line above the list, one card left (Okafor, of Millbrook School: found by the company), "1 of 4" and "Esc Show all" on the last line.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · The list filters through all fields and says the way back. t_cards (test_find) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-100 · Cards · complaint · medium
**What:** Del removes a contact at once, without a question. The message offers the way back ("Deleted Ada Miller   Ctrl+Z Undo"), and Ctrl+Z restores the card, but then the highlight is not on the restored card, so pressing Del again for another reason deletes a different person. (was UX-010, UX-095)  
**Steps:** Cards: highlight a card, Del, Ctrl+Z, Del.  
**Expected / got:** Expected either a question first (the last-line hint says just "Del Delete"), or the highlight back on the restored card. Got a second card deleted that I had not looked at; Ctrl+Z restored it too. No data lost, but only because I read the last line.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** After undo put the highlight on what came back.  
**Recommendation:** Already done · no work · Fixed in aedb45e for Cards, Plan, Cal and Show: after Undo the highlight is on what came back. t_cards, t_plan_ui, t_cal and t_show (test_back in each) guard it. Del without a question stays: the message names the way back.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-101 · Cards · observation · low
**What:** At 80 columns the list has the columns Last name, Company and Phone beside a pane with the whole card, and the telephone number is cut with ">" ("+44 117 496 >", "+49 30 12345>").  
**Steps:** Cards with four contacts.  
**Expected / got:** A telephone list is the main use of this view; the number is complete only in the pane on the right, for one card at a time.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Next round of work on Cards: give the telephone number its full width and let the company give way (src/cards/cdmain.c sets the columns). At 80 columns there is no room for both.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-102 · Cards · win · low
**What:** Cards, Cal and Plan save every change by themselves and say so ("Saving", then "Saved" at the right end of the last line); Ctrl+Z still works afterwards, and Ctrl+S is harmless ("Saved plan.grf"). (was UX-023)  
**Steps:** Add a contact; look at the last line and at cards.grf.  
**Expected / got:** As described.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Changes are saved by themselves, and the last line says so. t_cards (test_saves_itself) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-103 · Cards · observation · low
**What:** Not tried: groups, duplicates, fields of one's own, letters to a selection (mail merge), labels.  
**Steps:** -  
**Expected / got:** Noted for completeness.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Nothing to repair here. Put these parts at the head of the list for the next review.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Cal

### UX2-104 · Cal · win · medium
**What:** The dialog for a new event is complete and forgiving: the date may be typed as "12 Jan", the end follows when the start is changed, a "..." button opens a small month to pick from (with the mouse, too), repeating and reminder are lists with sensible entries (every week, every month, 5 minutes before ...).  
**Steps:** Cal: Ctrl+N, "Committee meeting", Tab, type "12 Jan" into the date, Tab, "19:00"; choose a repeat and a reminder from their lists; Enter.  
**Expected / got:** The date field turned "12 Jan" into 2027-01-12 and the end time moved to 20:00; the event appeared in the month as "*19 Commit".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · A forgiving dialog for events. t_cal_tty (test_dialogs), t_tui_date and t_cal_dates guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-105 · Cal · complaint · medium
**What:** In the month view at 80 columns an event is nine characters: a letter or star, the hour and what is left of the title: "c18 Seed s", "*19 Commit", "t Order th". What the first sign means (c = this calendar? * = repeating? t = a task from Plan) I had to guess; there is no legend and the minutes are dropped. (was UX-090)  
**Steps:** Cal with the sample calendar and my events, month view.  
**Expected / got:** Expected either fewer events a cell with longer titles, or a legend on the last line. At 132 columns the cells are twice as wide ("*17:05 Call the p") and it reads well. The day view (Enter on a day) shows everything.  
**Terminal:** colour xterm 80x24 and 132x43  
**Suggestion:** Explain the signs once, on the last line or in the View menu.  
**Recommendation:** Do now · small · The main part is done: on small screens the month now shows how full each day is, and the events of the chosen day with hours and titles in a strip below (05ff243; t_cal_tty, test_strip). Left: say in src/res/help/cal.txt what the sign before an event means. It is the mark of its calendar: * for your own, else its first letter unless you chose another (src/cal/clindex.c). The help explains * as today only.  
**Done:** src/res/help/cal.txt · The help explains the mark of the calendar before an event, the hour after it, and where to change the mark.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-106 · Cal · complaint · medium
**What:** A reminder is a bell and one line on the last line that is gone after a few seconds. If one is not looking at the screen at that moment it is missed; afterwards it can be found only in View > Notifications on the Desk.  
**Steps:** Cal: new event "Second reminder" at 17:08 with a reminder at the start; go on working in another window.  
**Expected / got:** Expected a box that stays until a key is pressed, as for other things that need an answer. Got the bell and "2027-01-01 17:08-18:08  Second reminder" for less than five seconds.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Keep a reminder up until it is acknowledged (this is the case where a modal box is right, compare UX2-007).  
**Recommendation:** Do now · small · A reminder stays on the last line until a key is pressed after it could be read. tui_status_hold() keeps it 2 seconds only; the message about unknown characters (1dabc98) stays until a key already. The change is in ring() (src/app/appremind.c) and src/tui/tui_stat.c. No box: it would swallow what is being typed (UX2-007).  
**Done:** test_stay (t_tui_loop), test_remind (t_cal_io) · A reminder stays until a key that comes after two seconds at least and after a pause of a second in the typing; that key does what it always does. Typing on, an open menu and time do not take it away. Over a dialog it takes the place of the keys on the last line; in an open menu it waits until that is closed. After another message it comes again, and several come one after the other, in any program.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-107 · Cal · win · medium
**What:** The programs know of each other: the calendar shows the tasks of the plan on their due days, the Desk shows today's events and the tasks due, a quick note goes to Notes.  
**Steps:** Plan: a task due 2027-01-15. Cal: look at 15 January. Desk.  
**Expected / got:** "t Order th" in the cell of the 15th; "Today  17:05-18:05  Call the plumber" on the Desk.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Calendar, plan and Desk know of each other. t_cal (test_other) and t_plan_ui (test_reminders) guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-108 · Cal · observation · low
**What:** Cal, Cards and Plan open one fixed file each in the documents directory (calendar.grf, cards.grf, plan.grf) without asking. Good for a beginner: there is nothing to open. That there can be other calendars (File > Open) is not suggested anywhere on the screen.  
**Steps:** Desk: open Cal.  
**Expected / got:** The title bar says "Calendar", not the file name.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Reject · no work · One calendar without a question is what a beginner needs. File > Open and the help tell of others.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-109 · Cal · observation · low
**What:** Not tried: week and agenda views beyond a look, several calendars, import and export of .ics, attendees and invitations, changing one event of a series.  
**Steps:** -  
**Expected / got:** Noted for completeness.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Nothing to repair here. Put these parts at the head of the list for the next review.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Plan

### UX2-110 · Plan · win · medium
**What:** One list of tasks, four ways to look at it, on the keys 1 to 4, and the line above the list says so all the time: "1 List 2 Outline 3 Board 4 Chart". The board has the columns To do (7), Doing (3), Waiting (1), Done (2); the list has a pane with all fields of the task under the highlight, where a late task reads "Due 2026-10-13 (80 days late)".  
**Steps:** Plan with the sample: 1, 2, 3, 4.  
**Expected / got:** As described; the last line "Ctrl+N New  Enter Edit  Space Done  1-4 View            11 of 13     Saved".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · One list, four views, always named. t_plan_ui (test_board, test_chart, test_outline) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-111 · Plan · win · medium
**What:** A task can be typed in one line with its date, project, priority and tag, and the last line shows the form while one types. (was UX-094)  
**Steps:** Plan: Ctrl+N, "Order the third tank /01-15 @Garden !high #water", Enter.  
**Expected / got:** The task appeared with due date 2027-01-15, project Garden, priority high.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · A task in one line with date, list, priority and tag. t_plan_ui (test_add) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-112 · Plan · complaint · low
**What:** The chart shows the weeks around today (from two weeks back). Everything of the sample plan lay further in the past, so the chart was a list of titles beside an empty field with the line for today; nothing says that there are bars to the left.  
**Steps:** Plan with the sample (dates in October 2026), key 4 on 2027-01-01.  
**Expected / got:** Got the header "12-21  12-28  01-04  01-11 ..." and no bars for the late tasks. Expected a mark "<" at the left edge of rows whose bar is outside, or the chart to start at the oldest open task.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Next round of work on Plan: a "<" at the left edge of a row whose bar lies before the chart, and ">" on the right (src/plan/plchart.c knows such days already). Two signs that every terminal has.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-113 · Plan · observation · low
**What:** "Depends On..." is a list of all tasks in which Enter ticks and unticks; to leave with the ticks one presses Esc, where in every other dialog Esc throws the changes away and Enter keeps them. The dependency is then drawn in the chart as an arrow from the end of one bar to the start of the next, which is clear.  
**Steps:** Plan: on "Fit the tank", Task > Depends On..., Down to "Order the third tank", Enter; Tab, Tab, Enter (which unticked it again); Enter; Esc. Key 4.  
**Expected / got:** Got, after the second try, "└─────>◆" from the first task to the second.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** A Close button that says so, or the usual OK / Cancel.  
**Recommendation:** Already done · no work · The dialog has a button "Close" beside "Toggle" (DLG_PL_PICK, src/res/plan.grc, since 48374d8), and Esc is the same as Close. OK and Cancel would need a copy of all links until the end.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-114 · Plan · win · low
**What:** Late tasks stand out in the list: another colour than tasks that are not due yet (bright yellow against the ordinary text colour) on the colour screen, bold on the monochrome terminal; the pane on the right says "(80 days late)" and the Desk "(late)".  
**Steps:** Plan with the sample and two new tasks due in January, on 2027-01-01.  
**Expected / got:** As described. A human should judge whether yellow reads as "late": the column titles have the same yellow.  
**Terminal:** colour xterm 80x24 and vt100 monochrome 80x24  
**Recommendation:** Keep · no work · Late tasks stand out, also without colour. t_plan_tty guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-115 · Plan · observation · low
**What:** Not tried: time log, repeating tasks, sub-tasks in the outline beyond a look, moving a card on the board with the mouse, export.  
**Steps:** -  
**Expected / got:** Noted for completeness.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Nothing to repair here. Put these parts at the head of the list for the next review.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Term

### UX2-116 · Term · win · low
**What:** Term offers "This machine" beside the serial lines and gives a working shell in a window; the last line says plainly where the keys go: "F10 Menu  Other keys are sent                          Connected".  
**Steps:** Desk: Term; Enter on "This machine"; type `echo $TERM`, `ls`.  
**Expected / got:** "vt102"; ls in columns; F10 opened the menu of Term, everything else went to the shell.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · A working shell beside the serial lines. t_teemu and t_term guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-117 · Term · observation · low
**What:** Because all other keys are sent, the habit keys do nothing for GUS inside Term: Alt+letter, Ctrl+Q, Esc go to the shell. Only F10 leads out. The last line says so, but my fingers did not read it: Esc followed by a letter, meant for a menu, ran in the shell's line editor.  
**Steps:** Term: Esc, then f.  
**Expected / got:** The shell moved a word forward. Not a fault; worth a sentence in the first screen of Term.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · With the next work on Term: a sentence in the dialog Connections, "In the terminal only F10 is for GUS". It must name the key of the terminal: PF1 on a VT100.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-118 · Term · complaint · medium
**What:** The local shell runs with my UTF-8 locale, but Term shows what it prints as single bytes: accented letters and the euro sign come out as two or three wrong characters.  
**Steps:** Term, This machine: `echo "über 5 €"`.  
**Expected / got:** Expected "über 5 €" (all three characters are in the program's repertoire). Got "Ã¼ber 5 â‚¬". File names with accents in `ls` look the same way.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** For "This machine" either translate UTF-8 or start the shell in a one-byte locale.  
**Recommendation:** Later · medium · After the character steps 6 and 7 (characters.md, question 9: a setting for each connection, later). Tried again: it is so, and a typed "ü" goes out as one byte, which the shell does not know. The change is in te_emu_feed() (src/term/teemu.c) and in what is sent (src/term/tmwin.c), with the tables that exist. A one-byte locale for the shell may not be installed. "This machine" could come first.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-119 · Term · observation · low
**What:** The list of connections ends with a line about entries that are hidden, which I misread at first as an error about "line 2". (was UX-100)  
**Steps:** Desk: Term.  
**Expected / got:** "Connections:  This machine" and at the bottom "2 not shown: the line is not there on this computer". It means that two connections are left out because this computer lacks their serial line. "2 connections are not shown: ..." would be clear. No real serial line was available, so dialling, transfers and scripts were not tried.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Say "2 connections are not shown: this computer does not have their lines" (STR_TM_HIDDEN, src/res/term.grc).  
**Done:** tm_list_vt100, test_hidden (t_term) · "2 connections are not shown: this computer does not have their lines", and "1 connection is not shown ... its line"; the dialog is 7 columns wider for it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Files

### UX2-120 · Files · win · medium
**What:** The File Manager (Alt+A from anywhere) is the two-pane kind: Tab changes the pane, the function keys along the last line copy, move, rename, make a directory and delete, Space or * tags several files, and the target of a copy is offered as the directory of the other pane.  
**Steps:** Alt+A; go to gus/notes; tag four files with Space; F5, Enter.  
**Expected / got:** "Copied: 4 files, to /home/.../notes/general".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · The File Manager many know. t_desk_files (test_copy_move, test_shape) and t_desk_pane guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-121 · Files · observation · low
**What:** Both panes start in the home directory, not in the documents directory ~/gus where everything the suite makes is kept.  
**Steps:** Alt+A after a fresh start.  
**Expected / got:** Expected one pane in ~/gus. Two keys more each time.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · With the next work on the Files window: the right pane begins in the documents directory (fill_panes() in src/desk/dkfiles.c takes the home directory). The setting home.dir moves the left one today.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-122 · Files · observation · low
**What:** Copying a selection that contains the target directory stops with a clear sentence, after having copied the files before it; the files after it are not copied and the message does not say that the job is half done. (was UX-103)  
**Steps:** In gus/notes tag everything (*), F5 with the target notes/general.  
**Expected / got:** "general cannot be put into itself." The notes sorted before "general" were copied, the rest not.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Skip the directory and go on, then say "Copied: 4, left out: general".  
**Recommendation:** Do now · small · Leave out the directory, go on, and say "Copied: 4 files. Left out: general". Today src/desk/dkops.c stops at STR_TREE_SELF with the job half done and does not say so. t_desk_files (test_trees) needs the new message.  
**Done:** t_desk_files (test_trees) · With several entries the directory is left out, the others are copied or moved, and the message at the end says "Copied: 4 files. Left out: general". Alone it still gets the box.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-123 · Files · complaint · medium
**What:** F8 asks "Move X to the trash?" and moves the file to ~/gus/trash, which is kinder than deleting. But I found no command to look into the trash, to put a file back or to empty it: no entry in the File menu of the File Manager (New, Open, View, Copy, Move, Rename, Document Title, Make Directory, Delete, Properties, Take Over Lock, Pack and Exchange, Tag ...), and the palette finds nothing for "trash" ("Found:" stays empty). One has to know the directory and move the file back by hand; and the trash only grows.  
**Steps:** File Manager: on ideasfor.gw press F8, Enter. Then look through the menus; Alt+F10, "trash".  
**Expected / got:** Expected "Trash" as a place with Restore and Empty. Got the file in ~/gus/trash/ideasfor.gw, found with the File Manager itself.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** An entry "Trash..." in the File menu would be enough.  
**Recommendation:** Do now · small · An entry "Trash" in the File menu of the File Manager that shows the trash directory in a pane (src/res/desk.grc, src/desk/dkfiles.c). The trash has an index with the origin of each file (app_trash(), src/app/appfile.c), so Restore and Empty can follow as a second step of medium size.  
**Done:** t_desk_files (test_change) · Trash in the File menu of the File Manager, and in the command palette of every program, shows the deleted files.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-124 · Files · observation · low
**What:** F3 shows a file as it is on the disk. For a Write document that is the source with its marks ("%gus write 1", "@p ...", "\b{...}") under the heading "Write document, 171 bytes"; for a cards or plan file, lines of numbers. Enter opens the document in its program, which is what one usually wants. The keys of the viewer ("w Wrap  h Hexadecimal  Ctrl+W Close") come onto the last line only after the previous message has timed out.  
**Steps:** File Manager: F3 on letter.gw.  
**Expected / got:** Expected to read the letter as text. Understandable as it is, since the format is readable; but a reader of a letter does not want "@p".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · medium · With the next work on the viewer: F3 on a document shows its text, and a key shows the source. src/desk/dkview.c reads bytes only; the text would come from the import code, which on DOS is in an overlay.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-125 · Files · win · low
**What:** Rename (F2) and move (F6) take plain names: the old name is selected in the field so typing replaces it, and F6 accepts a directory name relative to the pane.  
**Steps:** F2, "h2o.gw", Enter. F6, "archive", Enter (after F7 "archive").  
**Expected / got:** notes/archive/h2o.gw.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Plain names in Rename and Move. t_desk_files (test_copy_move, test_change) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-126 · Files · win · high
**What:** Find in Files (Alt+\) searches the text of all documents in the documents directory, lists the hits with file and line in a window, and Enter opens the document in its program with the cursor on the hit and the word selected.  
**Steps:** Alt+\, "tank", Enter; Down to a hit in report.gw; Enter.  
**Expected / got:** "29 found, 24 files read"; Write opened report.gw at the paragraph with "tank" selected.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Hits in calendar, cards and plan files are shown as the raw record ("0000004096 Build the third..."); the title alone would read better.  
**Recommendation:** Keep · no work · Search in all documents, with a jump to the place. t_find_desk (test_flow, test_many) and t_find guard it. Titles in place of raw records for hits in calendars, cards and plans are of medium size, for later (src/find/fnscan.c).  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Settings

### UX2-127 · Settings · win · medium
**What:** All settings are in one dialog of one screen (Alt+C from anywhere), in three groups: Screen and keys, Printing, You. The theme changes the moment it is chosen, before OK. (was UX-037)  
**Steps:** Alt+C; Theme: Space, Down, Enter.  
**Expected / got:** The whole screen behind the dialog went to the chosen theme at once.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · All settings in one dialog, and themes at once. t_desk_home (test_settings, test_settings_more) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-128 · Settings · observation · medium
**What:** Five themes: Automatic, Monochrome, Blue, Dark, Plain. Blue is the classic white on blue. "Dark" does not set a dark ground: it writes the text in the terminal's own default colours, so on an xterm with a white background it is a light theme, and its divider lines are dark grey on black. Needs a human to look at all five on a dark and on a light terminal.  
**Steps:** Alt+C, Theme: Dark.  
**Expected / got:** Text cells without any colour (ESC[m), dividers ESC[90;40m.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Needs human eyes on a light terminal first. "Dark" writes the text in the colours of the terminal (src/tui/tui_theme.c); a name such as "Terminal's own" may be more honest.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-129 · Settings · win · medium
**What:** The key map can be Modern, Classic, WordStar or 1-2-3, and after a change the menus show the keys of the chosen map, so the menus stay a true crib. `gus keys --list classic` prints the whole map.  
**Steps:** Alt+C, Key map: Classic, OK. Write: Alt+F.  
**Expected / got:** Save was shown with Ctrl+W, Exit with Alt+X; Ctrl+S and Ctrl+Q no longer saved or quit. WordStar and 1-2-3 were looked at only through `gus keys --list`.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** A beginner who changes the map by accident loses Ctrl+S; "Save is Ctrl+W in this key map" on the last line would spare him.  
**Recommendation:** Keep · no work · The menus follow the key map. tools/keycheck.py and t_tui_keys guard it. A word about the other key for Ctrl+S is a good small addition for later.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-130 · Settings · complaint · low
**What:** "Date order: month/day/year" is a setting, but I could not find what it changes: Calc does not read 3/15/2027 as a date with it (UX2-067), and all dates on the screen stay in the form 2027-01-01.  
**Steps:** Alt+C; read the field; F1.  
**Expected / got:** Expected dates shown and read in that order.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Already done · no work · The setting works: it gives the order in which 3/4/2027 is read, in Calc (src/calc/cacalc.c) and in all date fields (src/app/appmain.c, tui_date_dmy). The help says so (desk.txt, kit.txt). Dates are shown as 2027-01-01, which has one meaning only. See UX2-067.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-131 · Settings · observation · low
**What:** Terminal type says "(from the next start)" beside it, which is honest; the other fields work at once.  
**Steps:** Alt+C.  
**Expected / got:** As described.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · An honest remark. t_desk_home (test_golden) holds the dialog.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-132 · Settings · observation · medium
**What:** "Lines only" in Terminal type is a mode without windows that prints what a screen reader needs, one line for each thing: "Window: GUS Desk", "Recent documents", "report.gw  The Garden in Its First Year  ~/gus, 1 of 6", dialogs as "Terminal type: Automatic, 1 of 7". I got into it by accident (UX2-008); once in, it worked, and Alt+C led back. As a sighted user I cannot judge it; that it exists and is consistent is a win for those who need it. It does not say at the start what it is or how to leave.  
**Steps:** Alt+C, Terminal type: Lines only, OK, restart.  
**Expected / got:** As described.  
**Terminal:** colour xterm 80x24, Terminal type "Lines only"  
**Recommendation:** Do now · small · At the start say once what the mode is and how to leave it: "Lines only, for screen readers. Settings (Alt+C), Terminal type, changes it" (src/tui/tui_lin.c, src/app/appmain.c). Goes with UX2-008, which was the way in by accident. On a VT100 the key is Esc C.  
**Done:** t_lin_desk (test_note) · Line mode that comes from the setting begins with "Lines only, for screen readers. Settings (Alt+C), Terminal type, changes it" (Esc C on a VT100), at each start. Asked for with gus --linear or GUSTERM it does not say it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Help

### UX2-133 · Help · win · high
**What:** F1 gives the page for where one is: the program, the view (preview, chart window, slide view) or the dialog. The pages are short, start with what the thing is for, and list the keys in a table with a column for the PC and one for the VT100. (was UX-044, UX-046)  
**Steps:** F1 in Write, in the preview, in Calc's chart window, in the Print dialog, in Show.  
**Expected / got:** A fitting page each time. The Show page taught me the outline in one minute.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · F1 knows the place. t_tui_help (test_context) guards it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-134 · Help · complaint · medium
**What:** In a help page the links cannot be told from the text until the cursor is on one: on the contents page "Write", "Calc" ... are cyan on black (so there one sees them), but inside the pages of running text I could not see which words would lead on, and pressed Tab to find out. The last line says "Tab Link  Enter Follow".  
**Steps:** F1 on the Desk; Down, Down, Enter.  
**Expected / got:** Expected links underlined or in brackets. Enter took me to the page "File Manager" because an unseen link was the first one. Needs a human to look at a page with links on colour and on monochrome.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Already done · no work · Tried again: links in the running text are yellow on black, while the text is black on cyan, and underlined without colour (TR_HELP_LINK, src/tui/tui_theme.c; the theme is that of the review). The chosen one is white on blue. t_tui_help (test_links) guards the keys. A human should confirm the look.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-135 · Help · win · medium
**What:** The index can be searched by typing, and it has entries by what people would look for, not only by the names of commands: "accents", "blind", "braille", "calculate", "close", "classic keys". (was UX-050)  
**Steps:** F1, i, type "foot", Enter.  
**Expected / got:** "Find: foot" in the line of the help window, the list moved and the highlight stood on "Footnotes, Fields and Templates"; Enter opened the page. Last line: "Letters Find  Tab Link  Enter Follow  Bksp Back  Ctrl+W Close".  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** The highlight landed on row 18 of 24, with the entries before it filling the screen: my eye looked at the top row first and read "Exporting a File".  
**Recommendation:** Keep · no work · The index has the words of the user. t_tui_help (test_index) guards it. The highlight could stand at the top of the list after a search: small, later (src/tui/tui_help.c).  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-136 · Help · observation · low
**What:** The last line of the help window names keys differently at different times: "Tab Link  Enter Follow  B Back  C Contents  I Index  L Close" on a page, "Letters Find  Tab Link  Enter Follow  Bksp Back  Ctrl+W Close" in the index. Esc also closes help, which is what I pressed every time, and it is not on the line. (was UX-045, UX-047)  
**Steps:** F1; i.  
**Expected / got:** Expected "Esc Close".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Say "Esc Close" on both lines where one Esc is enough (STR_HELP_KEYS and STR_HELP_KEYS_INDEX, src/res/dialogs.grc). On a VT100 Esc begins a key, so there the line stays as it is.  
**Done:** t_tui_help (test_links) · The last line of help says "Esc Close" on every page; on a VT100, where one Esc waits for a key, it stays "L Close".  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-137 · Help · defect · low
**What:** The manual written with `gus help --export text` has every heading twice on its line and the program name doubled in the running head. (was UX-050)  
**Steps:** `gus help --export text -o help.txt`; read it.  
**Expected / got:** "  Keys of Write  Keys of Write", "  Tables and Charts from Calc  Tables and Charts from Calc", "GUS  GUS". It looks like bold made by overprinting, written out as two copies. The contents at the front also list four entries with nearly the same name ("Export and Import", "Import and Export") for different programs, with nothing to tell them apart.  
**Terminal:** the shell  
**Recommendation:** Do now · small · The reviewer is right: it is bold by overprinting, for line printers (overstrike() in src/print/pr_text.c). For a text file, switch it off (src/app/appmanb.c). In the contents, name the program with the entries that have the same name. t_man (test_text) must then check one heading on a line.  
**Done:** t_man (test_text) · A manual that is written to a text file prints nothing twice; one for a printer still does for bold. In the contents a page that stands with those of another program has its own behind it: Import and Export (Cards).  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-138 · Help · defect · low
**What:** Two places where the help says something the program does not do: printing "into a file" (the Print dialog has no such choice, see UX2-051), and Ctrl+M for a new slide (UX2-080). The key table of Write names "Ctrl+H" for Replace and "Ctrl+I" for italic in the PC column; on my xterm these were Backspace and Tab (see UX2-035), and the menus showed Ctrl+\ and Ctrl+T.  
**Steps:** F1 in Write, "Keys of Write"; type "abc", Ctrl+H.  
**Expected / got:** Ctrl+H deleted the "c".  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Correct the help: no printing "into a file" but File > Export, Alt+I for a new slide, and Ctrl+\ and Ctrl+T beside Ctrl+H and Ctrl+I, with a word that the latter work only on some terminals (src/res/help/write.txt, show.txt and the general page).  
**Done:** grc_test.py · Print no longer says "into a file"; Alt+I for a new slide; Ctrl+\ and Ctrl+T beside Ctrl+H and Ctrl+I in the key tables of Write and Calc, with a word on terminals.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Mouse

### UX2-139 · Mouse · win · high
**What:** The mouse works everywhere it should: menus open and choose by click, buttons, check boxes, radio buttons and lists in dialogs answer to a click, a double click in a file list opens, a click in another window brings it to the front and acts there at once, dragging the title bar moves a window, the "v" / "^" at the right of the title bar zooms and restores, a click on a program in the row of the Desk starts it, and the right button opens the context menu. (was OWN-01)  
**Steps:** On xterm with SGR mouse reports: the actions named, in the Desk, Write, Calc, Cards, Cal and the File Manager.  
**Expected / got:** All as expected. The program asks for the mouse at the start (modes 1002 and 1006) and gives it back at the end.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · The mouse works in menus, dialogs, lists and windows. t_tui_menu (test_mouse), t_tui_dlg (test_mouse) and t_tui_win (test_mouse) guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-140 · Mouse · complaint · medium
**What:** In Write a click puts the cursor and a drag selects, but a double click does not select the word (and a triple click not the paragraph).  
**Steps:** Write: double click on "delivery".  
**Expected / got:** Expected the word selected. Got the cursor in the word, last line without a range.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · A double click selects the word. The kit tells of a double click already (tui_twice, src/tui/tui_win.c), and the editor can move and select by words; ed_mouse() in src/edit/edmove.c must ask for it. The triple click can wait.  
**Done:** test_word (t_ed_edit) · A double click selects the word, without the blanks behind it, in Write, Show, Notes and the fields of records. Dragging on from it selects by character. A triple click is left for later.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-141 · Mouse · complaint · medium
**What:** The wheel in Write moves the cursor three lines, not the view: after reading further down with the wheel the cursor is wherever the wheel left it, and the place where one was typing is lost. The arrows of the scroll bar do the same by one line; a click in the track pages.  
**Steps:** Write, cursor in line 2 of a long letter: wheel down five notches; type a letter.  
**Expected / got:** Expected the text to scroll and the cursor to stay where it was (or at least to stay in view only when it must). Got the letter typed fifteen lines further down.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Let the wheel move the view and leave the cursor. ed_scroll() in src/edit/edrows.c does this already, and the last line can tell of a cursor off the screen (t_wr, test_fields_away). Take the wheel in ed_mouse() before the kit turns it into three arrow keys (src/tui/tui_win.c). Today typing goes to another place than meant.  
**Done:** test_wheel (t_ed_edit, t_notes), test_wheel (t_tui_win) · The wheel moves the view by three lines and the scroll bar by one or a page; the cursor stays in the text and is shown again by the next key.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-142 · Mouse · defect · medium
**What:** In Calc the wheel does nothing at all, a click on the arrows of the scroll bar does nothing, and a double click on a cell does not start editing.  
**Steps:** Calc with 20 rows: wheel down over the sheet; click the "v" at the bottom of the scroll bar; double click B4.  
**Expected / got:** Expected scrolling and EDIT. Got no change; the last line stayed "READY". Click, drag over a range, and clicks on the column letter or row number (which select the column or row) do work.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Do now · small · Three repairs in mouse() in src/calc/cawin.c: it swallows the wheel and does nothing with it, and it does not ask tui_twice. Wheel: move the view. Double click: F2. The arrows of the scroll bar should follow from the same repair; this was not tried again.  
**Done:** test_mouse (t_calc_ui), test_wheel (t_tui_win) · The wheel moves the view, a double click edits the cell like F2. The arrow at the lower end of the scroll bar did nothing in any window that fills the screen: it was taken for the corner that sizes the window.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-143 · Mouse · complaint · low
**What:** A window can be sized with the mouse only by dragging the one cell of its bottom right corner; the other edges and corners do nothing, and the corner is not marked. A double click on the title bar does nothing (I expected zoom).  
**Steps:** With two windows not zoomed: drag the right edge of one; drag its bottom edge; drag the bottom right corner.  
**Expected / got:** Only the corner worked.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Next round of work on the kit: a double click on the title zooms, and the edges size as the corner does (click_border(), src/tui/tui_win.c). Ctrl+F8 sizes from the keyboard.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-144 · Mouse · observation · low
**What:** The key hints on the last line ("F5 Copy", "Ctrl+N New") cannot be clicked, and the scroll bar thumb was not tried for dragging.  
**Steps:** File Manager: click on "F5 Copy" in the last line.  
**Expected / got:** Nothing. In a program whose last line is a row of commands, clicking them is the first thing a mouse user tries.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · medium · Next round of work on the kit: a click on a key hint presses that key. The last line is drawn from a text with marks (src/tui/tui_stat.c), so the places of the hints must be kept. It costs memory in the resident part on DOS.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-145 · Mouse · win · low
**What:** Drop-down fields open on a click on the field or its "v", and a click on an entry chooses it; the date picker of the calendar takes a click on a day.  
**Steps:** Alt+C: click on Theme, click "Blue". Cal, New Event: click "...", click a day.  
**Expected / got:** As expected.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Lists and the date picker take the mouse. t_tui_dlg (test_mouse) and t_tui_date guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## DOS

### UX2-146 · DOS · win · medium
**What:** The DOS edition (GUS.EXE, run under the emu2 emulator at 80x25) is the same program to the eye and the hand: the same Desk, menus, dialogs and keys, with the PC's own line characters: a double line for the title bar of the active window, real arrows in scroll bars and for submenus. (was UX-041, UX-042)  
**Steps:** GUS.EXE in C:\; Write: type, Ctrl+B, Ctrl+S "letter", F7, File > Export > PDF; Ctrl+O "C:\BUDGET.GC"; Alt+C; Ctrl+P; Alt+G; Alt+F4.  
**Expected / got:** Everything worked as on the PC terminal: "Saved letter.gw" in C:\GUSDATA, the spelling check with its dictionary ("The end of the document is reached. Go on from the beginning?"), "Exported letter.pdf", the sample workbook with its sums, the program ended with status 0. About a tenth of the review time was spent here.  
**Terminal:** DOS edition under emu2, 80x25  
**Recommendation:** Keep · no work · DOS is the same program. make smoke-dos and t_tui_pc guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-147 · DOS · complaint · low
**What:** On the DOS colour screen italic and underlined text are both bright yellow, as on the xterm (UX2-036), and here there is no underline to fall back on.  
**Steps:** DOS Write: Ctrl+T "italic" Ctrl+T, Ctrl+U "under" Ctrl+U.  
**Expected / got:** Both words in the same colour.  
**Terminal:** DOS edition under emu2, 80x25  
**Recommendation:** Do now · small · The same repair as UX2-036: another pair of colours for underlined text in src/tui/tui_theme.c. In colour text mode a PC has no underline, so the colour must do it.  
**Done:** test_under (t_tui_color, runs on DOS) · The same colours on DOS: underlined is grey on black (white if bold), italic yellow on blue. In the theme mono on a colour screen both are still white on black.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-148 · DOS · observation · medium
**What:** Typed "ü" and "é" arrived; "€" and the dash "—" did not: a blank or nothing appeared. The emulator feeds keys from a UTF-8 terminal, so this may be the emulator and not GUS. Needs a human on a real DOS machine with a real keyboard: can the euro sign be typed (AltGr+E, Alt+0128), and is it shown?  
**Steps:** DOS Write: type "Müller café 5 € — end".  
**Expected / got:** "Müller café 5   end".  
**Terminal:** DOS edition under emu2, 80x25  
**Recommendation:** Later · small · Needs a real PC. Code pages 437 and 850 have neither the euro nor the long dash, so no keyboard driver can send them there; 858 has the euro. Compose (Ctrl+], then e and =) and Alt+F8 enter both everywhere. Add these two signs to the test of keyboards in docs/TESTING.md.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-149 · DOS · observation · low
**What:** Beside each document DOS keeps two more files with nearly the same name: letter.gw, letter.gwj, letter.gwl. On the PC edition the journal is a hidden file (.letter.gw.gj). In the Open dialog they are not shown, in a DIR listing or on a floppy they will raise questions.  
**Steps:** Save letter.gw; look at C:\GUSDATA.  
**Expected / got:** Three files. The document itself is UTF-8 text with CR LF line ends, so it can be carried between the editions as it is.  
**Terminal:** DOS edition under emu2, 80x25  
**Recommendation:** Reject · no work · DOS allows 8 letters and 3, so the journal and the lock need names of that kind. Making them hidden would be worse: COPY would leave out a journal that holds unsaved work, and nobody would know.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-150 · DOS · observation · low
**What:** The Settings dialog on DOS leaves out the two rows that make no sense there (Esc key, Flow control) and shows an empty row in their place; the Print dialog of Calc offers PostScript, PCL and Plain text, that of Write also Epson FX and LQ.  
**Steps:** DOS: Alt+C. Calc: Ctrl+P. Write: Ctrl+P.  
**Expected / got:** Expected the same printer drivers in every program: a budget is what people print on a dot-matrix printer.  
**Terminal:** DOS edition under emu2, 80x25  
**Recommendation:** Later · small · Next round of work on printing: Epson FX and LQ in the dialog of Calc (src/res/calc.grc, src/calc/caprint.c); the driver exists (src/print/pr_escp.c). The empty row in Settings on DOS goes with it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-151 · DOS · observation · low
**What:** On DOS the Desk shows the user as "user", and documents opened from outside the data directory with their directory ("BUDGET.GC      C:\").  
**Steps:** DOS: open C:\BUDGET.GC; Alt+G.  
**Expected / got:** As described. Not tried on DOS: the mouse, printing to LPT1, Term on a COM port, a real machine with 640 K and its speed.  
**Terminal:** DOS edition under emu2, 80x25  
**Recommendation:** Reject · no work · DOS has no users, so there is no name to ask for. The name can be given in Settings, and the directory beside a document from elsewhere is useful.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Monochrome

### UX2-152 · Monochrome · win · high
**What:** On a terminal without Alt and function keys (TERM=vt100) the program says so on the first screen and changes every hint to keys that exist there: "No Alt key here: press Esc, then the key. PF1 is the menu, PF2 is help." (was UX-038, UX-039)  
**Steps:** TERM=vt100 gus.  
**Expected / got:** The last lines then read "PF2 Help" where the PC says "F1 Help", "Esc 8 Delete" in Cards, "Esc | Slide" in Show, "Space next  + next slide  q end" when presenting; the menus show "Find Next   Esc /", "Save   Esc -". I could do a letter, a sheet and a presentation without ever wondering which key.  
**Terminal:** vt100, monochrome, 80x24  
**Recommendation:** Keep · no work · Each hint names a key that the terminal has. t_tui_keys, t_tui_menu (test_vt_keys) and t_tui_dlg (test_vt_keys) guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-153 · Monochrome · complaint · medium
**What:** On the VT100 one attribute has three meanings. Italic is shown underlined; underlined text is shown underlined; and a letter that stands in for one the terminal cannot show (the "u" in "Muller" for "ü") is underlined too. In a letter with an underlined heading and a German name one cannot tell which is which. (was UX-009, OWN-14)  
**Steps:** TERM=vt100, Write: open letter2.gw (with italic "very", underlined "replacement parts" and "Dear Ms Müller").  
**Expected / got:** Expected three looks, for instance italic as underline, underline as underline plus bold, stand-ins in reverse or left unmarked when "Mark look-alikes" is off. Got ESC[4m for all three. Bold is bold (ESC[1m), a field is bold and underlined.  
**Terminal:** vt100, monochrome, 80x24  
**Suggestion:** "Mark look-alikes" in Settings switches the third use off; the default could be off for letters whose base letter is obvious.  
**Recommendation:** Later · medium · With OWN-08, which the owner marked Later. A VT100 has bold, underline, blink and reverse only, and reverse is the selection. Italic is best moved, for instance to bold with underline; the mark of stand-ins stays underlined by the owner's decision (characters.md, question 3), and Settings can switch it off. In underlined text a stand-in has no underline already.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-154 · Monochrome · win · medium
**What:** Dialogs and menus are fully usable without colour: the selection and the focused button are in reverse video, the default button is bold with "<<  OK  >>", menus have a shadow of half-tone cells, a ticked menu entry has a diamond, check boxes and radio buttons are [X] and (*).  
**Steps:** TERM=vt100: PF1, move through the menus; Ctrl+O; Esc c (Settings).  
**Expected / got:** Nothing depended on colour to be understood, with one exception: UX2-155.  
**Terminal:** vt100, monochrome, 80x24  
**Recommendation:** Keep · no work · Everything can be used without colour. The vt100 screens of tests/screens and t_tui_dlg (test_golden) guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-155 · Monochrome · complaint · low
**What:** A menu entry that cannot be used now is dark grey on the colour screen. In monochrome the only difference is that its hot letter is not bold: "Paste" when the clipboard is empty looks like "Copy" at a glance.  
**Steps:** TERM=vt100, Write with nothing selected: PF1, Right (Edit).  
**Expected / got:** Expected disabled entries in brackets or dimmed. One finds out by pressing Enter and getting a bell.  
**Terminal:** vt100, monochrome, 80x24  
**Recommendation:** Later · small · With UX2-153: a VT100 cannot dim. A sign in the left column of the menu, where the tick stands, would show that an entry is off (src/tui/tui_menu.c). Brackets would move the text.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-156 · Monochrome · observation · low
**What:** On the VT100, Esc followed by a key is Alt and that key, with no time limit, and the last line says so while the program waits: "Esc: now a key   Esc once more: leave". A stray Esc that one does not notice changes the meaning of the next key, however much later it comes: Esc and then Ctrl+O did not open the Open dialog; in Calc, Esc and then "o" did something to the row instead of typing an "o". The first screen explains the rule and the last line shows the state, so this is as good as it can be without a time limit; it still bit me twice because I was not looking at the last line. (was UX-040, UX-007)  
**Steps:** TERM=vt100, Cal: Esc, wait, read the last line, type "g" (goes Home, as Alt+G).  
**Expected / got:** As described.  
**Terminal:** vt100, monochrome, 80x24  
**Recommendation:** Reject · no work · Decided (keys.md): on a VT100 Esc and a key is Alt and that key, with no time limit, because a limit fails on slow lines. The last line shows the state, and a second Esc ends it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-157 · Monochrome · win · medium
**What:** The chart of Calc is readable without colour: the three series are drawn as solid, half-tone and hatched bars and the legend shows the same patterns.  
**Steps:** TERM=vt100, mybudget.gc: Data > Charts..., Enter.  
**Expected / got:** Bars "█", "▒" and "/" side by side.  
**Terminal:** vt100, monochrome, 80x24  
**Recommendation:** Keep · no work · The bars differ by pattern. t_calc_chart (test_tty) and calc_chart_vt100.scr guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-158 · Monochrome · win · medium
**What:** Calendar, Show and Plan keep their meaning in monochrome: the chosen day in reverse, late tasks in bold, the block-letter titles of slides unchanged, presenting with Space and "+".  
**Steps:** TERM=vt100: Cal, Show (F-key replaced by "Esc |"), Plan.  
**Expected / got:** As described. Line drawing uses the VT100's own graphics set, so frames are real lines.  
**Terminal:** vt100, monochrome, 80x24  
**Recommendation:** Keep · no work · Calendar, Show and Plan keep their meaning without colour. t_cal_tty, t_show_tty and t_plan_tty guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## Characters

### UX2-159 · Characters · defect · high
**What:** Characters outside the program's repertoire (Windows-1252: Western European letters, the euro, typographic quotes and dashes) vanish when typed or pasted: no bell, no message, no stand-in. Greek, Polish, Czech, Turkish, Cyrillic, Japanese letters and emoji are simply not there afterwards. A name like "Łódź" becomes "ód" and the user may not notice before the letter is sent. (was UX-009)  
**Steps:** Write on a UTF-8 xterm: type "naïve € — “quotes” Ω ß æ ñ Łódź 日本語 😀 end" (the terminal sends UTF-8).  
**Expected / got:** Expected, if the program cannot keep a character, a bell and a message on the last line ("Ω cannot be kept"), or a visible stand-in such as "?". Got "naïve € — “quotes”  ß æ ñ ód   end" and an unchanged last line. The same happens with text pasted into the terminal.  
**Terminal:** colour xterm 80x24, UTF-8  
**Suggestion:** Ring the bell and say which character was dropped; longer term, at least keep the character in the file even when the screen cannot show it.  
**Recommendation:** Already done · no work · The silent loss is fixed: 1dabc98 (t_tui_loop, test_no_char; t_scr_key, t_ioch). Since then a character that GUS does not have rings the bell and is named on the last line until a key is pressed, and in a pasted text it is kept as {u+0141}. More is a choice for the owner: see the options below.  
**Done 2027-01-02:** a typed character that GUS does not have is kept as `{u+0141}`, one character for the cursor, Backspace, words and Find, and goes out as itself in UTF-8 exports and PDF; the last line names it ("L stroke is kept as {u+0141}: GUS cannot show it yet"); the plan for showing it is docs/characters.md (t_tui_loop, test_no_char; t_ed_edit, test_tag; t_ioch, test_tags_out).  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

#### Options for UX2-159

**What the program does today, and why.** In memory a text has one byte for each character. These 218 characters are the "GUS set", which is code page 1252: Western Europe, the euro, curly quotes and long dashes. Files are UTF-8. The owner decided both on 2027-01-01 (docs/phase2a/characters.md, "Owner's answers", 1 and 2): the set "is enough for now", and nothing may drag a large amount of code onto the old platforms. The reasons are the 68010, where a key has 200,000 cycles and typing takes about 180,000 of them, and the 640 KB of DOS.

Since commit 1dabc98, after the review:

- A character typed by itself that GUS does not have: bell, and "GUS has no character for U+0141; it was not entered" until the next key. It is not stored.
- Characters that come together, as in a paste: they are kept as `{u+0141}`, and one message counts them. "Łódź" becomes `{u+0141}ód{u+017a}`. An import does the same.
- A .gw file from another editor: the character is kept as the mark `\c{u+0141}` and written back unchanged.

**What the screens can show.**

| Screen | Of the GUS set | Of the rest (Ł, ź, Ω, я, 日) |
| --- | --- | --- |
| UTF-8 terminal | everything | whatever its font has; 日 and emoji need two cells |
| VT320 | the Latin-1 letters; the rest as stand-ins | nothing |
| VT220 | most Western letters | nothing |
| VT100 | ASCII and ° ± · £; the rest as stand-ins | π and a few signs of mathematics |
| DOS, code page 437 | 42 letters of Latin-1 are missing | some Greek letters, among them Ω and α |
| DOS, code page 850 | all of Latin-1 | nothing |
| PDF and PostScript | everything | Greek, with the Symbol font that every printer has |

So for Polish, Czech or Russian only a UTF-8 terminal could ever show the letter. Everywhere else it can only be named.

**The options.** Sizes marked \* are the estimates of characters.md; the others are estimates made for this page. None is measured.

| Option | What the user gets | Cost on DOS | Cost on the CMMC-68 | Work |
| --- | --- | --- | --- | --- |
| (a) Tell him at once, store nothing | He knows, and must type something else. In a pasted text he would lose letters | none: built | none | done |
| (a+) The same, but a typed character is kept as `{u+0141}` too | Nothing is lost in any way of entering. One rule in place of two | none: a few lines in src/tui/tui_chars.c | none | small |
| (b) Store a substitute from a table: Łódź becomes Lodz | A text that reads well, but a name that is wrong, in the file and on paper, for good | a table of 1 to 2 KB, which can lie in an overlay | none on a key | small |
| (c) Named characters, `\c{u+0141}` or `\c{alpha}`, shown as one thing like a field (step 8 of the plan) | Nothing is lost. The text shows `{alpha}`, the cursor and Delete take it as one, and Greek prints. UTF-8 exports, RTF and vCard have the real character | 200 bytes resident\*, names and list in overlays | 0 cycles for ASCII text\* | large: 700 lines\* |
| (d) A wider set in memory, 16 bits or UTF-8 | All characters are ordinary ones | 16 bits: 3 KB or more resident\*, and twice the memory: 100 KB of text need 200 KB. UTF-8: 2 to 4 KB resident\* | every move and comparison touches more bytes: a key is likely over its budget\* | very large: text engine, screen, files of records, sorting, printing |

Notes on (c). The editor must treat the mark as one thing, in cursor movement and drawing. Find in the text finds the mark by its name, and a search for "Łódź" must be turned into that form first. The spelling check must skip a word that holds one. In cells, cards and events the tag stays plain text, and only the exports turn it into the character. On a UTF-8 terminal the real letter can be shown in its place later.

**The character steps that are still planned** (docs/TODO.md, "Characters"): step 6, UTF-8 in record files and workbooks (600 lines\*, 150 bytes resident on DOS\*); step 7, sorting, capitals and searching with accents (300 lines\*, 150 bytes\*); step 8, named characters, which is option (c). They were put off because steps 1 to 5 were enough for 0.2.0-alpha2. None of them widens the set in memory.

**Recommendation.**

1. **Now: (a+), small.** The loss is not silent any more. What is left is that a typed character is refused while a pasted one is kept. Keep both. The message then says "Kept as {u+0141}: GUS does not have this character", and Ctrl+Z takes it away. It is a small change of what the owner saw as planned ("nothing is inserted until step 8"), so he should say yes to it.
2. **Later: (c), as step 8, after steps 6 and 7,** in the release after Phase 3. It is the only option that loses nothing and costs nothing on a key. Its size on DOS is put to the owner before it is built, as he asked.
3. **Not (b)** as a rule of the program: it changes names without the user's will. As a choice in an export to ASCII, the letter without its accent is already used.
4. **Not (d)** on these machines. The files are UTF-8, so a later GUS for larger machines only can do it without changing a file.

### UX2-160 · Characters · win · medium
**What:** Within its repertoire the program is right everywhere I looked: ä ö ü ß é è ç ñ å ø æ, the euro, “ ” and — are kept when typed, shown on the UTF-8 xterm, stored as UTF-8 in the file, listed in Cards ("Brontë, Zoë", "Müller, Anna"), and printed in the PDF.  
**Steps:** Type them in Write, Cards and Calc; save; look at the files and the PDF.  
**Expected / got:** As described.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · Within its characters GUS is right from the keyboard to the PDF. t_chars, t_ioch, t_scr_chars and t_pr_chars guard it.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-161 · Characters · win · medium
**What:** With a non-UTF-8 locale (LANG=C) on the same xterm the program changes to one-byte output and takes one-byte input: "ü" and "é" typed as the bytes FC and E9 are stored as proper UTF-8 in the file, and the screen shows Latin-1; characters Latin-1 lacks get stand-ins ("E" for the euro, "-" for the dash, plain quotes).  
**Steps:** LANG=C TERM=xterm gus; open chars.gw; type bytes 0xFC 0xE9; save; look at the file.  
**Expected / got:** The file had "üé" in UTF-8. Whether "E" is the right stand-in for the euro ("5 E") is for a human to judge; "EUR" would be safer in a bill.  
**Terminal:** colour xterm 80x24, LANG=C  
**Recommendation:** Keep · no work · One-byte terminals work, and the file is UTF-8 all the same. t_scr_chars and t_ed_tty guard it. "E" for the euro stays, as a stand-in has one cell; it is marked and named on the last line.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-162 · Characters · observation · low
**What:** On the VT100 the stand-ins are single letters: "ß" is shown as "s" and "æ" as "a" (underlined, see UX2-153), so "Straße" reads "Strase" and "Cæsar" "Casar". The text in the file is untouched.  
**Steps:** TERM=vt100: open chars.gw.  
**Expected / got:** Expected "ss" and "ae" if width allowed; one cell for one character is the understandable reason.  
**Terminal:** vt100 monochrome 80x24  
**Recommendation:** Reject · no work · One character has one cell, by the owner's decision (characters.md, question 3). "ss" would move the line breaks and columns of the same document from one screen to the next. The stand-in is marked and named on the last line.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-163 · Characters · win · low
**What:** Alt+F8 opens a table of all characters the program knows, on two pages, to choose from with the arrows or the mouse, and it tells the two-key way to type them (Ctrl+] and two signs).  
**Steps:** Write: Alt+F8; Ctrl+PgDn; Esc.  
**Expected / got:** Two pages of characters with the cursor on one of them. The line that explains the two-key way is cut off at the edge (UX2-017).  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Keep · no work · All characters in one table, with the two signs for each. t_acc guards it. The cut line is in UX2-017.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**

### UX2-164 · Characters · observation · low
**What:** Two places show raw bytes or records rather than what the user wrote: Term with the local shell (UX2-118) and the lines of record files in Find in Files (UX2-126).  
**Steps:** See the entries named.  
**Expected / got:** Noted for completeness.  
**Terminal:** colour xterm 80x24, UTF-8  
**Recommendation:** Later · small · Nothing of its own: see UX2-118 for Term and UX2-126 for Find in Files.  
- [ ] Accept  - [ ] Reject  - [ ] Already known  - [ ] Do now  - [ ] Later
**Owner's note:**


## 5. Appendix: how the program was driven

A script of about 430 lines of Python (`build/ux2/driver/ux.py`, not part of the project) starts `gus` on a pseudo-terminal with a chosen TERM, size and locale, and stays as a small server on a Unix socket. It holds a terminal emulator of its own, just enough for what the program sends: cursor movement, erasing, scrolling regions, attributes and the 16 colours, the DEC line-drawing set, UTF-8 or one-byte input, answers to the "who are you" and "where is the cursor" questions, and a note of which mouse modes the program switched on.

A second command sends keys to the session and prints the screen:

```
ux.py start a --term xterm --cols 80 --rows 24      # HOME and TMPDIR point into build/ux2
k a C-o t:letter2.gw Enter                          # keys by name, t:text, x:hex bytes
k a -a F7                                           # -a: the screen as runs of cells with attributes
k a m:click:30:12  m:dbl:10:6  m:drag:5:8:40:8  m:wdn:20:10     # SGR mouse reports
k a size:132x43                                     # resize (SIGWINCH)
k a kill9                                           # SIGKILL, for the recovery test
ux.py start d --dos --rows 25                       # GUS.EXE under emu2 with a scratch drive C:
```

The screen comes back as numbered rows ("24| F1 Help   Pg ...") with the cursor position; with `-a` as lists like `45-54[fg4 bg7]'*17:05 Cal'`, which is how colours and underline were "seen". PDF files were turned into pictures with pdftoppm and looked at. Everything the script wrote lies under `build/ux2`.

## 6. Against the first review

Written last, after everything above, and only then was `docs/UX-OBSERVATIONS.md` read. One row for each item of the first review that the owner marked Accept (UX items) or Do now (his own OWN items): 94 rows. "Fixed as seen" means I met the new behaviour while working or in a short re-test at the end; it does not mean the tests named in the first review were run. "Not looked at" is said where it is true. The five accepted items of high severity (UX-008, UX-009, UX-012, OWN-15, OWN-19) were all re-tested.

Reading the first review led to three short re-tests that corrected entries above, and they are corrected in place rather than left wrong: UX2-008 (Alt+Down does open a list, and Down going on to the next field is the owner's decision in OWN-04; what remains is Home and End), UX2-049 (Right and Left do move the page; what remains is that nothing says so) and UX2-156 (the VT100 does show the pending Esc on the last line). One thing found during the re-tests is new and has no entry of its own: in Plan, as in Cards (UX2-100), after Ctrl+Z the highlight is not on the item that came back, and my next Del removed "Fit the new tank" instead (Ctrl+Z restored it).

| First review | Subject | Verdict now |
|---|---|---|
| UX-002 | The program row on the Desk gave only names | fixed as seen: the last line describes the highlighted program (UX2-024) |
| UX-003 | The "v" / "^" in the title line is not explained | not looked at (the help page); on the screen the mark is as before, I learned it by clicking |
| UX-004 | F10 did not drop a menu; Esc went one level at a time | fixed as seen (re-tested: F10 drops File, Esc closes all) |
| UX-006 | Position fields drawn over hints on the last line | fixed as seen: no overlap anywhere; what is left is that the layout differs by program (UX2-005) |
| UX-007 | Esc did not back out | fixed as seen on xterm (closes help, clears a filter, drops a selection); on VT100 the prefix stays, with its hint (UX2-156) |
| UX-008 | Ctrl+S froze the screen (high) | fixed as seen: Ctrl+S saved in every program on xterm all day; on VT100 the menu shows "Esc -" |
| UX-009 | Accented letters came out as question marks (high) | partly: everything in Windows-1252 is right on screen, in the file and in the PDF (UX2-160, UX2-161); characters outside it vanish silently (UX2-159); the underlined look-alike shares its look with italic and underline (UX2-153) |
| UX-010 | Tildes in "~Ctrl+Z~ takes it back" | fixed as seen: "Deleted X   Ctrl+Z Undo" |
| UX-012 | Unsaved new documents lost at a kill (high) | fixed as seen (re-tested with SIGKILL: UX2-001, UX2-030) |
| UX-015 | Paths on the Desk cut at the wrong end | fixed as seen: "~/gus"; the File Manager cuts on the left (">ome/chris/...") |
| UX-016 | Shift+Tab on the Desk did nothing | not looked at (one try, not conclusive) |
| UX-017 | Letters on the Desk did nothing | partly: a letter now moves to a program; with three programs on C it is a cycle from an unseen start (UX2-025) |
| UX-018 | "Tasks due (none)" although tasks were due | partly: "Due soon" lists tasks with dates; for a plan file copied in from outside it stayed "(none)" until Plan had been opened (UX2-027) |
| UX-021 | Home and File Manager in different menus | fixed as seen: in the Window menu of every program I opened; in Term the menu shows Alt+G and Alt+A although these keys go to the line there |
| UX-022 | Ctrl+N meant different things | fixed as seen in Notes, Cards, Cal, Plan; Ins not tried |
| UX-023 | Unclear when cards, events, tasks are saved | fixed as seen (UX2-102, UX2-087) |
| UX-024 | Copy said nothing in Write | fixed as seen: "Copied" |
| UX-025 | F11 differed between programs | not looked at |
| UX-026 | Save, italic, replace on unusual keys | partly: Ctrl+S, Ctrl+F, Ctrl+P and the rest are the usual ones; Ctrl+I and Ctrl+H were Tab and Backspace on my terminal, the menus say Ctrl+T and Ctrl+\, the help table says Ctrl+I and Ctrl+H (UX2-035, UX2-138) |
| UX-028 | Palette showed internal names and cut keys | fixed as seen (UX2-010) |
| UX-032 | Save As began in the wrong directory | fixed as seen: dialogs begin in ~/gus; the File Manager begins in the home directory (UX2-121) |
| UX-034 | No version inside the program | fixed as seen: on the Desk and in Help > About GUS |
| UX-035 | A ticked menu line had an "x" in the border | fixed as seen: a diamond in its own column |
| UX-037 | Settings had odd names (FPU card, linear, ps) | fixed as seen (UX2-127) |
| UX-038 | VT100: hints name keys the terminal has (kept) | still so (UX2-152); VT220 not tried |
| UX-039 | VT100: F1 is the menu, no word about it | fixed as seen: the first screen says it (UX2-152) |
| UX-040 | VT100 Calc: Esc and a slow key did nothing | fixed as seen, as far as I tried: the key after Esc is taken at any delay and the last line says "Esc: now a key   Esc once more: leave" (UX2-156) |
| UX-041 | DOS: long names shortened | not looked at (I used a short name) |
| UX-042 | DOS: forward slashes in paths | fixed as seen: "C:\GUSDATA" on the Desk |
| UX-043 | DOS: last line lagged behind typing | not looked at |
| UX-045 | Help window did not show its keys | fixed as seen; the line differs between a page and the index and leaves out Esc (UX2-136) |
| UX-046 | Contents listed no programs | fixed as seen: Contents begins with Write, Calc, Notes ... |
| UX-047 | Esc did not close help | fixed as seen |
| UX-048 | Help lines cut under the scroll bar | fixed as seen in the pages I read; texts cut elsewhere: UX2-017 |
| UX-049 | F1 on a dialog gave a general page | fixed as seen for dialogs (UX2-009); F1 on a menu line not tried |
| UX-050 | Index: one long list, same names twice | partly: typing finds an entry (UX2-135); the exported contents still have four entries called "Export and Import" / "Import and Export" (UX2-137) |
| UX-053 | Enter in a table cell | not looked at; the sentence about it in the New Table dialog is cut off (UX2-017) |
| UX-055 | Tab in a list did not lower the level | fixed as seen (re-tested: "* one" / "  - two") |
| UX-056 | Spelling dialog and word count (a win) | still so (UX2-041, UX2-060); new: UX2-040 |
| UX-057 | Last line of Write: cryptic letters, empty Pg | partly: style names and Changed / Saved are there; Pg is still empty or wrong until something counts pages (UX2-048) |
| UX-059 | Find Next with one hit said nothing | fixed as seen (re-tested: "No other place found") |
| UX-060 | "Also deleted text" in Find | not looked at |
| UX-062 | No PDF in the Print dialog | fixed as seen: "For a PDF file use File > Export" (UX2-051) |
| UX-063 | Preview cut on the right at 80 columns | partly: Right and Left move the page and "<" ">" mark the edges (re-tested); the page still opens cut and nothing names the keys (UX2-049) |
| UX-066 | Title cut in the title line | not looked at; on the Desk the title of report.gw is cut without a mark (UX2-024) |
| UX-067 | Esc did not end a selection | fixed as seen |
| UX-069 | Cursor put after "=" after a formula error | fixed as seen (re-tested: typing ")" mended the formula) |
| UX-071 | Selected range not shown | fixed as seen (UX2-065) |
| UX-073 | Chart command and chart hard to find again | fixed as seen for the last line of the chart window; the chart is still only under Data > Charts... (UX2-069) |
| UX-075 | Calc export dialog | fixed as seen (UX2-019, UX2-077) |
| UX-077 | No command to make a link in Notes | fixed as seen (UX2-086) |
| UX-079 | Links in a note not marked | fixed as seen on colour (cyan); monochrome not looked at |
| UX-080 | Notes search did not look into the text | fixed as seen (re-tested: "harlow" found the note that has it only in its text) |
| UX-081 | Notes menus without keys | partly: the Edit menu shows Cut, Copy, Paste without keys (UX2-092); Ctrl+S answers "Saved %s" (UX2-094) |
| UX-084 | Written-out dates refused in Cards | fixed as seen in Cards and Cal (UX2-097, UX2-104); cells of Calc do not take them (UX2-067) |
| UX-085 | Typing into a field added to the old text | fixed as seen (UX2-021) |
| UX-087 | No way back from a filtered card list | fixed as seen (UX2-099) |
| UX-090 | Small signs of Cal | partly: full hours have no ":00" ("*19 Commit"); what "*", "t" and "c" mean is still not said (UX2-105); "other..." not looked at |
| UX-091 | Letters are commands in Cal | fixed as seen: "d w m a View  t Today" on the last line |
| UX-094 | "/someday" went into the title silently | fixed as seen (re-tested: "No date: /someday is not a day") |
| UX-095 | Marking a task done said nothing | fixed as seen (re-tested: "Done: ...   Ctrl+Z Undo"); after the undo the highlight is on another task (see the note above the table) |
| UX-097 | Objects as raw lines in the outline of Show | not looked at |
| UX-098 | PgDn in a presentation showed titles only | not looked at beyond the hint "Space next  PgDn next slide  q end" |
| UX-099 | No way shown out of a presentation | fixed as seen (UX2-084); the file "presenting" not looked at |
| UX-100 | What Term is; lines that are not there | fixed as seen; the counting line reads oddly (UX2-119) |
| UX-103 | Directories could not be copied | not looked at, except the refusal to copy into itself, which stops the rest of the batch (UX2-122) |
| UX-104 | Message about a file open elsewhere | not looked at |
| UX-105 | Hexadecimal view sent raw bytes | not looked at |
| UX-106 | Viewed files in Recent | not looked at |
| UX-108 | Calculator hint cut | fixed as seen; other cut texts: UX2-017 |
| UX-109 | Characters table showed garbage | fixed as seen (UX2-163); the line that names the keys is itself cut (UX2-017) |
| OWN-01 | Second click on an open menu name | fixed as seen (re-tested) |
| OWN-02 | Submenus blink with the mouse | not looked at |
| OWN-03 | One click on a document type in New | not looked at (I used the keys) |
| OWN-04 | Down in Settings opened a list | fixed as seen: Down goes on, Space and Alt+Down open; Home and End still change a closed list (UX2-008) |
| OWN-06 | Esc in menus one level at a time | fixed as seen |
| OWN-07 | End of a selection not visible | fixed as seen in Write: the cell of the cursor has its own colour; Calc and monochrome not looked at |
| OWN-09 | Selection shows only one position | fixed as seen: "Col 37-42" |
| OWN-10 | New window on a document | not looked at |
| OWN-11 | Spelling marks in generated tables | not looked at |
| OWN-12 | Colours hard to read | needs a human; seen: "<<  OK  >>" on default buttons, but not in question boxes (UX2-016), and empty fields of forms cannot be told from the ground (UX2-096) |
| OWN-13 | Dialogs without hot letters | fixed as seen: every label in Settings has a red letter; not counted elsewhere |
| OWN-14 | Formatting shown only by colour | partly: letters on the last line and tags with Marks (UX2-044); italic and underline share one colour (UX2-036) and the letter is easy to miss (UX2-037) |
| OWN-15 | Hot keys differ between programs (high) | partly: the Ctrl keys mean the same in every program (seen in all of them); the Alt letters of menus do not, and Alt+V and Alt+C surprise (UX2-003, UX2-004) |
| OWN-16 | Moving windows without a mouse | fixed as seen (UX2-014) |
| OWN-17 | Export: no guidance on types; charts as pictures | fixed as seen for the list of types (UX2-019); a chart as a picture not tried |
| OWN-18 | Selected day highlighted on one digit | fixed as seen: the whole cell |
| OWN-19 | Term very slow (high) | fixed as seen (re-tested: `echo hi` and its answer were on the screen within 0.05 s) |
| OWN-20 | Ctrl+F4 on Konsole | fixed as seen for Ctrl+W; Konsole not tried |
| OWN-21 | History lists browsed folders | not looked at |
| OWN-22 | Closing the activity page is slow | not looked at |
| OWN-23 | PDF names only "GUS" | fixed as seen: Creator and Producer "GUS 0.2.0-alpha2-dev" |
| OWN-24 | Date plus number showed a day number | fixed as seen: "=B10+30" gave 2027-04-14 |
| OWN-25 | Formula helper | fixed as seen (UX2-068) |

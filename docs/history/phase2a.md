# Phase 2A and the first review of the interface

A record; nothing here is open. Phase 2A came between Phase 2 (released as 0.2.0-alpha1) and Phase 3. It added no program. It put right what the first review of the interface found, and it was released as 0.2.0-alpha2. This document takes the place of the plan (`phase2a.md`), of the first review with its 109 entries and the owner's 25 own notes (`UX-OBSERVATIONS.md`), and of a request to the NetBSD project (`phase2a/netbsd-request.md`). Git has the originals, up to commit b8447c4.

What came out of it and is in force today stands elsewhere:

| What | Where |
| --- | --- |
| The keys | [phase2a/keys.md](../phase2a/keys.md), held by `tools/keycheck.py` |
| The last line, the title line, Show Marks | [phase2a/lastline.md](../phase2a/lastline.md) |
| Characters outside ASCII | [phase2a/characters.md](../phase2a/characters.md); steps 6 to 8 are still to be built |
| The owner's decisions | [phase0/decisions.md](../phase0/decisions.md), from "Phase 2A" on |
| What was put off | [TODO.md](../TODO.md), "After 0.2.0-alpha2" |
| How a fresh user met the result | [UX-OBSERVATIONS-2.md](../UX-OBSERVATIONS-2.md); its section 6 goes through the entries below one by one |

Comments in the sources and tests name the entries by the numbers below (UX-nnn from the review, OWN-nn from the owner).

## Rules the owner set

They hold beyond the phase.

1. **The default keys are the modern ones.** Save, bold, italic and the rest are where Office and LibreOffice have them. The keys of 0.2.0-alpha1 stay as the key map `classic`.
2. **One set of keys in every program** for the common operations, and one wording on the last line in every program.
3. **Left closes one level of a menu, Esc closes the whole menu.**
4. **Formatting must be readable without colour.** What is shown must be consistent between terminals, since bold exists almost everywhere and the other styles do not.
5. **Characters outside ASCII needed an accepted proposal before any code.**
6. **The VT220 is supported too**, with its function keys.

Answers to the questions of the plan (2027-01-01):

- **Ctrl+I, Ctrl+H and Ctrl+M.** A plain terminal sends the same byte for Ctrl+I and Tab, for Ctrl+H and Backspace (many do), and for Ctrl+M and Enter. GUS asks the terminal to tell them apart where it can. Elsewhere, and always on a VT100 or VT220, italic and replace keep a second key that the menu shows.
- **Ctrl+W closes the window** in the modern map, as Ctrl+F4 does.
- **A Desk the user can arrange** is a later item.
- **Pictures of charts**: EPS and PDF from the print path, and a bitmap from the simplest rasteriser. Unix may offer more formats than DOS.
- **Flow control.** The owner declined a kernel interface that tells a program that its output was stopped. None was needed: GUS reads Ctrl+S and Ctrl+Q itself (decisions.md, "Flow control"). For Cal the image of the CMMC-68 got five zone files: UTC, Europe/Berlin, America/New_York, Asia/Tokyo and Australia/Sydney.

**The budget of Term**, set with OWN-19 and checked by `tools/rig/termspeed.py BUILDDIR --check` (medians, with a shell of the same host in it): the echo of a letter within 20 ms, Enter to the next prompt within 30 ms, 2,000 lines of output within 1 s, the menu within 150 ms while text pours in, at most 60 bytes to the outer terminal for a line of 27 characters that scrolls the window. What pours in is painted at most every 150 ms. Not measured on the CMMC-68.

## The owner's own notes

In the owner's words as far as possible. All were marked "Do now" but OWN-08 (Later).

| Note | Program | What the owner saw | What was done |
| --- | --- | --- | --- |
| OWN-01 | General | On xterm, clicking a menu name opens the menu, which is good. Clicking the same name again does not close it, as it does by convention. | A click on the name of the open menu closes it (t_tui_menu: test_xterm). |
| OWN-02 | Write | In Write, with the mouse, submenus close for a moment and open again. | Reproduced with the mouse reports of an xterm: a press on the line of an open submenu closed it and letting go opened it again; now it stays open (t_tui_menu: test_xterm). |
| OWN-03 | Desk | When making a new document, clicking on the document type does not start it; it takes a double click or Enter. | One click starts a document type; everywhere a click selects and a double click opens, and only in lists there for nothing but choosing does one click choose (t_tui_std: test_prompt; t_desk_home, t_desk_files, t_find_desk, t_notes, t_wr_struc, t_show). |
| OWN-04 | Desk | The Desk has unconventional keyboard controls. Pressing Down in Settings opens the settings menu instead of moving to the next item. | In every dialog the arrows go past a drop-down to the next item, and Space or Alt+Down opens it; Enter means OK there, too (t_tui_dlg: test_lists; t_desk_home: test_settings). |
| OWN-05 | | Withdrawn: it became a part of OWN-13 | |
| OWN-06 | General | "ESC backs out of submenus one at a time instead of backing out of the whole menu tree." | Left closes one level and Esc the whole menu, and the next key goes to the document (t_tui_menu: test_keys, test_vt_keys). |
| OWN-07 | Write | On xterm, the current letter of a highlighted block does not blink, so it is unclear where the selection ends. This may be the terminal; ANSI and VT100 have a blink attribute. | The cell of the cursor in a selection has a look of its own on every terminal, in Write and in Calc (`t_wr`: test_fields; golden `calc_sheet`). |
| OWN-08 | Write | Bold, italic and so on seemed to have no effect in the owner's xterm session. Perhaps not a defect: the palette there was non-standard, and with a better palette some of it shows. Bold certainly exists on VT100 and ANSI terminals. Note: "Bold is possible, but others aren't, so we need something consistent" | Later. Until then the letters on the last line and Show Marks say what it is (TODO.md) |
| OWN-09 | Write | Selecting several characters shows the character number of the head of the selection only. May be all right, may need tweaking. Note: "Or Col 12-25" | A selection shows as "Col 12-25", and the same way for lines, paragraphs and pages (`t_wr`: test_fields). |
| OWN-10 | General | "Making a new window on a document creates a window but it has the same content?" | The command is New View, a message says "New view of report.gw: a change shows in both", and the titles are numbered `:1` and `:2` (`t_wr`: test_windows; `t_tui_win`: test_caption). |
| OWN-11 | Write | The style guide is a document and shows spelling errors for the generated table. Not ideal; since it is a document it is hard to say whether exceptions are right. | Contents, index, fields, formulas, linked tables and the report of the style checker are skipped by the marks and by F7 (t_spellwr test_made). |
| OWN-12 | General | On xterm some colours and menu items are hard to read. For example the OK button in many dialogs is white on light grey, nearly impossible to see. Perhaps not a defect (palette). | Every pair of colours of every theme, also of text, cells, charts and slides, is checked against the colours of xterm, Konsole, the Linux console and the PC; what failed has other colours, and the button of Enter is marked `<<  OK  >>` as well as coloured (`t_tui_color`, and test_contrast in `t_tui_dlg`, `t_calc_ui` and `t_show`). |
| OWN-13 | General | Dialog boxes do not have hotkeys in most cases. | Every field and button of every dialog has a marked letter, and `tools/grc.py` refuses a dialog without (OK and Cancel excepted, which are Alt+O and Alt+C); without Alt it is F10 or PF1 and then the letter (`grc_test.py`, `t_tui_dlg`). |
| OWN-14 | Write | Scrolling through formatted text (which is coloured) should absolutely indicate somewhere what that formatting is, maybe just b, i, su, ss and so on: anything to be clear without memorising the colours. Note: "Pretty essential for mono displays" | The last line names the formatting at the cursor in letters (b i u t x su ss) beside the style, and Show Marks shows it in the text itself by tags in the same letters (`t_wr`: test_fields, test_marks; golden `write_marks_vt100`). |
| OWN-15 | General | Hotkeys seem different between the different apps. There should absolutely be one unified, conventional and expected set for common operations. | One key map, `modern`, is the default on every terminal: Ctrl+N, O, S, W, P, F, C, X, V, Z, Y and F1 mean the same in every program, and `tools/keycheck.py` (part of `make test`) holds the maps to the table in docs/phase2a/keys.md; the keys of before are the map `classic` (`t_keys`). |
| OWN-16 | General | It is not clear how windows are moved without a mouse. | Move and Size are in every Window menu and work for windows that fill the screen too, which is where they were always grey; the last line names the keys (t_tui_win: test_move_zoomed, golden screen tuimove_vt100). |
| OWN-17 | Calc | It should be possible to export charts as images, and there should be some guidance on that export without having to try and fail with an extension or read the help. Maybe a type field? Unix does not use extensions anyway. Probably good general advice. | Every export dialog has a list of types with plain names, and the name follows the type and the type the name; a chart of Calc or Show is written as PDF, EPS, BMP or PBM, on Unix also PCX and XBM (t_tui_std test_export, t_prpic, t_chart, t_calc_chart, t_show_chart). |
| OWN-18 | Cal | The calendar view highlights the first digit of the date. The whole selected line should be uniform. | The whole cell of the selected day is highlighted, in colour and mono, and the whole row in the other views in colour (t_cal, cal_month_vt100). |
| OWN-19 | Term | Term is very slow, even native on a very fast host, especially when pressing Enter. Be exceptionally careful with remote features that in any way involve a terminal. | The line wakes the program as soon as something comes, where it waited up to 0.3 s after each key (`t_term`: test_soon). |
| OWN-20 | Write | Close with Ctrl+F4 does nothing in an open Write window on Konsole. | Close is Ctrl+W, which every terminal sends, and the menu shows it; Ctrl+F4 as Konsole sends it is understood, too (`t_scr_key`, `t_keys`). |
| OWN-21 | Desk | Desk History shows a huge number of "file written; no history" on folders the owner browsed, perhaps because browsing touches their access time. Browsing files without explicit interaction should not appear there. | The list has only documents that somebody changed; what was listed, looked at or opened and left alone is not in it (`t_desk_more`: test_browsing). |
| OWN-22 | Desk | Closing the activity page is slow, even native on a fast machine. | Closing does not wait until the directories are read, and Esc stops the reading (`t_desk_more`: test_activity_stop). |
| OWN-23 | Printing | The PDF export gives just "GUS" as the generator (said on 2026-12-31, after the notes file). | Creator and Producer of a PDF file and %%Creator of PostScript and EPS are "GUS" and its version (t_print, t_prpic). |
| OWN-24 | Calc | One cell has `=TODAY()` formatted as a date. The next cell is that cell + 1. The result is shown as the day number instead of taking on the format of the cell it refers to. | A formula cell without a format of its own shows its result in the format that the formula implies (t_calc_kind, t_calc_file). |
| OWN-25 | Calc | Suggestion: some sort of popup formula helper. | A box under the entry line lists functions, names and sheets while one types, and then the arguments (t_calc_fhelp, calc_functions, calc_arguments). |

On OWN-06 the owner decided on 2026-12-31: by tradition Left closes one level and Esc closes the whole menu.

## The review: what was changed

The review was done by a language model without documentation on a build before 0.2.0-alpha2, on xterm, VT100 and DOS (emu2). The owner accepted 71 entries; all are closed, and the tests are named. UX-020 was rejected as written: the owner called it "more of a hotkey issue than anything else", and the letters of the Window menu were checked with the rest.

| Entry | Program | What was wrong | What was done |
| --- | --- | --- | --- |
| UX-002 | Desk | The program row on the Desk gave only names | The last line describes the highlighted entry ("Cards: names, addresses, telephone"), keys at the right (`t_links`, `test_home_gold`). |
| UX-003 | General | The "v" / "^" in the title line is not explained | The help page Windows explains the mark; the mark itself is unchanged. |
| UX-004 | General | F10 did not drop a menu; Esc went one level at a time | F10 drops the first menu at once, Left closes one level and Esc all of it, also alone on a VT100 (t_tui_menu: test_keys, test_vt_keys). |
| UX-006 | General | Position fields drawn over hints on the last line | The last line shows one thing at a time: a hint or a message has the whole line, and the fields leave out what matters least on a narrow screen (`t_tui_loop`: test_status, test_status_narrow). |
| UX-007 | General | Esc did not back out | Where there is Alt a lone Esc is never a prefix: it drops a selection, ends a search or filter and closes help; on a VT100 Esc Esc does that; the setting "Esc key" can change it (`t_tui_loop`, `t_ed_tty`). |
| UX-008 | General | Ctrl+S froze the screen (high) | Flow control is off on terminals that do not need it, so Ctrl+S saves; where it stays (setting "Flow control") Save is `Esc -`, and when a stopped screen goes on the last line says that Ctrl+S had stopped it and what Save is (`t_keys`, `make smoke`). |
| UX-009 | General | Accented letters came out as question marks (high) | GUS finds out what the terminal shows (or Settings says it), takes typed UTF-8 as characters, writes documents in UTF-8, and shows what the terminal lacks as an underlined look-alike with its name on the last line (`t_scr_chars`, `t_scr_key`, `t_ioch`, `make smoke`). |
| UX-010 | General | Tildes in "~Ctrl+Z~ takes it back" | A tilde marks a key in the text of the program only and never reaches the screen; the messages end in `Ctrl+Z Undo` (`t_tui_loop`, `t_cards`). |
| UX-012 | General | Unsaved new documents lost at a kill (high) | A document that was never saved keeps its journal in the settings directory; after a crash, a kill or a hangup the Desk says how many there are, and a list opens or discards them (`t_docstray`; `t_appdoc`: test_unsaved). |
| UX-015 | Desk | Paths on the Desk cut at the wrong end | Paths are cut on the left with `>` and the home directory is `~` on Unix (`t_desk_home`, `test_paths`). |
| UX-016 | Desk | Shift+Tab on the Desk did nothing | Shift+Tab goes to the section before, round the end as Tab does (t_desk_home: test_moving). |
| UX-017 | Desk | Letters on the Desk did nothing | A letter moves the highlight to the next entry of the launcher row that begins with it, Enter starts it, and a letter with no entry rings the bell (t_desk_home: test_moving). Replaced in 0.3.0 by one marked letter for each entry (UX2-025). |
| UX-018 | Desk | "Tasks due (none)" although tasks were due | "Due soon" shows tasks with their dates for the next 7 days, or as many as Settings says; Mail is hidden until a program provides it (`t_links`, `test_home`). |
| UX-021 | General | Home and File Manager in different menus | Home and File Manager are in the Window menu of every program; the View menu of the Desk lists all programs (`grc_test.py`). |
| UX-022 | General | Ctrl+N meant different things | Ctrl+N and Ins make a new item in Notes, Cards, Cal and Plan alike (`t_keys`). |
| UX-023 | General | Unclear when cards, events, tasks are saved | Cards, Cal and Plan save by themselves after each change, in idle slices through the document service; the last line says `!` or "file not written" when the file cannot be written, in Notes too (`t_docpow`, `t_recpow`, `t_cards`, `t_notes_save`). |
| UX-024 | General | Copy said nothing in Write | Copy says `Copied` in every program (`t_ed_edit`, `t_calc_ui`). |
| UX-025 | General | F11 differed between programs | F11 (`Esc *`) opens the page of today everywhere; New Chart in Calc is Alt+F1 and Alt+B (`t_keys`). |
| UX-026 | General | Save, italic, replace on unusual keys | The map `modern` has Ctrl+S, Ctrl+I, Ctrl+H, F5 and the other usual keys, with a second key where a terminal cannot send the first; the old set is the map `classic`, and the Keys page of the help names both (`t_keys`, `t_tui_keys`). |
| UX-028 | General | Palette showed internal names and cut keys | The palette shows names and whole keys, no internal names (`t_tui_std`). |
| UX-032 | General | Save As began in the wrong directory | File dialogs begin in GUS's documents directory if GUS was started in the home directory without a file; started in another directory they begin there, as a Unix user expects. The setting `home.dir` goes before both. Later they begin in the directory used last in the session (`t_app`). |
| UX-034 | General | No version inside the program | Help > About GUS, and the version in the first line of the Desk (`t_desk_home`, `test_about`). |
| UX-035 | General | A ticked menu line had an "x" in the border | A ticked line has a diamond in a column of its own, `*` where there are only ASCII characters; linear mode still says on and off (t_tui_menu: test_keys, golden screen tuiticks_vt100). |
| UX-037 | Settings | Settings had odd names (FPU card, linear, ps) | The FPU card shows on a CMMC-68 only, names are written out, and a button History opens the other settings (`t_desk_home`, `test_settings_more`). |
| UX-038 | General (VT100) | VT100: hints name keys the terminal has (kept) | Kept: menus and hints name keys that this terminal can send, now also for a VT220 with its F6 to F12 (`t_keys` tries every key of every menu on six kinds of terminal). |
| UX-039 | General (VT100) | VT100: F1 is the menu, no word about it | The first session on a terminal without Alt says once that Esc and then the key stand for Alt and that PF1 is the menu and PF2 help, and the help has a page on VT100 keys (`make smoke`, `t_desk_home`). |
| UX-040 | General (VT100) | VT100 Calc: Esc and a slow key did nothing | Calc treats Esc as the other programs do: at any speed the next key goes with it, and the last line has the full hint (`t_calc_ui`, `t_tui_loop`). |
| UX-041 | General (DOS) | DOS: long names shortened | Long names are used where the DOS has them, and a name is shortened, with a plainer sentence, only where it has not (`t_lfn`, against a simulated DOS: no DOS with long names was at hand). |
| UX-042 | General (DOS) | DOS: forward slashes in paths | Paths have backslashes on DOS in dialogs, the file manager, Recent and messages; typed ones may have either (`t_lfn` on DOS). |
| UX-043 | General (DOS) | DOS: last line lagged behind typing | The fields follow 0.3 s after the last key, as on Unix, and no longer up to a second (`t_tui_loop`: test_pause). |
| UX-045 | Help | Help window did not show its keys | The last line of the help window and of the help box gives the keys (`t_tui_help`, screen `tuihelp_vt100`). |
| UX-046 | Help | Contents listed no programs | Contents begins with the programs, the File Manager and Settings (`t_tui_help`, `test_links`). |
| UX-047 | Help | Esc did not close help | Esc closes help however it was opened (on a VT100 Esc Esc, or L) (`t_tui_help`). |
| UX-048 | Help | Help lines cut under the scroll bar | The last column of a table is wrapped, and the build refuses lines that cannot fit (`t_tui_help`, `test_wrap`; `grc_test.py`). |
| UX-049 | Help | F1 on a dialog gave a general page | F1 on a menu line or in a dialog opens the help at that command or dialog; `make help-check` lists what has no place (`t_tui_help`, `test_context`; `t_calc_ui`, `test_help`). |
| UX-050 | Help | Index: one long list, same names twice | Entries that read the same name their program, and letters typed in the index find an entry (`t_tui_help`, `test_index`). |
| UX-053 | Write | Enter in a table cell | A cell holds one paragraph: Enter goes to the cell below, in the last row it makes a new one, and the dialog for a new table says so (t_ed_table test_enter). |
| UX-055 | Write | Tab in a list did not lower the level | Tab and Shift+Tab in front of a list item lower and raise its level, in Write and Notes; elsewhere in it Tab is a tab (t_wr test_styles, t_notes test_tab). |
| UX-056 | Write | Spelling dialog and word count (a win) | Kept as it was |
| UX-057 | Write | Last line of Write: cryptic letters, empty Pg | The style has its name ("Body", "Heading 2"), and the last word is Changed, Saving, Saved or Not saved; the page Write of the help explains the line (`t_wr`: test_fields). |
| UX-059 | Write | Find Next with one hit said nothing | The search says when it is back where it began, and when the present place is the only one (t_wr_find test_round). |
| UX-060 | Write | "Also deleted text" in Find | "Also deleted text" is disabled in a document without suggestions, as the choice in Print and Export was already (t_wr_find test_deleted). |
| UX-062 | Write | No PDF in the Print dialog | The Print dialogs say "For a PDF file use File > Export" (t_show_tty, t_calc_ui: golden screens). |
| UX-063 | Write | Preview cut on the right at 80 columns | Left and Right scroll a page that is wider than the window, `<` and `>` mark a cut edge; the normal mode is the one that fits (t_wr_page test_sideways, golden write_preview_vt100). |
| UX-066 | Write | Title cut in the title line | A title uses the whole line, what does not fit ends in `>`, and the number of the view and `(read only)` are never cut off (`t_tui_win`: test_caption). |
| UX-067 | Write | Esc did not end a selection | Esc drops the selection and ends the mode of F8 (`t_ed_tty`). |
| UX-069 | Calc | Cursor put after "=" after a formula error | After an error the cursor is where the formula is wrong, at the end if a parenthesis is missing (t_calc_fhelp, t_calc_ui). |
| UX-071 | Calc | Selected range not shown | Chart and the other range dialogs begin with the selected range, which the entry line names as well (t_calc_rui). The last line shows the range, its size and its sum, `A1:C3  3x3  Sum 1,284.50` (`t_calc_ui`: test_last_line). |
| UX-073 | Calc | Chart command and chart hard to find again | The chart window's last line says `Esc Back to the sheet  Enter Change  Del Delete` (t_calc_chart: test_window, golden screens calc_chart and calc_chart_vt100). |
| UX-075 | Calc | Calc export dialog | Calc exports through the dialog that all programs share, with "Hidden rows, too" beside the list and only for CSV and TSV (t_tui_std test_export, t_calc_123); the File menus are a matter of the menus. |
| UX-077 | Notes | No command to make a link in Notes | Note > Insert Link... lists the titles and narrows as you type; a selection becomes a link itself (t_notes test_insert_link, golden notes_link_vt100), its key in a note is Ctrl+K, and the first screen of the Notes help explains both ways to a link. |
| UX-079 | Notes | Links in a note not marked | Links in the text look like those of the help: its colours, underlined on monochrome (t_notes test_link_marks, golden notes_list_vt100). |
| UX-080 | Notes | Notes search did not look into the text | Notes whose text has the words follow those found by title or tag, in idle time; if there is none Enter goes to Find in Files (t_notes test_texts and test_none, golden notes_none_vt100). |
| UX-081 | Notes | Notes menus without keys | New Note shows its key (Ctrl+N) in the File menu, Save is "Save Now", and every menu shows the key of each command that has one (`t_notes`, `t_keys`). |
| UX-084 | Cards | Written-out dates refused in Cards | One reader for all date fields takes the written and the numeric forms, and an error gives an example that suits the field (t_tui_date, t_recfile, t_recform). |
| UX-085 | Cards | Typing into a field added to the old text | What is in a field is selected whenever it gets the focus, also after an error message, and typing takes its place (t_tui_dlg, t_recform, t_calc_ui). Ctrl+U no longer clears the Find line of Notes: Ctrl+A shows all notes, as in Cards and Plan (t_notes: test_filter). |
| UX-087 | Cards | No way back from a filtered card list | While not all contacts are shown the line above the list names the key that shows all, and Enter on an empty Find line does so too (t_cards, cd_find_vt100). Esc clears the filter in Cards, Notes and Plan, and the last line says so while one is on (`t_cards`, `t_notes`, `t_plan_ui`). |
| UX-090 | Cal | Small signs of Cal | The last entry of Repeats is "other..." and opens the Change dialog; full hours have no ":00" in the month (t_cal, cal_month_vt100). |
| UX-091 | Cal | Letters are commands in Cal | The last line of Cal shows `t Today` and the keys of the views (`t_cal`). |
| UX-094 | Plan | "/someday" went into the title silently | Plan says "No date: /someday is not a day" after the task is added (t_plan, t_plan_ui). |
| UX-095 | Plan | Marking a task done said nothing | Plan says "Done: <title>" and the key for Undo (t_plan_ui). |
| UX-097 | Show | Objects as raw lines in the outline of Show | The outline shows a chart or linked table as one readable line, Enter opens its dialog, and Object Source in the View menu shows the words (t_show_chart test_lines, golden show_objects_vt100). |
| UX-098 | Show | PgDn in a presentation showed titles only | PgDn and PgUp show whole slides, Space and Enter go through the steps (t_show_tty test_whole). |
| UX-099 | Show | No way shown out of a presentation | The keys are shown for two seconds at the start, once in linear mode, and the file `presenting` is removed at the end or by the next session (t_show_tty, t_lin_show, golden show_keys_vt100). |
| UX-100 | Term | What Term is; lines that are not there | "This machine" is first, lines that are not there are hidden and counted (`t_term`, `test_hidden`). |
| UX-103 | Files | Directories could not be copied | Directories are copied and moved with all that is in them; Esc stops it and GUS says what was copied; not into themselves, and a path that would be too long is told before anything is copied (`t_desk_files`). |
| UX-104 | Files | Message about a file open elsewhere | It says "it is open in a window of this GUS" and offers to go there (`t_desk_files`). |
| UX-105 | Files | Hexadecimal view sent raw bytes | The text column of the hexadecimal view has a dot for every byte that is not printable ASCII, and the text view shows characters as the terminal has them (`t_desk_tty`, golden screen desk_hex_vt100). |
| UX-106 | Files | Viewed files in Recent | Files that were only viewed do not come into Recent documents, and those of before are left out (`t_desk_home`: test_viewed). |
| UX-108 | Accessories | Calculator hint cut | The hint is shorter and fits the box (`t_acc`, `first_result`). |
| UX-109 | Accessories | Characters table showed garbage | The table shows each character as the terminal has it, or a marked look-alike, with the 27 that were missing and the name and the two signs for Compose below; a line names the key for the other page (`t_acc`, test_characters and test_more_characters). |

## The owner's notes on entries of the review

| Entry | The owner |
| --- | --- |
| UX-008 | Think about ways to clearly communicate this to VT100 users, who may not be as expierenced, on CMMC-68 flow control presumably is visible to the OS via the register. If you need to, file a note for the OS to have a facility to inform user progrms, so you could present something on screen. Maybe the general case for systems too. |
| UX-009 | This is really complicated. VT100 cannot represent these characters at all. VT220 has some of them and is an acceptable sub-set. Reality is you're going to need a dynamic translation layer, storing files with an expanded character set and substituting for what the user can see dynamically, I'm not sure what else is possible considering VT100 has strict ASCII, CP437 has its Latin-1 like set, VT220 has several but the traditional DEC international set mostly overlaps with CP437. This will need a detailed proposal and implementation plan to figure how A. How you're going to store them on disk for multi-platform systems, especially DOS. B. How you're going to present them to different users. TeX is smart here to use named ascii tags to show non-ascii, and maybe there's wisdom there |
| UX-010 | Agree, but "takes it back" is such a weird thing to say, "undo"? |
| UX-018 | Since we have a fixed section, I'm fine with "Due soon". Maybe desk should be customizable in terms of widgets/what is shown |
| UX-020 | This is a little complicated, more of a hotkey issue than anything else. |
| UX-021 | It is interesting we have a partially duplicated list of programs in view. Home should certainly be everywhere to go back, file manager is a good idea |
| UX-024 | In general, the status line should have clear and consistent verbage between all the programs |
| UX-025 | Clear and consistent hotkeys between programs |
| UX-026 | Yes this I absolutely expect to be corrected. Ctl-I italic, Ctl-B Bold, etc. Office/LibreOffice standard hotkeys as the default is absolutely the way to go. People are using this program in the 21st century, so historic hotkeys should not be the default. We already have hotkey personalities, leave the old style hotkeys few people know there, make the defaults the modern set. |
| UX-029 | We may want to consider progress bars here and in any long operations that open if it takes more than set time like 2 seconds. Probably need a general scrub through long operations to understand where that makes sense, search, save, open, etc. |
| UX-033 | Collect statistics by default, clean up checkbox, "Store statistics (local only)". You may want to assess performance impact first though in case it's significant |
| UX-035 | All character sets and terminals have the diamond, most have the ball, probably better than "x" in general |
| UX-038 | Dont't forget, we support VT220 too which has Fn keys |
| UX-039 | Maybe a note somewhere one time that VT100 mode substitudes Fn keys for Esc. Not sure how to make it visible enough without annoying VT100 users |
| UX-041 | Some DOS also has LFN, so be sure shortening in user software is necessary, if so, then prompt, otherwise use the OS LFN support |
| UX-043 | Check for it, I didn't see that, but I'm running interactively with different settings |

## What was good, and is to stay

The review asked to keep these. Two of them grew: every long operation got a progress box with Esc (UX-029), and the statistics of use are on by default (UX-033).

| Entry | Program | Keep |
| --- | --- | --- |
| UX-001 | Desk | The first screen that needs no explanation, and the four hints on the last line |
| UX-005 | General | The one-line explanation for every menu line |
| UX-011 | General | The recovery, and this exact message: it says what happened, how much came back, and what state the file is in |
| UX-013 | General | One clear question per document, and no question when there is nothing to ask |
| UX-014 | Desk | The Desk as the place where yesterday's work and today's dates are one Enter away |
| UX-019 | General | The window list with digits, and the clean redraw at any size |
| UX-027 | General | The palette, the filtering, the keys beside the names |
| UX-029 | General | One search over everything, with the hints inside the dialog |
| UX-030 | General | Quick Note and Quick Task work from anywhere, and the message says where the thing went |
| UX-031 | General | The history with the program each piece came from |
| UX-033 | General | The statistics of use stay on the machine, and the setting says so |
| UX-036 | Settings | Few settings, applied at once |
| UX-044 | Help | Help by context, and the writing |
| UX-051 | Write | No dialog before the first word; undo in sensible steps |
| UX-052 | Write | Tab making the next row |
| UX-054 | Write | Ending the list with an empty Enter |
| UX-058 | Write | Asking before wrapping |
| UX-061 | Write | PDF as the first choice and the message with the page count |
| UX-064 | Write | A version per save without asking for it |
| UX-065 | Write | A range copied in Calc is pasted into Write as a table |
| UX-068 | Calc | Refusing a broken formula with a sentence, and keeping what I typed |
| UX-070 | Calc | Copying says so on the last line, and the references of a pasted formula move with it |
| UX-072 | Calc | The dialog that is already right when it opens |
| UX-074 | Calc | The dialog of number formats shows an example of the cell |
| UX-076 | Notes | No file names and no Save |
| UX-078 | Notes | Making the note from the link, and the "Linked from" line |
| UX-082 | Notes | The day's page on one key |
| UX-083 | Cards | The last line; showing only the fields that have something in them |
| UX-086 | Cards | Undo in place of "Are you sure?" |
| UX-088 | Cal | The short list of repeats; the agenda |
| UX-089 | Cal | The three choices when one date of a series is changed, in their words |
| UX-092 | Cal | Tasks in the calendar |
| UX-093 | Plan | The grammar printed where it is needed; "(in 2 days)" |
| UX-096 | Show | The outline as the way to write slides |
| UX-101 | Term | The five words "Other keys are sent" |
| UX-102 | Files | The document's title under the list |
| UX-107 | Accessories | The tape, and Insert |

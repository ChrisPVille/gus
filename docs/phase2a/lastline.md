# The last line and the title line: a proposal

For the owner to decide (package C of [phase2a.md](../phase2a.md)). Nothing here is built, and no code was changed.

It covers UX-002, 003, 006, 010, 024, 028, 043, 057, 059, 066, 071, 091, 094, 095, 099 and OWN-07, 09, 10, 14. OWN-08 is met only as far as the letters go.

Where a figure comes from:

- **[R]** seen in a run of the host build on a pseudo-terminal, 2027-01-01 (one line says DOS: that was `GUS.EXE` under emu2)
- **[M]** measured on the emulated CMMC-68 by gate G1 on 2026-12-30 (`build/v2/gate/cmmc/out.txt`)
- **[E]** an estimate, to be measured before the work is accepted

Key names in the examples are those of today. Package A will change some of them; the line takes them from the key map in any case.

## The proposal in short

| | |
| --- | --- |
| One layout | Keys on the left, fields on the right, the state of the document always last |
| Hints and messages | Have the whole line while they are shown. Nothing is drawn over them |
| Write | `Pg 3 Par 12 Ln 2 Col 12-25   Body   bu   INS Changed` |
| `*` `+` `!` | Become the words Changed, Saving, Not saved |
| Words | 227 wordings of messages become 163, and 28 state words become 21 |
| Cost of a typed letter | None in the key itself. The fields follow after a pause of 0.3 s, as now |
| DOS | About 700 to 900 bytes resident [E], of the 4,430 that are free |

## 1. The rules

1. The last line says **where you are and what state the work is in**. When something else has to be said, that takes its place for a moment.
2. Only one of these is shown, the first that there is:

   | | What | Takes | Until |
   | --- | --- | --- | --- |
   | 1 | **Hint**: help on the open menu, a lone Esc, the first key of two, moving a window, choosing a date, a dialog | the whole line | the thing it is about is over |
   | 2 | **Message**: something was done, or cannot be done | the whole line | the next key, or 5 seconds |
   | 3 | **Note**: the comment or suggestion at the cursor | the whole line | the cursor leaves the place, or something is typed |
   | 4 | **Fields, with the keys** | fields right, keys left | |

3. **Fields go before keys.** A key that does not fit is left out whole, with its name. No word is cut in half.
4. When the line is too narrow for all fields, they go in a fixed order (section 4), the same in every program.
5. Each field has a **fixed place and width**. The eye finds it, and little is sent when it changes.
6. Everything is **said in letters**. Colour and bold only repeat it.
7. Modes are in capitals (INS, READY). States are words (Changed).

Two details follow from rule 2:

- A message goes with the next key, but the fields are drawn again only when the typing pauses (0.3 s). So the key itself costs no more than now, and a message is not gone before it was seen.
- A message that nobody asked for (a reminder, a finished print job) stays at least 2 seconds, even if the user is typing. Today the next letter removes it. (Since the second UX review a reminder stays until it can have been read: until a key that comes after those 2 seconds and after a pause in the typing.)

## 2. What there is today

### How it is built

- `src/tui/tui_stat.c` holds four texts: the hint, the fields (`info`), the message and the hint of the menus (`over`). `tui_status_paint()` draws the fields first, at the right, and gives the rest to one of the others. That is the whole cause of UX-006: **the fields always win**.
- Each program makes its own fields: `show_status()` in `src/write/wrwin.c`, `src/calc/cawin.c` and `src/notes/ntnote.c`, `status()` in `src/show/shwin.c`, `show_details()` in `src/cards/cdmain.c` and `src/plan/plmain.c`, `cl_status()` in `src/cal/clwin.c`, `tm_status()` in `src/term/tmwin.c`. Seven of them (all but Term) choose the sign or word for the state of the document, each for itself. Desk, Files and Help have no fields.
- A message goes after 5 ticks of a second or with the next key.
- Key names are written `~F1~` in a hint; the tildes switch the colour. `tui_status_paint()` does this for hints only. For a message the tildes are drawn as they are. That is UX-010. It hits five texts: deleting in Cards, in Cal and in Plan (two), and the holidays of Cal.

### What it looks like

Exact last lines at 80 columns on a VT100 [R]. The bars are not on the screen.

```
| PF1 Menu  PF2 Help  Arrows choose  Enter opens                                 |  Desk
| Esc 3 View  Esc 5 Copy  Esc 6 Move  Esc 7 Dir  Esc 8 Delete  Esc 9 Tree        |  Files
| PF1 Menu  PF2 Help                      Pg    Par   1 Ln 1 Col  1 p       INS  |  Write, new
| PF1 Menu  PF2 Help                      Pg    Par   1 Ln 1 Col 12 p       INS* |  Write, typed
| PF1 Menu  PF2 Help                      Pg  1 Par   1 Ln 1 Col 22 p       INS* |  Write, 5 letters selected
| Esc - press a letter for Alt+letter, Es Pg    Par   1 Ln 1 Col 27 p       INS* |  Write, lone Esc
| Move the cursor to extend the selection Pg    Par   1 Ln 1 Col 27 p       INS* |  Write, F8
| Only headings and list items have level Pg  1 Par   2 Ln 1 Col 25 p       SUG* |  Write, message
| chris: Insert "xy"                      Pg  1 Par   2 Ln 1 Col 15 p       SUG* |  Write, at a suggestion
| Saved a.gw                              Pg    Par   1 Ln 1 Col 13 p       INS  |  Write, saved
| Arrows move the window  Enter accepts   Pg  1 Par   2 Ln 1 Col 13 p       SUG  |  Write, moving a window
| PF1 Menu  PF2 Help                                  Sheet1              READY  |  Calc, new
| PF1 Menu  PF2 Help                                  Sheet1              POINT* |  Calc, pointing
| PF1 Menu  PF2 Help                                  Sheet1              EXT  * |  Calc, cells selected
| Copied                                              Sheet1              EXT  * |  Calc, copied
| PF1 Menu  PF2 Help                             Slide   1/1    Title       INS* |  Show
| Enter Edit  Esc 7 New  Esc 8 Delete  Ctrl+F Find  Esc 4 Category 0 of 0  saved |  Cards, new
| Enter Edit  Esc 7 New  Esc 8 Delete  Ctrl+F Find  Esc 4 Catego 0 of 0  changed |  Cards, changed
| Deleted Smith   ~Ctrl+Z~ takes it back                         0 of 0  changed |  Cards, deleted
| Enter Open  Esc 7 New  Esc 8 Delete  d w m a View  2027-01-01  0 events  saved |  Cal, new
| Enter Open  Esc 7 New  Esc 8 Delete  d w m a Vie 2027-01-01  0 events  changed |  Cal, changed
| Deleted Dentist   ~Ctrl+Z~ takes it back         2027-01-01  0 events  changed |  Cal, deleted
| Esc 7 New  Enter Edit  Space Done  1-4 View  Ctrl+F Find       1 of 1  changed |  Plan
| Type to find  Enter Edit  Ctrl+N New  Ctrl+D Delete  Esc ` Tags                |  Notes, the list
| Esc | List  Esc O Follow link  Esc % Outline  Par   2 Ln 1 Col 13 p       INS* |  Notes, the text
| Esc - press a letter for Alt+letter, Esc to cancel               Not connected |  Term, lone Esc
| PF1 Menu  PF2 Help                                                             |  Help, and every dialog
| Create a new document                                                          |  an open menu, on the Desk
```

In the line of a dialog the key for the menu is offered, although the menu cannot be opened from there.

At 40 columns [R]. In Write neither a hint nor a message can be seen at all:

```
| Pg    Par   1 Ln 1 Col 27 p       INS* |  Write, whatever was said
| PF1 Menu  P Sheet1              READY  |  Calc
| Deleted Smith   ~Ctrl+ 0 of 0  changed |  Cards
| Enter Open 2027-01-01  0 events  saved |  Cal
| PF1 Me Slide   1/1    Title       INS* |  Show
```

At 132 columns everything fits, with the same widths as at 80 and a gap between.

### What the marks mean

| Mark | Meaning in the source | Said in Cards, Cal, Plan as |
| --- | --- | --- |
| `*` | changed since the last save | changed |
| `+` | saved in the journal; GUS is still writing the file (`app_doc_sign`) | being written |
| `!` | saved in the journal, but the file could not be written | file not written |
| blank | nothing changed | saved |

Notes shows `+` even when the file could not be written: it asks only whether a save is going on (`show_status` in ntnote.c). That is a fault; the common function puts it right.

## 3. The zones

From left to right, at 80 columns in Write. Columns are counted from 0; the first and the last stay blank.

| Zone | Columns | Width | Shows |
| --- | --- | --- | --- |
| Keys | 1-8 | 8 | `F1 Help`; more at 132 columns |
| Place | 11-42 | 32 | page, paragraph, line, column, and both ends of a selection |
| Style | 45-54 | 10 (15 from 100 columns on) | the style by name |
| Formatting | 56-63 | 8 | letters |
| Mode | 66-68 | 3 | INS, OVR, SUG |
| State | 70-78 | 9 | Saved, Changed, Saving, Not saved, Read only |

The state is **always the last 9 columns** before the edge, in every program that has a document. Left of it is the mode, where there is one.

### 80 columns

```
| Cards: names, addresses, telephone               Enter Open  F10 Menu  F1 Help |  Desk
| Enter Open  F3 View  F5 Copy  F6 Move  F7 Dir  F8 Delete  F9 Tree  F1 Help     |  Files
| F1 Help   Pg   3 Par  12 Ln  2 Col 13       Body                 INS Changed   |  Write
| F1 Help   Pg   3 Par  13 Ln  1 Col 4        Heading 2  i         INS Saved     |  a heading
| F1 Help   Pg   3 Par  12 Ln  2 Col 12-25    Body       bu        INS Changed   |  selection in one line
| F1 Help   Par 12-15 Ln 2-1 Col 12-25        Body                 OVR Changed   |  over paragraphs
| F1 Help   Par 112-115 Ln 12-14 Col 12-125   Table head biutx su  SUG Not saved |  everything at once
| F1 Help   C3                                        Sheet1    READY  Saved     |  Calc
| F1 Help   A1:C3         3x3  Sum 1,284.50           Sheet1    SELECT Changed   |  selection
| F1 Help   C3            Not calculated              Sheet1    READY  Changed   |  not calculated
| F1 Help  F6 Slide  F9 List  Slide 2/14    Bullets      b         INS Changed   |  Show
| Enter Edit  F7 New  F8 Delete  Ctrl+F Find              12 of 200    Changed   |  Cards
| Enter Open  F7 New  d w m a View  t Today     2027-01-01  12 events  Saved     |  Cal
| F7 New  Enter Edit  Space Done  1-4 View  Ctrl+F Find   2 of 14      Changed   |  Plan
| F6 List          Par   2 Ln  1 Col 13       Body       b         INS Changed   |  Notes, the text
| Type to find  Enter Edit  Ctrl+N New  Ctrl+D Delete  F4 Tags                   |  Notes, the list
| F10 Menu                           COM1 9600 8N1       Connected     Capturing |  Term
| Tab Next link  Enter Follow  Bksp Back  PgDn More  Esc Close                   |  Help
| Tab Next  Enter OK  Esc Cancel  F1 Help                                        |  A dialog
| Write the document to its file                                                 |  An open menu
| Deleted Carla Zimmer   Ctrl+Z Undo                                             |  A message
```

The key names of a VT100 are longer (`Esc 7 New`). Then fewer keys fit, and rule 3 decides: `Esc 7 New` is there or not there, never `Esc 7 Ne`. `PF2 Help` just fits in Write.

The File menu is in view on the top line, so `F10 Menu` is the first of the two to go. Help stays.

### 132 columns

The fields stay as they are, at the right. The room goes to more keys, and to the style's name.

```
| F1 Help  F8 Select  F7 Spelling  Ctrl+F Find             Pg   3 Par  12 Ln  2 Col 13       Body                      INS Changed   |  Write
| F1 Help  F8 Select  F7 Spelling  Ctrl+F Find             Pg   3 Par  12 Ln  2 Col 12-25    Body            bu        INS Changed   |  selection in one line
| F1 Help  F2 Edit  Ctrl+G Go To                                C3                                        Sheet1    READY  Saved     |  Calc
| Enter Edit  F7 New  F8 Delete  Ctrl+F Find  F4 Category                                                     12 of 200    Changed   |  Cards
| Enter Open  F7 New  d w m a View  t Today  F8 Delete                                              2027-01-01  12 events  Saved     |  Cal
```

### 40 columns

```
| Cards: names, addresses, telephone     |  Desk
| Enter Open  F3 View  F5 Copy  F6 Move  |  Files
|    Col 13                INS Changed   |  Write
|    Col 4       i         INS Saved     |  a heading
|    Col 12-25   bu        INS Changed   |  selection in one line
|    Col 12-25             OVR Changed   |  over paragraphs
|    Col 12-125  biutx su  SUG Not saved |  everything at once
|         C3            READY  Saved     |  Calc
|         A1:C3         SELECT Changed   |  selection
|         C3            READY  Changed   |  not calculated
|  Slide 2/14    b         INS Changed   |  Show
| Enter Edit      12 of 200    Changed   |  Cards
| Enter Open       2027-01-01  Saved     |  Cal
| F7 New          2 of 14      Changed   |  Plan
|    Col 13      b         INS Changed   |  Notes, the text
| Type to find  Enter Edit  Ctrl+N New   |  Notes, the list
| F10 Menu                 Connected     |  Term
| Tab Next link  Enter Follow  Bksp Back |  Help
| Tab Next  Enter OK  Esc Cancel         |  A dialog
| Write the document to its file         |  An open menu
| Deleted Carla Zimmer   Ctrl+Z Undo     |  A message
```

## 4. What goes first when it is narrow

One list for all programs. The line leaves out from the top until the rest fits:

1. keys, from the last one on
2. the page; the sheet's name in Calc; the title of the layout in Show
3. the paragraph; the size and the sum in Calc; the number of events in Cal
4. the style
5. the line
6. the mode
7. the formatting
8. the column, the cell, the count
9. the state, never

## 5. The fields of each program

### Write

| Field | Shows |
| --- | --- |
| `Pg` | The page. Blank until the pages are counted, as now. At the first place to go if a selection makes the numbers long |
| `Par` | The paragraph in the document |
| `Ln` | The line on the screen within the paragraph, as now |
| `Col` | The column, set at the left of its field: `Col 13`, so that `Col 12-25` begins at the same place |
| Style | `Body`, `Heading 1` to `Heading 4`, `Title`, `Caption`, `Quotation`, `Code`, `Bullet`, `Bullet 2`, `Bullet 3`, `Number`, `Number 2`, `Number 3`, `Table row`, `Table head`. A style of the document's own has the name it was given; one that is too long ends in `>` |
| Style, in special text | `Footnote` or `Field` when the cursor is in one |
| Formatting | See below |
| Style, on a character this screen cannot draw | The character's name, if [characters.md](characters.md) is accepted: it asks for a place on the last line |
| Mode | `INS` insert, `OVR` overwrite, `SUG` suggesting changes. Suggesting and overwriting together, today `SOV`, becomes `S+O` |
| State | See section 6 |

**The letters.** These are all the character formats that Write has (`TXA_*` in `src/text/gustext.h`). There are no small caps and no coloured text in Write.

| Letter | Format | How a VT100 draws the text today |
| --- | --- | --- |
| `b` | bold | bold |
| `i` | italic | underlined |
| `u` | underline | underlined, the same as italic |
| `t` | typewriter | **nothing to see** |
| `x` | struck through | **nothing to see** |
| `su` | superscript | bold and underlined |
| `ss` | subscript | bold and underlined, the same as superscript |

They stand in this order and without blanks, so all at once is `biutx su`, 8 cells. The last column shows why the owner calls this essential on a monochrome screen: five of the seven cannot be told from each other, or cannot be seen.

The letters are for what was **set on the characters**. That a heading is bold is said by the style's name. Without a selection they say what a typed letter will get, which is also what `ed_info` gives today; so Ctrl+B with nothing selected shows `b` at once. With a selection they are those of its first character.

**A selection** shows both ends of every number that differs. The end is the last character that is selected, not the place behind it. So `Col 12-25` is 14 characters, and one character is `Col 12-12`, which tells it from no selection.

| Selected | Shown |
| --- | --- |
| In one line | `Pg   3 Par  12 Ln  2 Col 12-25` |
| Over lines of a paragraph | `Pg   3 Par  12 Ln 2-4 Col 12-25` |
| Over paragraphs | `Par 12-15 Ln 2-1 Col 12-25` |
| Over pages | `Pg 3-4 Par 12-15 Ln 2-1 Col 12-25`; if that is more than 32 cells, without the page |

The first number is always the beginning of the selection in the text, whichever end the cursor is at. In `Ln 2-1` the second line number is smaller because lines are counted in their paragraph.

### Calc

The line above the sheet already shows the cell and all of its contents. The contents are not repeated on the last line.

| Field | Width | Shows |
| --- | --- | --- |
| Cell or range | 13 | `C3`, or `A1:C3` while more than one cell is selected |
| Size and sum | 27 | `3x3  Sum 1,284.50`: rows, columns, and the sum of the numbers. Without a selection: `Calculating` while it goes on, `Not calculated` if results are old; else blank |
| Sheet | 9 | its name; a longer one ends in `>` |
| Mode | 6 | `READY`, `ENTER`, `EDIT`, `POINT`, `SELECT` (today `EXT`) |
| State | 9 | as everywhere |

- The **name of the cell above the sheet** changes to the range as well, as UX-071 asks. That is where the eye is.
- The **sum** is cheap only for a few cells: each one has to be read. It is made in idle time after a pause, and only for up to 500 cells with contents; above that only the size is shown. While results are old there is no sum, because it would be wrong.
- `Man` (calculate by hand) is shown today even when nothing is out of date. It goes; `Not calculated` says what matters.

### The others

| Program | Fields | New |
| --- | --- | --- |
| Show | slide and number of slides, layout, formatting, mode, state | the formatting |
| Cards | `12 of 200`, state | nothing else |
| Plan | `2 of 14`, state | nothing else |
| Cal | day, number of events, state | `t Today` among the keys (UX-091). On a VT100 Delete gives way to it |
| Notes | in the text: as Write, without the page. In the list: none | the style by name, the formatting |
| Term | line, speed and form; connected or not; `Capturing`; `Lost 12` if characters were lost | only the words |
| Desk | no fields. On the left what the highlighted entry is, on the right the keys (UX-002) | the description |
| Files, Help | keys only | Help's own keys (UX-045) |
| Dialog | `Tab Next  Enter OK  Esc Cancel  F1 Help` | instead of `F10 Menu`, which does nothing there |
| Menu | the help text of the highlighted command, as now | nothing but what the line had far from the text already (see below) |

Changed on 2027-01-01: when a menu opens, fields that are behind a wide gap (5 blanks) and not near the help text stay, in Write the style, the mode and the state. To wipe them was 24 of the 612 bytes of the File menu. A longer help text takes them away, until the menu is closed. On a PC, where bytes cost nothing, the text has the whole line as before.

Descriptions for the Desk, one line each, all shorter than 45 characters:

| | |
| --- | --- |
| Write | `Write: letters, reports and other texts` |
| Calc | `Calc: tables that calculate, and charts` |
| Notes | `Notes: short texts with links and tags` |
| Cards | `Cards: names, addresses, telephone` |
| Cal | `Cal: appointments and reminders` |
| Show | `Show: slides for a talk` |
| Plan | `Plan: tasks and projects` |
| Term | `Term: another computer, by serial line` |
| Files | `Files: copy, move, delete and find` |
| Settings | `Settings: terminal, colours, keys, printer` |

### Comments and suggestions

Today the comment at the cursor is given as a message, again at every place inside it. While suggestions are typed, each letter draws the line anew: **145 to 201 bytes for one letter** instead of about 24 [R]. With rule 2 as it is, such a note would also hide the fields all the time that somebody suggests changes.

So: a note is shown when the cursor **comes to** a comment or suggestion and rests for 0.3 s. It is not shown for a suggestion that is being typed. Any key that changes the text brings the fields back.

## 6. One vocabulary

### How it was counted

Every text given to the last line by `tui_status_msg`, `tui_status_msgf`, `app_notify`, `app_notifyf` and the small helpers of Term and the document service was taken from `src/res/*.grc`. That gives **239 texts with 227 different wordings**. With the table below 163 wordings remain. Three new ones come with this package (end of this section). A few texts reach the line by other ways, such as the answer of a modem; they are not counted.

### State words

28 today, 21 afterwards.

| Today | Where | Proposed |
| --- | --- | --- |
| blank, `saved` | Write, Calc, Show, Notes; Cards, Cal, Plan | `Saved`. Blank for a new document without a name in which nothing was typed |
| `*`, `changed` | the same | `Changed` |
| `+`, `being written`, `being indexed` | the same | `Saving` |
| `!`, `file not written` | the same, but not Notes | `Not saved` |
| `RO`, `RO `, `read only` | the same | `Read only`; the mode is blank then |
| `INS` `OVR` `SUG` `SOV` | Write, Notes, Show | `INS` `OVR` `SUG` `S+O` |
| `READY` `ENTER` `EDIT` `POINT` `EXT` | Calc | `READY` `ENTER` `EDIT` `POINT` `SELECT` |
| `Calc`, `CALC`, `Man` | Calc | `Calculating`, `Not calculated`, nothing |
| `Not connected`, `Ended` | Term | `Not connected` |
| `Connected`, `No carrier`, `Capture`, `Lost %lu` | Term | `Connected`, `No carrier`, `Capturing`, `Lost %lu` |

### How a message is built

1. **Something was done**: one word, then what it was done to. `Deleted Carla Zimmer`, `Changed: 12 cells`.
2. **If it can be undone here**, the key comes after it: `Ctrl+Z Undo`. "Takes it back" goes. The word is "Undo" in the menus already.
3. Undo is offered only when it works in the window in front. A task added to Plan from another window does not offer it.
4. **Nothing to act on**: `No ... here`. **Looked for and not there**: `Not found: ...`.
5. **Something goes on**: `Reading ...`, a blank and three dots.
6. **Something is not possible**: what to do first, if there is such a thing.
7. No full stop at the end, no quotation marks around names, and no message longer than 78 characters. A name that is too long is cut in the middle of the message with `>`, never the key at the end.

### Key names

- A key is written `~%s~` in a resource, or `~Enter~`, and **no tilde ever reaches the screen**. Messages go through the same code as hints.
- A tilde that belongs to a name (`~/notes`, `report~1.gw`) must not switch the colour. It comes in with the values, so they have to be kept apart: `tui_status_msgf` doubles the tildes of its values, and the painter draws `~~` as one. A plain `tui_status_msg` from a text that is not a resource (an answer of a modem, a comment) draws tildes as they are.
- The name of a key is bold or coloured. It can be told without that as well, because it stands before a word with a capital: `F7 New`, `Ctrl+Z Undo`.
- The same verbs everywhere. Today Enter "opens", "takes", "accepts", "chooses" and "goes on", and Esc "leaves", "restores", "goes back", "closes" and "cancels". Proposed: `Enter Open` (or `OK`, where something is confirmed) and `Esc Close` for menus and windows, `Esc Cancel` where something is given up.

| Hint today | Proposed |
| --- | --- |
| `Esc - press a letter for Alt+letter, Esc to cancel` | `Press a letter for Alt+letter   Esc Cancel`. Only on terminals without Alt, once package B is done |
| `Arrows or letter choose  Enter opens  Esc leaves` | `Arrows Choose  Enter Open  Left Back  Esc Close` |
| `Arrows or first letter choose  Enter takes  Esc goes back` | `Arrows Choose  Enter OK  Esc Close` |
| `Arrows move the window  Enter accepts  Esc restores` | `Arrows Move  Enter OK  Esc Cancel` |
| `Arrows size the window  Enter accepts  Esc restores` | `Arrows Size  Enter OK  Esc Cancel` |
| `Arrows day  - + month  T today  Enter chooses  Esc leaves` | `Arrows Day  - + Month  t Today  Enter OK  Esc Cancel` |
| `Up Down PgUp PgDn Home look back  Enter goes on` | `Arrows PgUp PgDn Look back  Enter Continue` |

### Confirmations

The values are written `%s` (a text) and `%u` (a number), and `[key]` is the name of a key.

| Today | Where (resource file) | Proposed |
| --- | --- | --- |
| `Copied`; `The address is on the clipboard`; `The link is on the clipboard: paste it into a note or a document` | calc, cards, link | `Copied` |
| `Cut: go to the new place and paste` | calc | `Cut   [key] Paste` |
| `Contacts pasted: %d` | cards | `Pasted: %u contact%{\|s}   [Ctrl+Z] Undo` |
| `Chart deleted`; `Deleted %s   [key] takes it back`; `Slide %u is deleted: Undo brings it back` | cal, calc, cards, plan, show | `Deleted %s   [Ctrl+Z] Undo` |
| `Deleted %s and %u subtask%{\|s}   [key] takes it back` | plan | `Deleted %s, %u subtask%{\|s}   [Ctrl+Z] Undo` |
| `"%s" is in the trash now` | notes | `Deleted %s: it is in the trash` |
| `Rows taken out: %u` | calc | `Deleted: %u row%{\|s}   [Ctrl+Z] Undo` |
| `The note is saved` | notes | `Saved %s` |
| `Done, with %u subtask%{\|s}` | plan | `Done: %s   [Ctrl+Z] Undo` |
| `Done. The next one is due %s` | plan | `Done: %s, next due %s   [Ctrl+Z] Undo` |
| `Added to Plan: %s`; `Added to your tasks: %s` | notes, plan | `Added to Plan: %s` |
| `"%s" is in the list of New from Template` | writex | `Added to New from Template: %s` |
| `Kept in the notebook %s` | notes | `Added to the notebook %s` |
| `The contact is in the group %s` | cards | `Added to the group %s` |
| `Cells changed: %u` | calc | `Changed: %u cell%{\|s}   [Ctrl+Z] Undo` |
| `Links: %u, changed: %u` | writex | `Changed: %u of %u links` |
| `Accepted: %u` | edit | `Accepted: %u   [Ctrl+Z] Undo` |
| `Taken back: %u` | edit | `Rejected: %u   [Ctrl+Z] Undo` |
| `Sorted`; `Sorted %u row%{\|s}` | calc, struc | `Sorted   [Ctrl+Z] Undo` |
| `Tasks moved: %u` | plan | `Moved: %u task%{\|s}   [Ctrl+Z] Undo` |
| `Tasks moved: %u. %u depend on each other in a circle and stay` | plan | `Moved: %u task%{\|s}; %u in a circle stay   [Ctrl+Z] Undo` |
| `Files moved: %u, to %s` | desk | `Moved: %u file%{\|s}, to %s` |
| `Files copied: %u, to %s` | desk | `Copied: %u file%{\|s}, to %s` |
| `The document is as it was on %s. Undo takes this back`; `The workbook is as it was on %s. Undo takes this back` | calc, write | `Restored: the version of %s   [Ctrl+Z] Undo` |
| `Contacts merged: %u` | cards | `Merged: %u contact%{\|s}   [Ctrl+Z] Undo` |
| `The changes from %s are merged` | sync | `Merged: the changes from %s` |
| `%u crosstab%{\|s} made again`; `Contents and index are up to date`; `Links are up to date (%u read)` | struc, xcalc | `Up to date` |
| `Printing of %s was cancelled`; `The transfer was stopped.` | core, term | `Cancelled` |
| `%u contact%{\|s} written to %s`; `%u event%{\|s} written to %s`; `%u file%{\|s} written to %s`; `Changes for %s are in %s`; `Exported %s (pages: %u)`; `Made %s`; `The tasks are in %s`; `Written to %s` | cal, cards, core, notes, pack, plan, sync | `Exported %s` |
| `%s written: send it to those who take part; import their answers` | cal | `Exported %s: send it to those who take part` |
| `Printed %s (pages: %u)` | core | `Printed %s` |
| `%s will be printed when the job before it is done` | core | `Waiting to print %s` |
| `Made a new deck from %s`; `Made a new document from %s`; `Made a new workbook from %s` | calc, show, write | `New document from %s` |
| `%u contact%{\|s} added`; `%u task%{\|s} added` | cards, plan | `Added: %u` |
| `%u event%{\|s} added, %u replaced` | cal | `Added: %u, replaced: %u` |
| `%u event%{\|s} added, %u replaced; %u left out: those in the calendar are newer` | cal | `Added: %u, replaced: %u, left out as older: %u` |
| `%u contact%{\|s} added; %u column%{\|s} %{has a name\|have names} that Cards does not know`; `%u event%{\|s} added; %u column%{\|s} %{has a name\|have names} that Cal does not know`; `%u task%{\|s} added; %u column%{\|s} %{has a name\|have names} that Plan does not know` | cal, cards, plan | `Added: %u; unknown columns: %u` |
| `%u event%{\|s} read; %u %{has\|have} something that Cal does not know` | cal | `Added: %u; not all understood: %u` |
| `File transfer: sent`; `Sent.` | term | `Sent` |
| `File transfer: %d sent. Parts sent again: %d` | term | `Sent: %u file%{\|s}` |
| `File transfer: received` | term | `Received` |
| `File transfer: %d received` | term | `Received: %u file%{\|s}` |
| `Made %u text%{\|s}. Look at %{it\|them} before you print %{it\|them}`; `Search index made: %lu file%{\|s}`; `The macro is recorded`; `The what-if table is ready`; `The whole book of %s is ready` | deskx, dialogs, writex, xcalc | `Ready: %s` |
| `What you change is now only suggested` | write | `Suggesting is on` |
| `What you change is changed at once` | write | `Suggesting is off` |
| `All rows are shown` | calc | `All shown` |
| `Rows shown: %u of %u` | calc | `Shown: %u of %u` |
| `The lock of %s was removed.` | deskx | `Lock removed: %s` |
| `%s was completed: GUS had ended before its file was.` | desk | `Completed %s, which GUS had not finished` |

Unchanged: `Saved %s` and `Cancelled`, which several programs have already.

### Everything else

| Today | Where (resource file) | Proposed |
| --- | --- | --- |
| `The clipboard is empty`; `There are no contacts on the clipboard`; `There is nothing to paste` | calc, cards, edit | `Nothing to paste` |
| `The selection is too long for the clipboard` | edit | `Too long to copy` |
| `Printing of %s failed: %s` | core | `Cannot print %s: %s` |
| `"%s" was not found`; `"%s" was not found.`; `There is no cell or name "%s"`; `There is no layout "%s"`; `There is no style "%s"` | calc, edit, show, write | `Not found: %s` |
| `Found from the other end of the note on` | notes | `Search starts again from the other end` |
| `Collecting the topics`; `Hanging up ...`; `Looking for similar words ...`; `Sorting ...`; `The what-if table is being calculated` | calc, man, term, write, xcalc | `Working ...` |
| `Reading other workbooks...`; `Reading the history ...`; `Reading the version ...` | calc, write, xcalc | `Reading ...` |
| `The file is open for reading only`; `This document is open for reading only`; `This note can only be read` | edit, notes, rec | `Read only` |
| `%s has holidays: [F4] makes it a usual calendar, to change it` | cal | `Read only: [F4] makes %s a calendar you can change` |
| `It is the last one of its part`; `No more differences that way.`; `The task cannot go further there`; `There are no more sheets`; `This is the last page`; `This is the last slide` | calc, deskx, plan, show, struc, write | `Already at the end` |
| `It is the first one of its part`; `This is the first slide` | show, struc | `Already at the start` |
| `That is not possible here`; `The whole sheet cannot be moved`; `There is nothing on this level to change places with` | calc, edit, notes | `Not possible here` |
| `The cursor has to be in the text` | notes | `Put the cursor in the text first` |
| `There is no note here`; `There is no note on this cell` | calc, notes | `No note here` |
| `There are no notes in this workbook` | calc | `No notes here` |
| `There are no comments or suggestions`; `There is no suggestion here` | edit | `No comments or suggestions here` |
| `No note has a link to this one`; `The document has no links`; `The task has no source`; `There is no [[link]] at the cursor`; `This workbook has no links` | notes, plan, writex, xcalc | `No links here` |
| `There is no list of values for this cell`; `There is no list with titles and rows here` | calc | `No list here` |
| `There is no filter on this sheet` | calc | `No filter here` |
| `There is no group of rows here` | calc | `No group here` |
| `There is no crosstab on this sheet` | xcalc | `No crosstab here` |
| `There is no what-if table on this sheet` | xcalc | `No what-if table here` |
| `There is no object at the cursor` | struc | `No object here` |
| `There is no telephone number on this card` | cards | `No telephone number here` |
| `There are no contents and no index` | struc | `No contents or index here` |
| `The cursor is not at a reference of a formula` | calc | `No cell reference here` |
| `There are no numbers above or at the left` | calc | `No numbers above or to the left` |
| `There is no sheet of this name`; `There is no slide with this number`; `There is no such cell`; `There is no such page`; `There is no such paragraph` | calc, show, write | `No such place` |
| `Not enough memory: the change was not made` | edit | `Not enough memory: nothing was changed` |
| `Not while you are suggesting changes: turn that off first` | edit | `Turn Suggest Changes off first` |
| `Changes of a deck cannot be suggested` | show | `No suggestions in a deck` |
| `Text with suggestions cannot be moved: accept or reject them first` | notes | `Accept or reject the suggestions first` |
| `Select the lines for the table first`; `There is nothing to sort: select the rows` | calc, struc | `Select rows first` |
| `The other side has ended the connection.` | term | `The connection has ended` |
| `Move the cursor to extend the selection` | edit | `Select with the arrows   [Esc] Stop` |
| `%s: changes are kept safe again.` | desk | `%s: changes are safe again` |
| `%s: %s not written; it is safe in its journal.` | desk | `%s: %s not written yet; your work is safe` |
| `%s: %s is not safe. Make room or use Save As.` | desk | `%s: %s is not safe: make room or use Save As` |
| `%s was taken over by someone else. Use Save As.` | desk | `%s was taken over by someone else: use Save As` |
| `%s: cannot %s.` | desk | `%s: cannot %s` |
| `Completing %s, which was saved before GUS ended ...` | desk | `Completing %s ...` |
| `Keys typed meanwhile and lost: %d. Please type them again.` | core | `Keys typed meanwhile were lost: %d. Type them again` |
| `Too much typed ahead: what follows is lost. Please wait.` | core | `Too much typed ahead: wait` |
| `What you type is kept until this message is closed.` | core | `What you type is kept until this message is closed` |
| `Capture has ended: its file cannot be written.` | term | `Capture has ended: its file cannot be written` |
| `The other side wants to print, but the printer does not work.` | term | `The printer does not work` |
| `Recording a macro: run Stop Recording at its end` | dialogs | `Recording   [key] Stop` |

The remaining messages are about one thing in one program, such as `A workbook needs at least one sheet`. 70 of the wordings stay as they are. They follow the rules above already, or a shorter form would say less.

### New messages

| When | Text |
| --- | --- |
| Find Next comes back to where it began (UX-059) | `No other place found` |
| A word of a new task looks like a date and is none (UX-094) | `No date: /someday is not a day` |
| A second window opens on a document (OWN-10) | `New view of report.gw: a change shows in both` |
| Copy in Write, Notes and Show (UX-024) | `Copied`, as in Calc |
| Space on a task in Plan (UX-095) | `Done: Call Anna   Ctrl+Z Undo` |

## 7. The title line

### Today

- A window keeps **39 characters** of its title (`TW_TITLE_MAX` is 40), whatever the width of the screen. The rest is thrown away before the drawing code sees it, so the drawing code cannot mark the cut. That is UX-066.
- The number of the window and "(read only)" are put **at the end**. With a long title both are lost. Two windows on one document then look the same. That is a good part of OWN-10. A run showed it: with "The Garden in Its First Year, with a Long Title" both windows were called

  ```
  garden.gw - The Garden in Its First Yea
  ```

- Cards, Cal and Plan have New Window too, but never number their windows.
- On a terminal with a mouse there is a single `v` (zoomed) or `^` three columns from the right. It is a place to click. Where there is no mouse it is not drawn.

### Proposed

```
|═══════════════════ report.gw - Survey of the Small Bridges ════════════════[v]═|
|══════════════════ report.gw:2 - Survey of the Small Bridges ═══════════════[v]═|
|═════════════ report.gw (read only) - Survey of the Small Bridges ══════════[v]═|
|═══ garden.gw:2 - The Garden in Its First Year, with a Long Title and a Sec>[v]═|
```

1. The order is **file name, number of the window, read only, title**. What identifies the window comes first and is never cut.
2. The number is there as soon as a document has two windows, `:1` and `:2`, in all programs that can have them. If one is closed the number goes.
3. The title has the room that there is, and a cut is marked with `>`, as in the Desk. Nothing is cut if it fits.
4. The mark is `[v]` when the window fills the screen and `[^]` when it does not. In brackets it reads as something to click. The help page "Windows" explains it in one sentence. Where there is no mouse there is none, as now.
5. The command "New Window" is renamed **"New View"** (the owner's answer to point 9), and its help line is "Show this document in one more window". The message above says it once more when the window opens.

## 8. The end of a selection on every terminal (OWN-07)

### What happens

GUS puts the terminal's own cursor at the end that moves. Nothing else marks that end, and whether the cursor can be seen there is the terminal's affair. On xterm the cursor is a block that turns the colours of its cell around:

- Selecting **to the right**, the cursor stands on the first cell behind the block. Turned around, that cell looks as if it were selected too. The block seems one too long.
- Selecting **to the left**, the cursor stands on a cell of the block. Turned around, it looks as if it were not selected. The block seems one too short.

So on xterm the cursor is there, but it cannot be told from the block. This is from the way xterm draws, not from a picture of the owner's screen.

### What each screen can do

| Screen | Attributes | Its cursor |
| --- | --- | --- |
| VT100 with its video option | bold, underline, blink, reverse, all at once | block or underline, blinks, as set up; cannot be hidden |
| VT100 without that option | one only, underline or reverse | the same |
| VT220 | bold, underline, blink, reverse | the same, can be hidden |
| xterm and its relatives | all, and colour; blink is often switched off | often a block that does not blink |
| PC, colour card | colour; the blink bit may mean a bright background instead | underline, blinks |
| PC, monochrome card | reverse, underline, bold, blink. **Underline and reverse exclude each other** | underline, blinks |

### The options

| | Good | Bad |
| --- | --- | --- |
| A. Leave it to the terminal's cursor | Nothing to do | The present complaint |
| B. Reverse of reverse: the end cell is drawn plain | Simple | To the left it looks as if the block were one shorter; to the right it shows nothing |
| **C. The cursor's cell gets a look of its own** | The same at either end, and on every screen | Two more cells change for a step |
| D. Blink | Was made for this | See below |
| E. Hide the cursor and draw one | Full control | A VT100 cannot hide it; screen readers and magnifiers follow the real cursor |

**Recommended: C**, with the real cursor left where it is. While something is selected, the cell at the cursor is:

- without colour: **bold and underlined, not reverse**. On a blank this is an underline, which can be seen. It works on the monochrome PC card too, because it does not need reverse and underline together. On a VT100 without the video option only the underline is left, if the terminal is set to that.
- with colour: **a pair of its own**, for a blue screen black on yellow. It must be told from the text and from the selection also when a terminal turns it around. The check of colours for OWN-12 covers it.

Calc does the same with the cell of the cursor inside a range. In Write the cell may be the one behind the block; then it is marked just the same, and `Col 12-25` says which the last character is.

**Blink is not wise.** It would work on a VT100 and most PC screens. But xterm and its relatives often have it switched off, on a PC it takes the bright backgrounds away or turns into one, a blinking letter is hard to read, and it cannot be shown in the pictures and tests. And there is nothing blinking in GUS now but the cursor itself. The driver for serial terminals would have to learn it, too.

## 9. What it costs

### The present figures

| | Cycles | Bytes |
| --- | --- | --- |
| Budget for a key | 200,000 | |
| A letter at the end of a line [M] | 112,000; mean 122,293 | 1 |
| A letter within the last line [M] | 134,400; mean 138,880 | 20 |
| A letter in the first of 4 lines [M] | 164,400; mean 180,800; **2 of 10 batches over** | 70 |
| The fields of Write, made and drawn [M] | **152,000** | 17 to 34 |
| of this, asking the editor where the cursor is (`ed_info`) [M] | **88,000 to 112,000** | 0 |
| A byte to the terminal | 493 | |

The bench throws its output away, so 493 cycles for each byte come on top of the last rows.

The fields are not part of a typed key. Write draws them when nobody has typed for 0.3 s (`wr_win_idle`). That has to stay so: with 152,000 cycles they would break the budget for every letter. A cursor key draws them at once, in the first idle time after the key, unless another key is waiting.

### Bytes

| | Today [R] | Proposed |
| --- | --- | --- |
| A letter, while typing | 1 | 1 |
| The fields after the pause: one digit of the column | 20 (VT100), 24 (xterm) | the same |
| The first change | 21 more for `*` with its cursor move | 7 cells for `Changed`, about 27 |
| From Body to a heading | one or two cells of the style | style and letters, 30 to 40 [E] |
| One step more in a selection, VT100 | 39 | 54: the old and the new end cell [E] |
| A lone Esc | 77 | about 105, as the fields are wiped [E] |
| Back to the fields after a hint or message | about 75 | about 110 [E] |
| One letter typed as a suggestion | 145 to 201 | as any letter |

On a plain typed letter **only the column changes**: one digit, at 99 to 100 three. Everything else in the line is compared and not sent. That is 20 bytes, or 20 x 493 = **about 10,000 cycles**, after the pause.

The worst case, the way back from a hint, is 110 bytes or 54,000 cycles. It must not fall on a typed key, since the first of 4 lines has only 20,000 cycles to spare. That is the reason why the fields come back in the pause (section 1).

### Cycles for the fields, after the pause

| | Cycles |
| --- | --- |
| As now [M] | 152,000 |
| The bytes | 10,000 |
| The letters: seven tests of a number that `ed_info` has already | under 1,000 [E] |
| The style's name from the resources instead of from the document | 2,000 to 4,000 [E] |
| The other end of a selection | 0 while the end stays the same. Once, when a selection begins or is made anew, about as much as another `ed_info` |
| **Together** | **about 166,000** [E] |

**It fits.** In the key itself nothing is added, so the measured 112,000 (mean 122,293) at the end of a line stays. The fields stay below 200,000 as a piece of their own, but without much room.

**Recommended with it:** look first why `ed_info` takes 88,000 cycles or more. Its header says "a few thousand". If it can be brought below 40,000, all of this is paid for, and a cursor key shows its place in half the time. A row "a cursor key with its fields" goes into the bench; gate G1 measures no cursor key today.

### DOS

Resident now: `tui_stat.c` has 1,305 bytes of code and about 400 bytes of texts. `show_status` of Write (314 bytes) and of Notes (288) are resident too. Those of Calc, Cards, Plan, Cal and Show are in overlays that are loaded while their program is used.

| | Resident bytes [E] |
| --- | --- |
| `tui_stat.c`: fields with an order to leave them out, whole keys only, tildes, the late return of the fields, a longer text | +300 |
| Write's fields: letters, ranges, style names | +340 |
| Notes uses the same function | -220 |
| One function for the state word, for all programs | +80 |
| The other end of the selection, kept with the view | +60 |
| The cell of the cursor: editor and themes | +90 |
| Title line | +40 |
| **Together** | **about 700, say up to 900** |

- **Can be in overlays:** Calc's range, size and sum; the fields of Show, Cards, Cal, Plan and Term; Desk's descriptions; the line of dialogs; the two seconds at the start of a presentation.
- **Costs nothing resident:** all words and style names, as they are in resources. The file gets smaller.
- **A longer title** takes 40 bytes for each open window from the heap, 960 at most.
- To save: the sum of a selection can be left out of the DOS edition, and the texts of hint, message and menu hint can share their memory (up to 200 bytes).

On a PC the line costs no bytes. It is written to the screen's memory.

### UX-043: the fields lag on DOS

**Confirmed.** `GUS.EXE` under emu2, 44 letters typed at 20 a second: the line still showed `Col  1` without `*`, and the right values came **0.94 s** after the last key. After one burst it was 1.13 s. On the host it is 0.30 s [R].

The fields wait for a pause on every system. But on DOS nothing wakes the program up when the 0.3 s are over, so it sleeps until the tick, which comes once a second (`rest()` in `tui_loop.c`). The remedy is small: whoever waits for the pause asks to be called again in 0.3 s, with `tui_idle_in()`. The owner did not see it because in normal use one second is easily missed.

## 10. What changes in the code and the tests

### Code

| File | Change |
| --- | --- |
| `src/tui/tui_stat.c`, `gustui.h`, `tui_int.h` | The order of section 1; the whole line for hints and messages; fields as pieces with a rank; whole keys only; tildes in messages; a note as a fourth kind |
| `src/tui/tui_win.c`, `tui_paint.c` | Longer titles, the mark for a cut, the zoom mark |
| `src/tui/tui_theme.c`, `gustui.h` | A role for the cell at the end of a selection |
| `src/tui/tui_dlg.c`, `tui_menu.c`, `tui_help.c`, `tui_date.c`, `tui_hmenu.c` | Their hints |
| `src/tui/tui_pal.c` | UX-028: the internal names go, the key column gets 20 cells. My Commands still shows the names |
| `src/app/appdoc.c`, `apptitle.c` | One function for the state word, one for the caption with number and read only |
| `src/edit/edview.c`, `edpaint.c`, `edclip.c` | The other end of a selection in `EdInfo`; the cell of the cursor; `Copied` |
| `src/write/wrwin.c`, `wrnote.c`, `wrfind.c` | The fields; when a note is shown; `No other place found` |
| `src/calc/cawin.c`, `cacmd.c` | Range, size, sum; the name above the sheet; the cell of the cursor |
| `src/notes/ntnote.c`, `src/show/shwin.c`, `shpres.c`, `src/cards/cdmain.c`, `src/plan/plmain.c`, `plquick.c`, `src/cal/clwin.c`, `src/term/tmwin.c`, `src/rec/recbook.c`, `src/desk/dkhome.c` | Their fields, captions and hints. In Show `Space Next  Esc End` for two seconds when a presentation starts (UX-099) |
| `src/res/*.grc`, `src/res/help/*.txt` | The words of section 6. Help pages that explain the line |
| `tools/mk/ovl.hot` | The new functions that run in idle time |

### Tests

| | Count | What |
| --- | --- | --- |
| Gate scripts that read the last line | 11 | `g1.py`, `g2days.py`, `g2power.py`, `g2users.py`, `g2viga.py`, `g2vigb.py`, `g2vigc.py`, `g2vigd.py`, `g2vige.py`, `g2vigf.py`, `g2week.py` |
| Smoke test | 1 | `tools/rig/smoke.py`, for host, DOS and CMMC-68. There is no `tests/smoke` |
| Lines in the gate scripts that name the bottom row itself | 32 | `g2days.py` 6, `g2power.py` 5, `g2week.py` 5, `g2users.py` 4, `g2vigd.py` 4, `g2vigb.py` 3, `g2vigc.py` 3, `g2vige.py` 1, `g2vigf.py` 1 |
| Golden screens (`tests/screens/*.scr`) with something on the last line | 141 | 81 of them with fields. All are made again and looked through once |
| Unit tests that look for words of the last line | 18 | `t_calc_print`, `t_cards`, `t_lin_show`, `t_notes_save`, `t_plan_ui`, `t_scr_gold`, `t_show`, `t_show_tty`, `t_tui_help`, `t_tui_lin`, `t_tui_loop`, `t_tui_menu`, `t_tui_std`, `t_tui_wid`, `t_wr`, `t_wr_note`, `t_wr_page`, `t_wr_sug` |
| Benches | 3 | `b_write.c`, `b_tui.c`, `b_calc.c` |

The counts are from a search for the words, so a few may be missing or too many.

Three things to look out for:

- **`INS` and `READY` stay.** About 65 steps wait for them.
- **`g2power.py` and `g2days.py` tell a finished save by `*`, `+` and `!`** at the end of the line, and `g2vigd.py` by ` saved`. These have to read the new words.
- **`shows()` in `smoke.py` does not tell capitals from small letters.** A step that waits for "saved" would also be content with `Not saved`. Such steps must look at the end of the last row.

New tests: a golden screen for each row of section 3, at 80 and at 40 columns; no tilde on any screen; each letter; each kind of selection; a hint and a message over full fields; the state word for each of the five states in every program; a second window with a long title; and the time until the fields appear on DOS.

## 11. What makes some of the rules hard

1. **The same on every terminal** cannot be had for the text itself. Typewriter and struck-through text look like plain text without colour, and italic looks like underline. The letters are the only cue until OWN-08.
2. **Both ends of a selection**: the editor knows the line and column of the cursor only. The line number of the other end may need its paragraph to be wrapped again, also when it is off the screen. It is done once and kept.
3. **The whole line for a hint** costs up to 110 bytes to go and come back, where about 75 were sent before. That is why the fields come back late.
4. **Comments as messages** collide with the new rule, as said in section 5.
5. **"Undo" in a message** is true only if the window in front is the one that was changed.
6. **A VT100 cannot hide its cursor**, so its own block or underline is always there as well.

## 12. Open points for the owner

1. **Letters for the formats.** `su` and `ss` are yours. For struck through and typewriter I recommend `x` and `t`, because `s` is too close to `su` and `ss`. Agreed?
2. **The letters say what a typed letter will get**, which at the very first character of a bold word is not yet bold. The other way is the format of the character under the cursor. Recommended: what will be typed, as in other word processors.
3. **The last selected character, or the place of the cursor behind it?** Recommended: the last one, so that `Col 12-25` is what is highlighted.
4. **`Saved` when nothing has changed**, or blank as now in Write? Recommended: the word. Blank can also mean that the field was left out.
5. **The end of a selection**: bold and underlined without colour, a pair of its own with colour, no blink. Recommended: yes, with a look at it on your xterm and on a real VT100 before the golden screens are made.
6. **Messages about something that cannot be done**: go after 5 seconds like the others, or stay until a key? Recommended: stay until a key. The user may have been looking at the keyboard.
7. **The sum in Calc**: on both systems, or only on Unix if the space on DOS runs short? Recommended: on both, and first to go if it does.
8. **`S+O`** for suggesting and overwriting at once. It is rare and not plain. The other way is to switch overwriting off while suggesting. Recommended: keep it and explain it in Write's help.
9. **"Second View"** in place of "New Window". Recommended: yes. It says what OWN-10 asked.
10. **Shorter messages.** Some lose a detail on purpose: an export no longer says the number of pages, `Sorted` not the number of rows, a crosstab not how many were made again. Recommended: yes. Strike what you want to keep in the tables of section 6.
11. **`ed_info` first.** Should the search for its cost come before the new fields? Recommended: yes. It is the largest part of the line's cost, and a cursor key gains from it at once.

## Owner's answers (2027-01-01)

The owner answered the points put to him; the others stand as recommended unless he says otherwise.

- **Point 2.** The letters show what a typed letter will get. But moving through text that exists, above all on a monochrome screen, must show its formatting. So, besides the letters on the last line, the view that shows marks (Show Marks) also shows the formatting in the text itself, by tags that are very short and clear. This view is a new item of package C and is to be designed with the fields: the tags, what they cost in width, and how the cursor passes them.
- **Point 9.** "Second View" or "New View"; "New View" is taken, being closer to the present name.
- **Point 6.** Messages about something that cannot be done stay until a key.
- **Point 10.** The shorter messages are accepted, with the details they lose.

## 13. Show Marks: the formatting in the text

Added on 2027-01-01, after the owner's answer to point 2. `view.marks` showed paragraph marks and tabs; now it shows the formatting of the characters as well. It is in the View menu of Write, Show and Notes, its key is `Alt+*` (`Esc *` on a VT100) as before, and the setting `marks` keeps it.

### The tags

A tag stands where the formatting changes and names what holds **from there on**, in the letters of the last line: `b` `i` `u` `t` `x` `su` `ss`. Where nothing holds any more the tag is `/`. It looks like no text does: black on green with colour, dark on light (reverse) without. In this table a tag stands in brackets, which the screen does not show.

| Text | On the screen |
| --- | --- |
| a **bold** word | `a [b]bold[/] word` |
| a ***bold and italic*** word | `a [bi]bold and italic[/] word` |
| **bold *and italic* too** | `[b]bold [bi]and italic[b] too` |
| H₂O | `H[ss]2[/]O` |

- One format takes one cell, or two for `su` and `ss`; formats that come together are one tag. So a word in bold needs two cells more.
- There is no tag at the end of a paragraph: it ends all formatting, and the paragraph mark `¶` is there.
- **Each line stands for itself.** It begins without formatting, so a line in which a run goes on begins with its tag, and a line that ends within a run has nothing at its end. Otherwise one would have to look for the last tag above, which may be off the screen.
- No letters for what has a look and a name of its own already: paragraph styles, footnotes, fields, comments, suggestions. No tags in the rows of a table: their columns have a width.
- Within a selection a tag is dim and not highlighted: it is not part of what is selected.

Braces, `b{bold}`, were the other way. They need three cells for a word and four for `su`, they nest when formats overlap, and braces are text that people type.

### Width

Tags are cells of the line, as tabs are. The line is broken where text and tags reach the edge, so with marks shown a paragraph can have more lines than without, and it breaks differently from paper. Without that the end of the line would be off the screen. A tag goes with the character behind it and is never parted from it.

`Ln` counts the lines on the screen. `Col` counts characters without tags: it is the same with and without marks as long as the line begins at the same place.

### The cursor and the mouse

- The cursor passes a tag in one step, with the character behind it. There is no place "on" a tag, so Del and Backspace cannot delete one.
- It stands **in front of** the tag, because that is where a typed letter goes and what it will look like: behind `bold`, before `[/]`, a letter is bold. At the beginning of a line it stands behind the tag.
- Up and Down aim at the cell on the screen, as always.
- A click on a tag puts the cursor at the character behind it. So does dragging.

### What it does not touch

Tags exist only while a line is laid out, painted or asked for a cell. They are not in the document: files, the clipboard, Find, printing, the preview and export know nothing of them, and the page breaks on paper stay where they are.

### What it costs

Nothing while marks are off but one test for each line laid out or painted. While they are on, laying out a line takes longer, because the attributes are read with the text. A letter typed within a run or within plain text only moves the rest of its line, as without marks; one that makes a tag come or go lays out its line again. On DOS the code (`src/edit/edtag.c`) is in the overlay of the editor that is there while one types.

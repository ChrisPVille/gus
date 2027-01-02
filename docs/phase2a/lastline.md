# The last line, the title line and Show Marks

How the last line of the screen works in every program, and the title of a window. Accepted by the owner and built in Phase 2A; this describes what is there. The code is `src/tui/tui_stat.c` (the line), `src/edit/edstat.c` (the fields of a text), `src/calc/castat.c` (those of Calc), `tui_win_caption()` in `src/tui/tui_win.c` (titles) and `src/edit/edtag.c` (Show Marks). The words are in `src/res/*.grc`, and only there.

The first draft compared three layouts, counted 227 wordings of messages and estimated the costs. Git has it (commit b8447c4).

## 1. The rules

1. The last line says **where you are and what state the work is in**. When something else has to be said, that takes its place for a moment.
2. Only one of these is shown, the first that there is:

   | | What | Takes | Until |
   | --- | --- | --- | --- |
   | 1 | **Hint**: help on the open menu, a lone Esc, the first key of two, moving a window, choosing a date, a dialog | the whole line | the thing it is about is over |
   | 2 | **Message**: something was done, or cannot be done | the whole line | the next key, or 5 seconds |
   | 3 | **Note**: the comment or suggestion at the cursor, or the name of a character this screen cannot draw | the whole line | the cursor leaves the place, or something is typed |
   | 4 | **Fields, with the keys** | fields right, keys left | |

3. **Fields go before keys.** A key that does not fit is left out whole, with its name. No word is cut in half.
4. When the line is too narrow for all fields, they go in a fixed order (section 4), the same in every program.
5. Each field has a **fixed place and width**. The eye finds it, and little is sent when it changes.
6. Everything is **said in letters**. Colour and bold only repeat it.
7. Modes are in capitals (INS, READY). States are words (Changed).

Details that follow:

- A message goes with the next key, but the fields are drawn again only when the typing pauses (0.3 s). They cost most of a key's budget; so they never fall on a typed key, and a message is not gone before it was seen. A cursor key draws them in the first idle time.
- A message that nobody asked for (a reminder, a finished print job) stays at least 2 seconds, even if the user is typing. A reminder stays until it can have been read: until a key that comes after those 2 seconds and after a pause in the typing.
- A message about something that cannot be done stays until a key.
- A message that the user must not miss, such as that a colleague has overwritten his work, is bold and in the colours of an error. It opens no box.
- A note is shown when the cursor comes to a comment or suggestion and rests for 0.3 s, not for a suggestion that is being typed.
- When a menu opens, fields that are behind a wide gap (5 blanks) and not near its help text stay, which spares bytes on a serial line. A longer help text takes them away until the menu is closed. On a PC the text has the whole line.

## 2. The zones

From left to right, at 80 columns in Write. Columns are counted from 0; the first and the last stay blank.

| Zone | Columns | Width | Shows |
| --- | --- | --- | --- |
| Keys | 1-8 | 8 | `F1 Help`; more at 132 columns |
| Place | 11-42 | 32 | page, paragraph, line, column, and both ends of a selection |
| Style | 45-54 | 10 (15 from 100 columns on) | the style by name |
| Formatting | 56-63 | 8 | letters |
| Mode | 66-68 | 3 | INS, OVR, SUG, S+O; REC while a macro is recorded |
| State | 70-78 | 9 | Saved, Changed, Saving, Not saved, Read only; for a shared document the words of section 5 |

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
| Enter Edit  Ctrl+N New  Del Delete  Ctrl+F Find         12 of 200    Changed   |  Cards
| Enter Open  Ctrl+N New  d w m a View  t Today 2027-01-01  12 events  Saved     |  Cal
| Ctrl+N New  Enter Edit  Space Done  1-4 View            2 of 14      Changed   |  Plan
| F6 List          Par   2 Ln  1 Col 13       Body       b         INS Changed   |  Notes, the text
| Type to find  Enter Edit  Ctrl+N New  Ctrl+D Delete  F4 Tags                   |  Notes, the list
| F10 Menu                           COM1 9600 8N1       Connected     Capturing |  Term
| Tab Next link  Enter Follow  Bksp Back  PgDn More  Esc Close                   |  Help
| Tab Next  Enter OK  Esc Cancel  F1 Help                                        |  A dialog
| Write the document to its file                                                 |  An open menu
| Deleted Carla Zimmer   Ctrl+Z Undo                                             |  A message
```

The key names of a VT100 are longer (`Esc 8 Delete`). Then fewer keys fit, and rule 3 decides: a key is there or not there, never a part of it. `PF2 Help` just fits in Write.

The File menu is in view on the top line, so `F10 Menu` is the first of the two to go. Help stays.

### 132 columns

The fields stay as they are, at the right. The room goes to more keys, and to the style's name.

```
| F1 Help  F8 Select  F7 Spelling  Ctrl+F Find             Pg   3 Par  12 Ln  2 Col 13       Body                      INS Changed   |  Write
| F1 Help  F8 Select  F7 Spelling  Ctrl+F Find             Pg   3 Par  12 Ln  2 Col 12-25    Body            bu        INS Changed   |  selection in one line
| F1 Help  F2 Edit  Ctrl+G Go To                                C3                                        Sheet1    READY  Saved     |  Calc
| Enter Edit  Ctrl+N New  Del Delete  Ctrl+F Find  F4 Category                                                12 of 200    Changed   |  Cards
| Enter Open  Ctrl+N New  d w m a View  t Today  Del Delete                                         2027-01-01  12 events  Saved     |  Cal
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
| Ctrl+N New      2 of 14      Changed   |  Plan
|    Col 13      b         INS Changed   |  Notes, the text
| Type to find  Enter Edit  Ctrl+N New   |  Notes, the list
| F10 Menu                 Connected     |  Term
| Tab Next link  Enter Follow  Bksp Back |  Help
| Tab Next  Enter OK  Esc Cancel         |  A dialog
| Write the document to its file         |  An open menu
| Deleted Carla Zimmer   Ctrl+Z Undo     |  A message
```

## 3. The fields of each program

### Write

| Field | Shows |
| --- | --- |
| `Pg` | The page. Blank until the pages are counted. The first to go if a selection makes the numbers long |
| `Par` | The paragraph in the document |
| `Ln` | The line on the screen within the paragraph |
| `Col` | The column, set at the left of its field: `Col 13`, so that `Col 12-25` begins at the same place |
| Style | `Body`, `Heading 1` to `Heading 4`, `Title`, `Caption`, `Quotation`, `Code`, `Bullet`, `Bullet 2`, `Bullet 3`, `Number`, `Number 2`, `Number 3`, `Table row`, `Table head`. A style of the document's own has the name it was given; one that is too long ends in `>` |
| Style, in special text | `Footnote` or `Field` when the cursor is in one |
| Formatting | See below |
| Mode | `INS` insert, `OVR` overwrite, `SUG` suggesting changes. Suggesting and overwriting together is `S+O` |
| State | See section 5 |

**The letters.** These are all the character formats that Write has (`TXA_*` in `src/text/gustext.h`). There are no small caps and no coloured text in Write.

| Letter | Format | How a VT100 draws the text |
| --- | --- | --- |
| `b` | bold | bold |
| `i` | italic | underlined |
| `u` | underline | underlined, the same as italic |
| `t` | typewriter | **nothing to see** |
| `x` | struck through | **nothing to see** |
| `su` | superscript | bold and underlined |
| `ss` | subscript | bold and underlined, the same as superscript |

They stand in this order and without blanks, so all at once is `biutx su`, 8 cells. They are essential on a monochrome screen: five of the seven cannot be told from each other there, or cannot be seen.

The letters are for what was **set on the characters**. That a heading is bold is said by the style's name. Without a selection they say what a typed letter will get: Ctrl+B with nothing selected shows `b` at once. With a selection they are those of its first character.

**A selection** shows both ends of every number that differs. The end is the last character that is selected, not the place behind it. So `Col 12-25` is 14 characters, and one character is `Col 12-12`, which tells it from no selection.

| Selected | Shown |
| --- | --- |
| In one line | `Pg   3 Par  12 Ln  2 Col 12-25` |
| Over lines of a paragraph | `Pg   3 Par  12 Ln 2-4 Col 12-25` |
| Over paragraphs | `Par 12-15 Ln 2-1 Col 12-25` |
| Over pages | `Pg 3-4 Par 12-15 Ln 2-1 Col 12-25`; if that is more than 32 cells, without the page |

The first number is always the beginning of the selection in the text, whichever end the cursor is at. In `Ln 2-1` the second line number is smaller because lines are counted in their paragraph.

### Calc

| Field | Width | Shows |
| --- | --- | --- |
| Cell or range | 13 | `C3`, or `A1:C3` while more than one cell is selected. The name above the sheet shows the range as well |
| Size and sum | 27 | `3x3  Sum 1,284.50`: rows, columns, and the sum of the numbers, for up to 500 cells with contents. Without a selection: `Calculating` while it goes on, `Not calculated` if results are old; else blank |
| Sheet | 9 | its name; a longer one ends in `>` |
| Mode | 6 | `READY`, `ENTER`, `EDIT`, `POINT`, `SELECT` |
| State | 9 | as everywhere |

### The others

| Program | Fields |
| --- | --- |
| Show | slide and number of slides, layout, formatting, mode, state |
| Cards | `12 of 200`, state |
| Plan | `2 of 14`, state |
| Cal | day, number of events, state; `t Today` among the keys |
| Notes | in the text: as Write, without the page. In the list: none |
| Term | line, speed and form; connected or not; `Capturing`; `Lost 12` if characters were lost |
| Desk | no fields. On the left what the highlighted entry is (`Cards: names, addresses, telephone`), on the right the keys |
| Files, Help | keys only |
| Dialog | `Tab Next  Enter OK  Esc Cancel  F1 Help` |
| Menu | the help text of the highlighted command |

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

## 5. One vocabulary

### State words

| Word | Meaning |
| --- | --- |
| `Saved` | Nothing has changed since the last save. Blank for a new document without a name in which nothing was typed |
| `Changed` | Changed since the last save. The work is in the journal |
| `Saving` | Safe in the journal; GUS is still writing the file |
| `Not saved` | Safe in the journal, but the file could not be written. GUS tries again |
| `Read only` | The mode is blank then |

A shared document says `Shared`, `Sending`, `Joining`, `Reading`, `OFFLINE` or `COPY` there; [server.md](../phase3/server.md), 5.6, has the meanings. A state in capitals is bold.

### How a message is built

1. **Something was done**: one word, then what it was done to. `Deleted Carla Zimmer`, `Changed: 12 cells`.
2. **If it can be undone here**, the key comes after it: `Ctrl+Z Undo`. Never "takes it back".
3. Undo is offered only when it works in the window in front. A task added to Plan from another window does not offer it.
4. **Nothing to act on**: `No ... here`. **Looked for and not there**: `Not found: ...`.
5. **Something goes on**: `Reading ...`, a blank and three dots.
6. **Something is not possible**: what to do first, if there is such a thing.
7. No full stop at the end, no quotation marks around names, and no message longer than 78 characters. A name that is too long is cut in the middle of the message with `>`, never the key at the end.

### Key names

- A key is written `~%s~` or `~Enter~` in a resource, and **no tilde ever reaches the screen**. `tui_status_msgf()` marks keys by the tildes of its format only; those of its values (`~/notes`) are shown as they are.
- The name of a key is bold or coloured. It can be told without that as well, because it stands before a word with a capital: `F7 Spelling`, `Ctrl+Z Undo`.
- The same verbs everywhere: `Enter Open` (or `OK`, where something is confirmed), `Esc Close` for menus and windows, `Esc Cancel` where something is given up.

## 6. The title line

```
|═══════════════════ report.gw - Survey of the Small Bridges ═════════════════v══|
|══════════════════ report.gw:2 - Survey of the Small Bridges ════════════════v══|
|═════════════ report.gw (read only) - Survey of the Small Bridges ═══════════v══|
|═══ garden.gw:2 - The Garden in Its First Year, with a Long Title and a Sec>═v══|
```

1. The order is **file name, number of the window, read only, title**. What identifies the window comes first and is never cut.
2. The number is there as soon as a document has two windows, `:1` and `:2`. If one is closed the number goes.
3. The title has the room that there is, and a cut is marked with `>`.
4. The mark is `v` when the window fills the screen and `^` when it does not. It is a place to click; where there is no mouse there is none. The help page "Windows" explains it.
5. The command is **New View**, and a message says once more what it did: `New view of report.gw: a change shows in both`.

## 7. The end of a selection

GUS puts the terminal's own cursor at the end that moves. Whether it can be told from the block is the terminal's affair: on xterm it turns the colours of its cell around, so the block looks one cell too long or too short. So while something is selected, the cell at the cursor has a look of its own (`TR_TEXT_HEAD`), in Write, Notes, Show and Calc:

- without colour: **bold and underlined, not reverse**. This works on the monochrome PC card too, which cannot have reverse and underline together.
- with colour: **a pair of its own**.

It never blinks. Blinking is often switched off on xterm, takes the bright backgrounds away on a PC, is hard to read, and cannot be shown in pictures and tests.

In Write the cell may be the one behind the block; `Col 12-25` says which the last character is.

## 8. Show Marks: the formatting in the text

`view.marks` shows paragraph marks, tabs and the formatting of the characters. It is in the View menu of Write, Show and Notes, its key is `Alt+*` (`Esc *` on a VT100), and the setting `marks` keeps it.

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

Nothing while marks are off, but for one test for each line laid out or painted. While they are on, laying out a line takes longer, because the attributes are read with the text. A letter typed within a run or within plain text only moves the rest of its line, as without marks; one that makes a tag come or go lays out its line again. On DOS the code (`src/edit/edtag.c`) is in the overlay of the editor that is there while one types.

## 9. What the owner decided (2027-01-01)

- **Point 2.** The letters on the last line show what a typed letter will get. Moving through text that exists, above all on a monochrome screen, must show its formatting; that is why Show Marks has the tags.
- **Point 6.** Messages about something that cannot be done stay until a key.
- **Point 9.** "New View" and not "Second View", being closer to the name of before.
- **Point 10.** The shorter messages are accepted, with the details they lose: an export does not say the number of pages, `Sorted` not the number of rows.
- The other points stand as recommended: `x` and `t` for struck through and typewriter; the last selected character, not the place behind it; `Saved` and not a blank; the cell of the cursor without blinking; the sum in Calc on both systems; `S+O`.

Bold, italic and the rest drawn in the same way on every terminal (OWN-08) is a later item, in [TODO.md](../TODO.md).

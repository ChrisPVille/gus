# Characters outside ASCII: a proposal

For the owner to decide (UX-009, UX-105, UX-109; package D of [phase2a.md](../history/phase2a.md)). Nothing here is built, and no code was changed.

Where a statement comes from:

- **[T]** read in this tree, or tried with a host build of it on 2027-01-01
- **[K]** knowledge about terminals, code pages and printers; not checked on a device
- **[?]** not certain; check before code depends on it

Sizes in bytes and cycles are estimates unless a source is named.

**Later than this (2027-01-02):** steps 1 to 5 are built. What is built for characters outside the set, and the plan for steps 6 to 8 and after, are in [../characters.md](../characters.md), which replaces sections 7 (from step 6 on) and 8 here. The owner's answers at the end of this page stand, but for the rule that a typed character is not entered until step 8.

## The proposal in short

| | |
| --- | --- |
| In memory | One byte a character, as now. The set is named: **the GUS set**, 218 characters, which is Windows code page 1252 |
| On disk | **UTF-8**, with the line `%charset utf-8` in the file. Old files are still read |
| Beyond the set | A **named character** in plain ASCII, `\c{alpha}` in a Write file. It is never lost, and no screen has to draw it |
| On the screen | One translation layer in the screen drivers. Each character has one cell: the real one, or a close ASCII one that is **marked**. The last line names what is under the cursor |
| Typing | What the terminal or keyboard can send, and a Compose command that works on every terminal |
| Steps | Eight. The first two end the damage that UX-009 found |

## 1. The problem

1. GUS keeps one byte a character and takes it for Latin-1. Nothing between the keyboard and the file says so.
2. A **VT100** has ASCII, a British set, and the graphics set with a few signs: ° ± · £ π ≤ ≥ ≠ [K].
3. A **VT220** adds the DEC Multinational set (MCS). It is nearly Latin-1, but not quite [K]. It lacks ¦ ¨ ¬ ® ¯ ´ ¸ ¾ Ð × Þ ð ÷ þ Ý ý. It has Œ œ Ÿ, which Latin-1 lacks. ¤ and ÿ are in other places, so a Latin-1 × sent to it shows as Œ.
4. A **VT320** and later also have Latin-1 itself [K].
5. A **PC** shows code page 437 from its ROM. It lacks 42 letters of Latin-1, among them À Á È Ê Ó Ø ø ã õ [T, computed], and the codes of the others differ. Code page 850 has all of Latin-1, but must be loaded.
6. **xterm and modern emulators** expect UTF-8. A single byte above 127 is an error there and shows as �.
7. **Linear mode** sends text to a screen reader. It goes through the same terminal or PC, with the same limits.
8. **Printers** are ahead of the screen: PostScript and PDF have the whole GUS set already [T].
9. No screen kind but UTF-8 has curly quotes, long dashes, the ellipsis or the euro. Code page 858 has the euro alone.
10. So GUS must store more than some users can see, and must tell them when they see a stand-in.

### What each screen can show

**yes**: the character itself. **sub**: a close stand-in. **no**: nothing close enough, `?` or a name. The two PC columns are computed from the code pages, except the § and • that are drawn by writing the glyph codes 21 and 7 to video memory [K]. The two VT columns are [K].

| | VT100 | VT220 (MCS) | VT320+ (Latin-1) | PC 437 | PC 850 | UTF-8 | PS, PDF |
| --- | --- | --- | --- | --- | --- | --- | --- |
| é è ê ä ö ü ñ å | sub | yes | yes | yes (è ê ë small only; É but not È Ê) | yes | yes | yes |
| á í ó ú | sub | yes | yes | yes (no Á Í Ó Ú) | yes | yes | yes |
| ã õ | sub | yes | yes | sub | yes | yes | yes |
| ß | sub | yes | yes | yes | yes | yes | yes |
| ø | sub | yes | yes | sub | yes | yes | yes |
| œ | sub | yes | sub | sub | sub | yes | yes |
| € | sub | sub | sub | sub | sub (858: yes) | yes | yes; an old printer shows E |
| £ | yes, graphics set | yes | yes | yes | yes | yes | yes |
| § | sub | yes | yes | yes, glyph 21 | yes | yes | yes |
| ° ± | yes, graphics set | yes | yes | yes | yes | yes | yes |
| × | sub `x` | sub `x` | yes | sub `x` | yes | yes | yes |
| ÷ | sub `/` | sub `/` | yes | yes | yes | yes | yes |
| ½ | no | yes | yes | yes | yes | yes | yes |
| “ ” ‘ ’ | sub `"` `'` | sub | sub | sub | sub | yes | yes |
| – — | sub `-` | sub | sub | sub | sub | yes | yes |
| … | sub `.` | sub | sub | sub | sub | yes | yes |
| • | sub `·` | sub `·` | sub `·` | yes, glyph 7 | yes, glyph 7 | yes | yes |
| © | sub `C` | yes | yes | sub `C` | yes | yes | yes |
| ™ | sub `T` | sub | sub | sub | sub | yes | yes |
| µ | sub `u` | yes | yes | yes | yes | yes | yes |
| π | yes, graphics set | yes | yes | yes | no | yes | with the Symbol font |
| α Σ Ω and other Greek | no | no | no | some (α Γ π Σ σ τ Φ Θ Ω δ φ ε) | no | yes | with the Symbol font |
| ≤ ≥ | yes, graphics set | yes | yes | yes | no | yes | with the Symbol font |
| Box drawing | yes, graphics set | yes | yes | yes | yes, in part | yes | not as text |

"UTF-8 yes" assumes that the font of the emulator has the character.

## 2. What exists today

### The specification and the decisions [T]

| Source | What it says |
| --- | --- |
| spec.md, baseline table | "English, 7-bit ASCII. No wide characters and no UTF-8 decoding" |
| FF-1 (Phase 1, built) | Files are ASCII. Bytes above 127 are kept as they are and not interpreted |
| FF-3, FF-4 | What a reader does not understand is kept. A major version it does not know is refused |
| Roadmap, Phase 5 (Stretch) | "Latin-1, UTF-8" |
| PR-22 (Stretch) | Text outside ASCII, with downloaded fonts |
| decisions.md, 2026-12-29 | Printing of Latin-1 and code page 1252 was built early and is kept. Screen and keyboard do not convert. Typing accents waits for Phase 5 |
| RELEASE-0.2.0-alpha1.md | "Typing accented letters" is listed under what is not in it |

Accepting this proposal moves a part of Phase 5 into Phase 2A. That needs a line in decisions.md.

### The internal set as it really is

**One byte a character. 32 to 126 are ASCII. 160 to 255 are Latin-1. 128 to 159 have no single meaning:** the print core takes them as code page 1252, the importers use one of them (the bullet, 0x95), and the screen shows `?` for all. A file holds these bytes unchanged and does not say what they are. [T]

| Part | What it does with bytes above 127 [T] |
| --- | --- |
| Text store (`src/text`) | One byte a character. Positions, operations and the journal count bytes |
| Screen cell (`ScrCell`) | 3 bytes: character, mono attribute, colour. Codes 1 to 31 are line drawing |
| `scr_tty.c` | VT100: `?`. VT220 and xterm: 160 to 255 are sent as they are, as Latin-1. 128 to 159: `?`. No UTF-8, no MCS |
| **Write's and Notes' text (`edpaint.c`)** | **`?` for everything above 126, on every screen.** So é shows as `?` in Write even on a screen that has it. Tried: `café` shows as `caf?` on vt100, vt220 and xterm; in Calc on vt220 the letter is sent |
| `scr_pc.c` | The byte goes to video memory as it is. A Latin-1 é (233) shows as Θ outside of Write |
| `scr_lin.c` | As the terminal; on a PC the byte as it is |
| `scr_key.c` | Each byte above 127 is a key of its own. A é typed on a UTF-8 terminal is two characters |
| PC keyboard | The code of the code page is stored. é is 130 there, which is stored and later printed as a low quote |
| Printing (`pr_chars.c`) | The best part: tables for ASCII, Latin-1, 437, 850, UTF-8 and the PDF titles, with stand-ins. A setting `print.charset` |
| vCard, iCalendar (Cards, Cal, Plan) | UTF-8 is read and written, by three separate converters. What Latin-1 lacks becomes `?`; Cal makes plain quotes and dashes of the curly ones. 128 to 159 are written as control characters, which is wrong |
| RTF, mail merge data | RTF reads 1252, 437, 850, Macintosh and `\u`; curly quotes become plain. Mail merge data is decoded as UTF-8 |
| CSV in Calc and Cards, text and Markdown in Write | The bytes are taken as they are. **A UTF-8 file comes in as `cafÃ©`**, in Calc too if it has a byte order mark. Tried with CSV and text |
| SYLK, dBase | SYLK: UTF-8 if it can be that. dBase: 437, 850 or 1252 by its header; 850 is written |
| WK1 | 160 and up are kept; 128 to 159 become `?` |
| HTML of Notes | `&#233;`. Right, but for 128 to 159 |
| TeX, troff | Latin-1. 128 to 159 become `?` |
| Spelling (`gsd`) | ASCII words only. A word with an accent is skipped, not marked. 'café' is not in the list |
| Hyphenation | A word with an accent is not hyphenated |
| Capitals and small letters | ASCII only. `UPPER("café")` is `CAFé`. Find without regard to case finds É only as É |
| Sorting | By the byte. Émile comes after Zoe, in records and in Calc |
| Characters accessory | 32 to 126 and 160 to 255, sent raw. It inserts the right byte |
| Binary viewer (`dkview.c`) | A dot below 32 and for 127; everything above is sent raw (UX-105) |
| Term | 8 bits through, no MCS and no UTF-8 |
| File names | Bytes, as the system has them. Names GUS makes are ASCII; accented letters are dropped |
| versions.md | Says that a title is "UTF-8"; nothing makes it so |

## 3. Part A: storage

### The options

Numbers used [T]: typing in the first of four lines costs 180,000 cycles on average of a budget of 200,000, and some batches are over it already. Opening 100 KB costs 8.8 M against 8 M. DOS has 4,430 resident bytes free, and about 300 KB for documents.

| | 1. Latin-1 everywhere | 2. Latin-1 and an escape | 3. UTF-8 in memory and on disk | 4. UTF-8 on disk, **one byte in memory** | 5. 16 bits in memory |
| --- | --- | --- | --- | --- | --- |
| Holds | 191 characters; no € “ ” — œ | Anything | All of Unicode | 218, and names for the rest | 65,536 |
| Memory a character | 1 | 1, rarely 3 | 1 to 3 | 1 | 2 |
| Text store | As now | A character may have 3 bytes; no edit may cut it | The same, and more often | As now | New chunks; twice the memory. 100 KB of text needs 200 KB |
| Screen cell | 3 bytes | A wider cell, or a table | A wider cell | 3 bytes | 4 bytes; 4 KB more for the two screens of 80 by 25 |
| A key in ASCII text | No change | A test at every cursor move | Columns are no longer bytes: each move and wrap has to count. Likely over the budget | No change | Twice the bytes moved and compared. Likely over the budget |
| DOS resident | 0 | 1 to 2 KB | 2 to 4 KB, as the editor is resident | 1.5 to 2 KB for all steps | 3 KB or more |
| Limits of fields (255 bytes in a cell) | As now | Fewer characters than bytes | The same | As now in memory | Twice the buffers |
| Files of alpha1 | No change | Kept | Must be converted | Read as they are, written as UTF-8 | The same as 4 |
| Old GUS reads new files | Yes | Shows the escape | Shows `Ã©`, loses nothing | Shows `Ã©`, loses nothing | The same as 4 |
| Exchange NetBSD and DOS | Same bytes | Same bytes | Same bytes | Same bytes | Same bytes |
| Other programs (vi, grep, git) | See rubbish on a UTF-8 system | See rubbish | Right | Right | Right |
| Sync protocol | Positions are characters | Positions can fall inside one | The same | Positions are characters | Positions are characters; the wire needs a second form |
| Sort, case, search | A table of 128 bytes | The table and special cases | Decoding in each loop | The table | A table for each block of letters |
| Spelling, hyphenation | As now, or a dictionary with accents later | The same | Words must be decoded | As for 1 | Everything widened |
| Printing | As now | More cases | Decoding | As now: the print core uses this set already | Decoding to the fonts' 8 bits |

### The repertoire

Full Unicode is not wise here. The fonts that GUS prints with do not have it, a VT100 cannot show it, and it would bring combining marks, wide characters and text from right to left. A bounded set is honest about what works from end to end.

**The GUS set**: 95 ASCII, 96 of Latin-1, and the 27 that code page 1252 adds:

```
€ ‚ ƒ „ … † ‡ ˆ ‰ Š ‹ Œ Ž ‘ ’ “ ” • – — ˜ ™ š › œ ž Ÿ
```

Why this one:

- It writes English, French, German, Spanish, Portuguese, Italian, Dutch, Danish, Norwegian, Swedish, Finnish, Icelandic and Irish in full. [K]
- PostScript, PDF and RTF use it already. It is what RTF, CSV and dBase files of Windows mean. [T]
- It fits one byte. The bytes already in journals, clips and old files keep their meaning.

It does not hold Polish, Czech, Hungarian, Turkish, Romanian, Greek or Cyrillic. Single letters of these, and mathematics, are named characters. Whole documents in these languages are not a goal.

**Named characters** stand for what is outside the set. In a `.gw` file `\c{alpha}` is already legal: alpha1 keeps an unknown mark unchanged and writes it back (gw.md). Its name is ASCII. What has no name gets its number, `\c{u+0159}`.

### Recommended: option 4

- It is the only one that costs nothing on a key and is right for other programs.
- The disk form is open. If memory ever holds more than one byte a character, the files do not change again.
- It contains the owner's idea: an expanded set in the file, a translation for what the user sees, and names in the manner of TeX for the rest.

### How the files change

- The first line stays as it is, version 1. The new line `%charset utf-8` follows it when the file has a character above 127. A file in plain ASCII stays the same, byte for byte.
- **With the line**, the file is UTF-8. A byte that is not valid UTF-8 is taken as code page 1252. That happens when alpha1 has edited a new file.
- **Without the line** it is an old file, in code page 1252. One exception: bytes that are valid UTF-8 for a character of the GUS set are taken as that character. This repairs most of what testers typed on UTF-8 terminals with alpha1. A real old text with the same bytes is very unlikely.
- alpha1 opens a new file, keeps the line (FF-3) and shows `Ã©`. It does not damage the text.
- The journal, the clips and the sync packets keep one byte a character, in the GUS set. Their formats do not change; their descriptions get a sentence. This also means that two machines with alpha1 and alpha2 do not see false conflicts in records.
- FF-1 in the specification gets a new wording.

Two formats need care, and are a step of their own:

| Format | Why |
| --- | --- |
| `.grf` | Records stay in memory as they are in the file, and the index `.gi` holds their lengths. With UTF-8 the two differ |
| `.gc` | The `%m` lines hold places and lengths of texts, counted in bytes of the file. A line has at most 3,000 bytes, and 255 characters can now take 765 |

## 4. Part B: presentation

### One layer, in the drivers

Programs draw characters of the GUS set into cells, as now. Only the driver knows the screen. It has a table for the 128 upper codes: what to send, from which set, and whether that is a stand-in. ASCII does not touch the table: the fast loop of `scr_tty.c` already stops at codes from 127 on [T].

| Screen | How a character is sent |
| --- | --- |
| UTF-8 | 2 or 3 bytes. Frames stay as they are, in the graphics set with one byte each |
| VT320 and later | Latin-1 in the upper half: `ESC - A` puts it into G1, `ESC . A` into G2 [K]. GUS uses G1 for frames, so G2 is the one. The 27 others are stand-ins |
| VT220 | MCS is in the upper half after power-on [K]. GUS sends the codes of MCS, which are not always those of Latin-1 |
| VT220 on a 7-bit line | `ESC N` and the 7-bit code, 3 bytes, takes one character from G2 [K] |
| VT100 | ° ± · £ from the graphics set, where GUS is for frames anyway. All others are stand-ins |
| PC | Code page 437, 850 or 858 by table, straight to video memory |
| Linear mode | As the terminal or PC under it. Stand-ins are not marked: there are no attributes |

Two characters are special on every screen. The no-break space is sent as a space, and the soft hyphen as `-`: terminals do not agree on the width of the latter [K].

### How GUS learns what the screen has

The first that gives an answer wins.

| | Source | Worth |
| --- | --- | --- |
| 1 | The setting `screen.charset`, also in the Settings dialog: auto, ascii, dec, latin1, cp437, cp850, utf8 | The user's word |
| 2 | DOS: the code page from the system (`os_codepage`, there already [T]) | Good from DOS 3.3 on. A card whose font was not loaded still shows 437 [K], so the setting stays needed |
| 3 | Unix: `LC_ALL`, `LC_CTYPE`, `LANG` with "UTF-8" in them | Good on a modern system. Often not set over a serial line or on a CMMC-68 |
| 4 | A probe at the start, on terminals of the xterm class: send é in UTF-8 and ask for the cursor's place (`ESC [6n`). One column: UTF-8. Two: 8 bits | Reliable [K]. GUS does not wait for the answer: when it comes, the screen is drawn again. The cursor must be in row 2, since an answer for row 1 looks like Shift+F3 |
| 5 | "What are you" (`ESC [c`): 62 in the answer is a VT220, 63 a VT320, 64 a VT420 [K] | For types called vt220 and up. Emulators often claim more than they are |
| 6 | `TERM` alone | vt100 and unknown: ASCII. vt2xx: MCS. xterm class: ASCII until 3 or 4 says more |

The answerback message is not used: it is a text that the owner of the terminal sets, and is mostly empty [K].

The rule behind it: **never send a byte above 127 to a screen that is not known to take it.** A wrong guess then costs accents, not a broken screen.

### What the user sees for a character the screen lacks

Three forms were compared.

| | A. One cell, a marked stand-in | B. A tag in the text | C. `?` in one cell |
| --- | --- | --- | --- |
| Looks like | caf**e** (e marked) | caf{e'} | caf? |
| Line wrap, cursor, columns | Unchanged | Tag is 4 or more cells: lines break elsewhere than on other screens, the cursor jumps, tables and Calc's columns do not line up or overflow | Unchanged |
| Cost of a key | None for ASCII | A width for each character in wrap and cursor code, which is resident | None |
| Easy to read | Yes | In a French text hard | No |
| Honest | If marked, and named on the last line | Fully | Says only that something is there |

And three styles for a tag, where one is needed:

| Style | `Zoë, café, Ångström, €, α` | Cells for é | For | Against |
| --- | --- | --- | --- | --- |
| TeX | `Zo\"e, caf\'e, \AA ngstr\"om, \euro, \alpha` | 3 | Known, short | No visible end; the accent comes before the letter; a file path has backslashes too |
| Braces | `Zo{e"}, caf{e'}, {A*}ngstr{o"}m, {euro}, {alpha}` | 4 | Clear beginning and end; the letter comes first; the same two signs as for Compose | Braces can be in a text |
| HTML | `Zo<euml>, caf<eacute>, <Aring>ngstr<ouml>m, <euro>, <alpha>` | 8 | Names many know | Too wide; looks like markup |

**Recommended: A for the 218 characters of the set, and the braces style for named characters and on the last line.**

- **Stand-in**: the letter without its accent, `E` for €, `x` for ×, `-` for a dash. Where the look-alike would say something else it is `?`: ½, ±, ‰, ³. That table exists, in `pr_chars.c`.
- **Mark**: underline, which even the plainest screen can show. In underlined text it is the other way round: the stand-in has no underline. On a PC with colours, which has no underline, it is a colour of its own in the theme. Plain quotes and dashes for the curly and long ones are not marked; they mislead no one.
- **Last line**: with the cursor on such a character: `é {e'} e acute`. This works without any attribute, and in linear mode.
- **A named character** is stored as a name, so it has several cells on every screen: `{alpha}`, drawn like a field. No layout depends on the screen. Write and Notes treat it as one thing for the cursor and Delete.
- **The mark can be switched off** in Settings, for a user who writes French on a VT100 all day.

The price of the mark: on a VT100 each marked letter costs 7 bytes more. Twenty of them in a paragraph that is drawn again are 140 bytes, about 70,000 cycles for the system alone at 493 a byte [T], and 36 ms of line time at 38,400 baud. Such a paragraph goes over the budget of a key. G1 gets a row for it, and its result decides whether the mark is on by default.

### The same sentence on each screen

In the file: `Zoë paid €5½ for “crème brûlée” in Århus — ±2 °C, \c{alpha} = 3.`

The carets show what is marked; they are not on the screen.

```
UTF-8       Zoë paid €5½ for “crème brûlée” in Århus — ±2 °C, {alpha} = 3.

VT320       Zoë paid E5½ for "crème brûlée" in Århus - ±2 °C, {alpha} = 3.
                     ^
VT220       Zoë paid E5½ for "crème brûlée" in Århus - ±2 °C, {alpha} = 3.
                     ^
PC, 437     Zoë paid E5½ for "crème brûlée" in Århus - ±2 °C, {alpha} = 3.
                     ^
VT100       Zoe paid E5? for "creme brulee" in Arhus - ±2 °C, {alpha} = 3.
              ^      ^ ^        ^     ^ ^      ^
Linear,     Zoe paid E5? for "creme brulee" in Arhus - ?2 oC ...
  ASCII     the line under the cursor is told with the name: E is {euro}, euro
```

The VT100 shows ± and ° through its graphics set. Linear mode sends plain text only, so a VT100 there has `?` for ± and `o` for °.

## 5. Input

| Way | How it works |
| --- | --- |
| UTF-8 terminal | `scr_key.c` joins 2 to 4 bytes to one key. Unfinished ones wait for the rest, like an escape sequence. A letter followed by a combining accent, as some systems paste it, is joined to one character |
| VT220 and later | The terminal's own Compose key sends one byte in MCS [K]. It is translated to the GUS set |
| PC | The keyboard driver of DOS makes é with a national layout, dead keys or Alt and digits. The byte is in the code page and is translated with the table of the screen, read backwards |
| **Compose, on every terminal** | A command of GUS: then two signs, `e` and `'`, in either order, give é. The pairs are those of the tags: `e"` ë, `n~` ñ, `a*` å, `c,` ç, `o/` ø, `ss` ß, `ae` æ, `e=` €, `12` ½. A backslash begins a name, ended with Enter: `\alpha`. The last line shows what is typed so far. Its key belongs in the key table of package A |
| Characters accessory | As now, with the names and the Compose pair of each character |

Tags are **not** turned into characters while one types plain text. `C:\'e` and `{a*}` are things people write, and a program that changes them is worse than one key more.

What cannot be understood:

- A valid UTF-8 character outside the set: until step 8 nothing is inserted, and the last line says `GUS has no character for U+0159`. From step 8 on it becomes a named character.
  As built: the bell, and the message waits for the next pause and stays until a key. In a text that is pasted (the character comes together with others, and the cursor is where one types) it becomes `{u+0159}` as in an import, and one message counts them.
- A byte above 127 on a terminal known as ASCII, or a broken UTF-8 sequence: it is dropped. The last line says once: `The terminal sends 8-bit characters. See Settings, Character set`. A likely cause is a line with parity: GUS switches the line to 8 bits without parity [T], so a terminal set to 7 bits and parity sends such bytes.
- Bytes 128 to 159 are never sent to a terminal. Some obey them as commands.

## 6. The edges

| | Now | Proposed |
| --- | --- | --- |
| **File names** | Bytes of the system | The bytes are kept for opening. They are shown as UTF-8 if valid on Unix, by the code page on DOS, else with `?`. A typed name is written the same way. Names that GUS makes stay ASCII, but é becomes `E` in place of nothing: `Café` is `CAFE.GW` |
| **Between programs** | Clips hold the internal byte | No change. Each session translates for its own screen |
| **Between machines** | The bytes of the file | UTF-8 files read the same everywhere. Packets hold the GUS set |
| **Paste from the emulator** | Two or three wrong characters | As typed input |
| **Imports** | Six converters that disagree | One converter in `src/core`. CSV, text and Markdown: UTF-8 if valid, else 1252; on DOS else the code page. Curly quotes are kept. What is outside the set becomes a tag, and the import says how many |
| **Exports** | Mixed | UTF-8 for CSV, text, Markdown, vCard, iCalendar. A choice in the export dialog: UTF-8, 1252, 437, 850, ASCII. Calc's CSV needs the choice most, for old spreadsheets. 128 to 159 come out right |
| **Printing** | PostScript, PDF: the whole set. PCL: Windows Latin 1, where € Ž ž become stand-ins [T]. ESC/P: 437 or 850, or national sets | No change for the set. Named Greek letters and mathematics can use the Symbol font, whose widths are there and which nothing uses yet [T]. Names without a glyph print as the letter without its accent, or as the tag. The job says so |
| **Binary viewer, UX-105** | Raw bytes | A dot for everything outside 32 to 126, in the hexadecimal view, on every screen. Text view: translated |
| **Characters accessory, UX-109** | Raw bytes, `?` or � | It shows only what this screen can draw, as the owner accepted, and lists the others by stand-in and name, marked. The 27 additional characters get a place. The line for the page keys is added |
| **Help and messages** | ASCII | They stay ASCII, so that every screen shows them. The help page Characters is rewritten |
| **Sorting** | By the byte | é sorts as e, and after e where all else is equal; ß as s, æ as a, ø as o. One order for all users. Order by language (ö after z in Swedish) is not proposed: a file must sort the same for everyone, and `.grf` files are stored in order |
| **Case** | ASCII | By the same table. ß and ÿ: ß stays, ÿ becomes Ÿ |
| **Find** | The byte | Without regard to case: É finds é. Whether e also finds é is question 7. Find in Files reads files as bytes, so it must look for both forms of a word, UTF-8 and 1252 |
| **Calc's `CHAR` and `CODE`** | The byte | The GUS set, which is what spreadsheets on Windows do [K]. `LEN("café")` stays 4 |
| **Spelling** | Words with accents are skipped | No change at first. The list has words like `Curaçao` that are left out of the dictionary when it is built [T]. Other languages need a dictionary format with more than ASCII, later |
| **Term** | 8 bits through | Not in this plan. It needs the same tables for the other side; see question 9 |

## 7. The plan

Each step can be released alone. Steps 1 and 2 are the smallest that help. Files saved after steps 1 to 4 are still old files in code page 1252, which step 5 reads.

Resident bytes are for DOS and are estimates. Together they are about 1,700 of the 4,430 that are free, and packages A to C need some of these, too. What a step reports must be measured.

| Step | What | Lines of code, about | DOS resident | A key in ASCII text |
| --- | --- | --- | --- | --- |
| 1 | UTF-8 terminals, and no wrong bytes | 500 | 100 | 0 |
| 2 | PC screen and keyboard | 200 | 350 | 0 |
| 3 | VT220, VT320, signs of the VT100 | 350 | 0 | 0 |
| 4 | Marks, last line, Compose, accessory | 600 | 450 | a few hundred cycles for the last line |
| 5 | UTF-8 in text documents, one converter | 900 | 300 | 0 |
| 6 | UTF-8 in record files and workbooks | 600 | 150 | 0 |
| 7 | Sorting, case, find | 300 | 150 | 0 |
| 8 | Named characters | 700 | 200 | 0 |

### Step 1: UTF-8 terminals, and no wrong bytes

- **Does:** the setting `screen.charset`, the locale, the probe. UTF-8 out and in for the 218 characters. Nothing above 127 to other terminals unless the setting says so. Write no longer shows `?` for what the screen has. The viewer prints dots.
- **Files:** `scr_tty.c`, `scr_key.c`, `scr_lin.c`, `vterm.c` (learns UTF-8), `edpaint.c`, `dkview.c`, `dkset.c`, new `src/tui/scr_chars.c` with the tables, in an overlay.
- **Tests:** `t_scr_key` (sequences cut at every byte, broken ones, a paste), `t_scr_tty`, `t_vterm`, a golden screen of the sentence above. `t_ed_tty` with accents.
- **Cost:** an accented character takes 2 or 3 bytes, about 1,000 cycles more for the system. None in ASCII text.
- **The tester sees:** `café €5` typed in Konsole is right on the screen, in the file and on paper. UX-009 and UX-105 are closed for modern terminals. On a VT220 accents show as letters without accents until step 3; in Write they were `?`.

### Step 2: the PC

- **Does:** tables for 437, 850 and 858, for the screen and the keyboard.
- **Files:** `scr_pc.c`, `os_dos.c`, `scr_chars.c`. One table of 128 bytes for the active page is resident and is filled at the start.
- **Tests:** unit tests of both directions for each page; `smoke-dos` under emu2. National keyboards need a real PC: a line in TESTING.md.
- **The tester sees:** é on a French keyboard is é. Θ no longer appears in place of é.

### Step 3: DEC terminals

- **Does:** MCS, Latin-1 on a VT320, the 7-bit way, ° ± · £ on a VT100, the answer to `ESC [c`.
- **Files:** `scr_tty.c`, `scr_key.c`, `scr_chars.c`, `vterm.c`.
- **Tests:** `vterm` in the role of each type. Real terminals: a line in TESTING.md. This step rests most on [K]; the VT220 manual must be checked first.
- **The tester sees:** accents on a VT220, and its Compose key works.

### Step 4: honest stand-ins, Compose, the accessory

- **Does:** the mark and its setting, the name on the last line, Compose, the new Characters accessory. It needs the design of the last line (C) and the key table (A).
- **Files:** the drivers, `tui_theme.c`, `tui_keys.c`, `tui_stat.c`, `appaccch.c`, `acc.grc`, the help.
- **Tests:** golden screens on vt100, vt220, xterm and the PC; linear mode (`t_lin_ed`); a G1 row with a French paragraph on a VT100.
- **The tester sees:** on a VT100 the e of café is underlined, and the last line says é. Every character can be typed on every terminal. UX-109 is closed.

### Step 5: UTF-8 in text documents

- **Does:** `%charset`, reading and writing for `.gw`, `.gs`, `.gt`, `.gss` and the files of Notes; titles; one converter for all imports and exports; the choice in export dialogs.
- **Files:** new `src/core/guschar.c`, `txgw.c`, `txbuild.c`, `txtxt.c`, `txmd.c`, `cacsv.c`, `reccsv.c`, `cdvcard.c`, `clical.c`, `plical.c`, `wrmdata.c`, `wrchars.c`, `wrtex.c`, `wrtroff.c`, `find` (both forms; version 2 of the search index), `mtmigr.c`, docs/formats.
- **Tests:** files of alpha1 kept in `tests/data/old` and read; a round trip of all 218; files damaged at every byte; power loss (`t_docpow`); opening 100 KB, which is over its budget already, must not become slower for ASCII.
- **The tester sees:** a document opens right in any modern editor. CSV and Markdown with accents come in right. Documents written with alpha1 on a UTF-8 terminal are mostly repaired.

Steps 6 to 8 as they were proposed. The plan that holds is in [../characters.md](../characters.md).

### Step 6: UTF-8 in record files and workbooks

- **Does:** the same for `.grf` and `.gc`. Packets stay as they are.
- **Files:** `recfile.c`, `recload.c`, `recidx.c` (version 2), `cafile.c`, `casave.c`, `src/sync`.
- **Tests:** `t_recfile`, `t_recidx`, `t_recpow`, groups with accents, a cell of 255 accented characters, a packet from alpha1.
- **The tester sees:** nothing, which is the point; address books read right in other programs. If this proves too dear, both formats can stay in 1252 with a line that says so, and only exports are UTF-8.

### Step 7: sorting, case, find

- **Does:** one folding table.
- **Files:** `guscore.c`, `recval.c`, `casort.c`, `fftext.c`, `txfind.c`, `txregex.c`, `fnscan.c`, `cddup.c` (has such a table already).
- **Tests:** order and case of all 218; a file stored in the old order still opens (the format allows any order); the record index is made anew.
- **The tester sees:** Émile stands between Emil and Emma.

### Step 8: named characters

- **Does:** `\c{...}` in Write, Notes and Show, a list of about 150 names (Greek, arrows, mathematics, the letters of Central Europe), Symbol in PostScript, PDF and PCL. In cells and records the tag `{r<}` is plain text, and exports in UTF-8 turn it back into the character. On a UTF-8 terminal the cell of a named character could later show the real one.
- **Files:** `txgw.c`, `edmove.c`, `edpaint.c`, `pr_para.c`, the importers, a resource with the names.
- **Tests:** round trip through files, RTF and vCard; alpha1 keeps the marks; golden PostScript.
- **The tester sees:** a contact named Dvořák comes in as `Dvo{r<}ák` and goes out as Dvořák, not as `Dvo?ák`.

### Later, if wanted

- On EGA and VGA the font can be changed: GUS could load the missing letters in place of signs it does not use, and show the whole set on any such PC [K]. It costs about 1 KB of glyphs on the disk, and nothing on the machines with CGA, MDA or Hercules cards, which cannot do it in text mode.
- Dictionaries and hyphenation for other languages; downloaded fonts (PR-22).

## 8. Questions for the owner

1. **Is the GUS set (code page 1252) enough for now?** Recommended: yes. Languages it does not hold would need option 5 and would not fit DOS well.
2. **UTF-8 on disk, one byte in memory (option 4)?** Recommended: yes.
3. **The stand-in: one marked cell, with the name on the last line, rather than a tag in the text?** Recommended: yes. If you want tags in the text, it could be a view in Write for all characters, like showing the marks. That costs resident code in wrap and cursor, at a guess 500 bytes, and is best decided after step 4.
4. **Underline as the mark, and on by default?** Recommended: yes, if the G1 row passes; else off by default, with the name on the last line always.
5. **The braces style `{e'}` for names and Compose, rather than TeX's `\'e`?** Recommended: braces. In files it is `\c{...}`, which has the backslash of the other marks.
6. **Characters outside the set in cells and records: a tag, or the letter without its accent?** Recommended: the tag, since nothing is lost. The price: lists show `Dvo{r<}ák`, and a text that already had `{alpha}` in it becomes α in a UTF-8 export.
7. **Should Find take e for é?** Recommended: yes when case does not count, no when "match case" is on. That also lets someone on a VT100 find `café`.
8. **How far in Phase 2A?** Recommended: steps 1 to 5 in 0.2.0-alpha2, steps 6 to 8 in the next. Steps 1 and 2 need not wait for packages A to C; step 4 must.
9. **Term: should it translate for the other side, too?** Recommended: a later item, with the setting of each connection.
10. **The specification**: its baseline says "no UTF-8 decoding", and FF-1 says ASCII. May both be reworded, and decisions.md get the new decision? Recommended: yes, when this is accepted.

## 9. What is not certain

- **All statements marked [K]**, the places in MCS and the `ESC -` and `ESC .` forms above all. They are from memory. The manuals of the VT220 and VT320, or a real terminal, must confirm them before step 3.
- **VT100 without the Advanced Video Option**: it has one attribute only, underline or reverse by a switch [K]. With the mark on underline, selection and mark may look the same there.
- **Emulators**: some ignore the graphics set while in UTF-8, PuTTY in older versions among them [?]. Frames would then be letters. GUS has this risk today; a fallback that draws frames in UTF-8 is small, and could come with step 1.
- **National sets on a VT100**: as far as known, only the British one; the others came with the VT220 [?]. Special models are not considered.
- **DOS code pages**: whether the page that DOS names is the one that the card shows cannot be asked in general [?].
- **The repair of alpha1 files**: one tester's file in UX-009 seems to have lost bytes. What is lost stays lost.
- **Resident sizes and lines of code** are estimates from the files that change, not measurements. Nothing was built for DOS or the CMMC-68 for this document.
- **Step 6** is the least known. How much of `src/rec` relies on records being equal in the file and in memory was seen in the formats, not followed through the code.

## Owner's answers (2027-01-01)

- **Question 1.** The code page 1252 set is enough for now.
- **Question 2.** UTF-8 on disk and one byte a character in memory: yes, as long as it does not drag a large amount of code onto the old platforms. Each step states its size on DOS and on the CMMC-68 before it is built, and a step that is large there is put to the owner first.
- **Question 3.** A marked one-cell stand-in, with the name on the last line: yes.
- **Question 8.** Steps 1 to 5 in 0.2.0-alpha2, as long as everything is tracked: steps 6 to 8 and "later, if wanted" go into the task list when the release is made.
- **Question 10.** FF-1 and the specification's words on UTF-8 may be changed, by a decision record.

The other questions stand as recommended unless the owner says otherwise.

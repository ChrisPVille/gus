# Characters that GUS does not have: what is built, and the plan

For the owner to decide from. Written 2027-01-02, after the decision to keep a typed character as `{u+0141}` ([decisions.md](phase0/decisions.md), last record).

Steps 1 to 5 of the character plan, and the owner's answers to it, are in [phase2a/characters.md](phase2a/characters.md). This page replaces what that one says about step 6 and later.

Where a statement comes from:

- **[T]** in this tree: tried, measured or read
- **[K]** knowledge about terminals, code pages and printers; not checked on a device
- **[E]** an estimate; nothing was built for it

## The short version

| | |
| --- | --- |
| The problem | No machine that GUS runs on has Unicode of its own, and no two agree on what they can show |
| Today | 218 characters above ASCII's 95 are full characters. Every other one is kept as its number, `{u+0141}`, which is called a **tag** here |
| The promise | A character that came in is never lost and never silently changed. It goes out again as itself wherever the destination can hold it |
| The next gain | Draw the tag as **one cell**: Ł on a screen that has it, a marked L on all others. The document does not change |
| What never changes | In memory, in journals, in packets and on the server the tag stays the tag. So programs of different versions always agree |
| Out of reach | Writing whole documents in Greek, Russian, Hebrew or Japanese |

## 1. The problem, platform by platform

"The rest" means what is outside of the 218: Ł, ź, Ω, я, 日.

### What a user can type

| Keyboard | The 218 | The rest |
| --- | --- | --- |
| UTF-8 terminal | all | all. They arrive as UTF-8 [T] |
| Terminal with one byte a character, Western Europe | Latin-1 | nothing |
| The same, Central Europe (ISO 8859-2) | **wrong**: GUS reads the bytes as Latin-1, so Ł arrives as £ [T] | see section 6, question 4 |
| VT100 | with Compose only | as a number: type `{u+0141}` |
| VT220, VT320 | its own Compose key | the same |
| DOS, code page 437, 850, 858 | what the page has | what the page has: Ω and α on 437. Kept as numbers [T] |
| DOS, other pages (852 in Poland, 866 in Russia) | nothing above ASCII: GUS says that it does not know the character [T] | nothing |

### What can be stored

| Place | How | The rest |
| --- | --- | --- |
| Memory, clipboard, journal, packets, server | One byte a character, code page 1252 | The tag, in plain ASCII |
| `.gw`, `.gs`, `.gt`, Notes | UTF-8 | The tag; or the mark `\c{u+0141}`, if another editor wrote the character into the file |
| `.grf`, `.gc` | Code page 1252 (step 6 changes that) | The tag |
| CSV, text, Markdown in UTF-8; vCard; iCalendar; RTF; TeX; troff; HTML | Their own form | **The real character** [T] |
| The same in 437, 850 | One byte | The real character if the page has it (Ω on 437), else the tag [T] |
| The same in ASCII, 1252 | One byte | The tag |

### What can be shown

| Screen or paper | The 218 | The rest |
| --- | --- | --- |
| UTF-8 terminal | all | What its font has. 日 and emoji need two cells [K] |
| VT320 | Latin-1; others as marked stand-ins | nothing |
| VT220 | most letters; others as stand-ins | nothing |
| VT100 | ASCII and ° ± · £; others as stand-ins | π ≤ ≥ ≠ from its graphics set [K] |
| PC with code page 437 | 42 letters are missing | 12 Greek letters and a few signs |
| PC with code page 850 | all of Latin-1 | ı and box signs |
| PC with EGA or VGA and a font of our own | all | up to 256 or 512 shapes at a time [K] |
| PC with MDA, CGA, Hercules | the ROM font, 437 | as 437. It cannot be changed in text mode [K] |
| Linear mode (screen readers) | as the terminal under it | as the terminal |
| PDF | all | 82 Latin letters: Polish, Czech, Hungarian, Romanian, Turkish, Baltic [T]. Greek with the Symbol font [K] |
| PostScript printer | all | Newer ones have the same letters; the first LaserWriters do not [K]. GUS prints the tag today |
| PCL, ESC/P printers | a part, others as stand-ins | nothing without a downloaded font |

Two things follow.

1. **Only the UTF-8 terminal can take part in all of it.** Everywhere else a letter such as Ł can be named, or shown as an L that is marked. It cannot be shown.
2. **A document goes from one machine to another.** So what is stored must not depend on what the machine can show. This is the one rule that all of this rests on.

## 2. What GUS stores today, and why

One byte for a character: code page 1252. The reasons have not changed:

| | One byte | 16 bits | UTF-8 in memory |
| --- | --- | --- | --- |
| 100 KB of text | 100 KB | 200 KB | 100 KB and a little |
| DOS memory for it | as now | 3 KB resident more, and half the document size [E] | 2 to 4 KB resident more [E] |
| A key on the 68010 (budget 200,000 cycles) | 181,000 [T] | over the budget, likely [E] | over the budget, likely: a column is no longer a byte [E] |
| Old files, journals, packets | as they are | all change | all change |

The set writes English, French, German, Spanish, Portuguese, Italian, Dutch and the Nordic languages in full. For a letter outside of it there is the tag.

### The tag

`{u+` , the number of the character in Unicode, `}`.

| Rule | |
| --- | --- |
| Digits | Hexadecimal, small letters. Four, or as many as the number needs: `{u+0141}`, `{u+1f600}` |
| Not a tag | Everything that differs in one sign: `{U+0141}`, `{u+014F}`, `{u+141}`, `{u+00141}`, a number that is no character. It is text, and is left alone everywhere |
| Combining accents | A letter and an accent that arrive together become one character if GUS has it (e and ´ are é). If not, the letter stays and the accent becomes a tag of its own behind it: n and a ring are `n{u+030a}` |
| Length | 8 to 10 bytes. It goes in whole or not at all |

### What is built around it [T]

| | |
| --- | --- |
| Typing | One insertion, one step of undo with the word it is in |
| Cursor, Backspace, Delete, typing over, a selection with Shift | It is one character |
| Words | It is a letter of its word, for Ctrl+Left, for Find with whole words, and for the spelling check, which does not judge a word with a tag |
| Find | `{u+0141}` is found by typing Ł. Nothing is found inside a tag: a search for 0 or for u passes it. In a regular expression it is one character |
| LEN, LEFT, RIGHT, MID, FIND, SEARCH, REPLACE | They count it as one. So a result stays the same on the day when GUS learns the letter |
| UPPER, LOWER, PROPER, sorting | They leave it alone. It sorts after z, as letters with accents do today (step 7) |
| Names of files that GUS makes | From "Łódź" comes `LODZ.GW` |
| Password | Not entered, and the user is told, without the character being named |
| Name of a file, a printer, a device | Not entered, and the user is told: a file name must be what the system has |
| A field that has no room for all of it | Nothing is entered, and the user is told |
| The last line | `L stroke is kept as {u+0141}: GUS cannot show it yet`. One bell for a row of them, one message for each new letter |

## 3. The tag as a bridge

### The promise

> A character that came in is never lost and never silently changed. It goes out again as itself wherever the destination can hold it.

What each later step owes to the tags that exist by then:

| Where tags lie | What a later version must do |
| --- | --- |
| A file | Read the tag, and the mark `\c{u+0141}`, as the character. For ever: old files have no end |
| A journal | Replay it byte for byte. A place in an operation counts bytes, so nothing may be turned into something shorter before the replay is over |
| A packet, a clip | The same. A clip between two programs of different versions holds the tag |
| A server with programs of several versions or editions | Every copy of a document must have the same bytes at the same places. So **no program may keep the character in memory in another form than the others.** A program that showed Ł and stored one byte for it would be wrong by seven places from there on |
| A record file | A record that nobody changed is written as it was. Two versions must not see each other's writing as changes, or a merge has conflicts that no one made |

The fourth row decides most of the plan: **learning a character means learning to show it, not to store it in another way.**

Tried with two copies of a document [T]: a tag that one user types while another writes in the same place arrives whole in both. If one deletes it while the other writes beside it, the text of the other stays. An operation of the editor never cuts one. An operation from another source could: what is left is then the plain text `{u+01`, the same in every copy, and nobody's program stops.

### A text that means the tag as it stands

Someone writes a manual for GUS and wants the eight signs `{u+0141}` in it.

| | Today | Later |
| --- | --- | --- |
| Typed by hand | It is a tag: it cannot be told from a typed Ł | The same |
| To have it stand | Write the first brace as `{u+007b}`, so: `{u+007b}u+0141}`. An export to UTF-8, HTML, RTF or TeX gives `{u+0141}`; on paper and in a PDF the number still stands [T] | The same. Step 8 shows it as `{u+0141}` |
| In a file from elsewhere | An import takes it for the character | The same |

Is that safe? Not entirely, and we should say so: a foreign text that has exactly such a sign by intent comes out of a UTF-8 export as Ł. The rules are strict so that this is rare: small letters, the right number of digits. `U+0141`, `{U+0141}`, `\u0141` and `&#321;`, which people really write, are not touched. In GUS's own files nothing is changed in either case, so the original is never lost.

## 4. When does a stored tag become the character?

| | How | For | Against |
| --- | --- | --- | --- |
| A. On load | Reading the file, GUS puts its new one-byte code in place of the tag | Short in memory | There are no free codes in one byte. Versions on one server disagree about places. A journal does not fit its file |
| B. By a command | "Convert characters" in the Tools menu | The user decides | He must know what it means. Half of his files are done and half are not. One more thing that can go wrong |
| C. In the file only | GUS writes Ł in UTF-8 into the `.gw`, and makes a tag of it on reading | Other editors see the letter | A version before this one shows it as a mark, `\c{u+0141}`. It keeps it, so nothing is lost |
| D. On the screen, on paper and in exports | The bytes in memory stay. What the user sees is the letter | Nothing can be lost, as nothing is changed. All old files gain at once. All versions agree | It takes 8 bytes of room in a field |

**Recommended: D now, and C with step 6.** The two go together: the file holds the real letter, the memory holds the tag, the eye sees the letter. A and B are not needed by then.

This is also what the owner asked for. Everything kept as `{u+....}` becomes the character itself, in every file, on the day when the program learns it, and nobody has to start anything.

## 5. The steps, restated

Order: 8a, 7, 6, 8b, and then what is wanted. 8a comes first since it is what users will see. The old plan had it last.

| Step | What it gives the user | DOS: resident, overlays | 68010, a key in ASCII text | Lines |
| --- | --- | --- | --- | --- |
| Done: tags | Nothing typed is lost; real letters in exports and PDF | +128, +9 KB [T] | no difference (section 8) [T] | 1,400, and 800 of tests [T] |
| **8a. One cell** | "Łódź" looks like four letters: real on UTF-8, a marked L elsewhere | +500, +2 KB [E] | +3,000 to 5,000 cycles [E] | 600 [E] |
| **7. Order and case** | Émile after Emil, Łukasz after Lukas; É finds é; "lodz" finds Łódź | +150, +1 KB [E] | 0 | 400 [E] |
| **6. UTF-8 in `.grf` and `.gc`** | Address books and workbooks read right in other programs | +150, +1 KB [E] | 0 | 600 [E] |
| **8b. Names and Compose** | Ł typed on a VT100: Compose, L, /. And `\alpha` | 0, +3 KB [E] | 0 | 350 [E] |
| **9. Code page 852, ISO 8859-2** | Polish, Czech and Hungarian users on DOS and on one-byte terminals type and see their letters | +20, +0.5 KB [E] | 0 | 200 [E] |
| **10. Greek and mathematics on paper** | α, Σ, ≤ from the Symbol font in PostScript and PDF | 0, +1.5 KB [E] | 0 | 350 [E] |
| **11. A font for EGA and VGA** | The letters of 8a real, not marked, on such a PC | +50, +3 KB [E] | 0 | 300 [E] |

On the CMMC-68 memory is no problem; only the cost of a key counts there.

All sizes marked [E] are put to the owner again, measured, before a step is released, as he asked.

### Step 8a: one cell

- A tag is drawn in one cell, on **every** screen. So a line breaks at the same place everywhere, and a table stays a table.
- What is in the cell: the character, if the screen has it. Else its letter without the accent, marked like the other stand-ins: L, z, S. Else, for я or 日, a marked `?`.
- With the cursor on it, the last line gives the name and the number: `L stroke {u+0141}`. This is there today for stand-ins.
- "Show marks" in the View menu shows the tags as they are stored.
- In Write, Notes and Show, and in the lists and cells of Calc, Cards, Cal and Plan.
- **The cost lies in the line breaking and in the drawing**, which are resident on DOS and run at each key. The loop over the characters gets one comparison more, for the brace. That is the estimate of 3,000 to 5,000 cycles in 181,000. If it is more, the step is not released without a word from the owner.
- 日 and emoji need two cells on a terminal. They get the marked `?`, not the character (section 6).
- Alternatives that were looked at:

| | Why not |
| --- | --- |
| A table of extra letters for each document, each with a code from 1 to 31, as the PDF output does it now | One byte a letter, and 25 letters are enough for any one language of Central Europe. But the copies on a server would have to agree on the table while two users add letters to it, and each older version would be wrong by seven places |
| Another code page for a whole document, such as 1250 for Polish | The same problem on the server; no French name in a Polish letter; every clip and every record between two documents has to be translated |
| A field like `{alpha}` in the text, as step 8 had it | Honest, but a Polish name stays hard to read, and a column of names does not line up |

### Step 7: order, case, find

One table that says for each character which letter it is made of. For the 218 it is new; for the tags it is there now: the exports and the names of files use it.

- Order: Ł beside L, after it where all else is equal. One order for all users, as the plan of 2027-01-01 has it: a file must sort the same for everyone.
- Case: UPPER of `{u+0142}` is `{u+0141}`. Both have the same length, so no place moves.
- Find without regard to case also takes the plain letter for the accented one. Find in Files finds the letter in UTF-8 files, too, which it does not today.

### Step 6: UTF-8 in record files and workbooks

- With it, a tag is written into `.gw`, `.grf` and `.gc` as the real character, and read back as the tag (C in section 4).
- The mark `\c{u+0141}` of files from other editors becomes a tag when it is read. Today these are two forms of one thing.
- An older GUS that opens such a `.grf` shows two odd signs for each letter above ASCII, and keeps them. To be safe the minor version of the format goes up, and the older program says that the file is from a newer one.
- It is the step with the most risk, as `.gi` and the `%m` lines hold lengths in bytes of the file. And it gives the least to a user of GUS alone. So it is third.

### Step 8b: names and Compose

- Compose makes the letters it has no byte for, too: `L/`, `z'`, `s<`. What it enters is the tag.
- A list of names, for Greek and signs: Compose, `\alpha`, Enter.
- The accessory Characters gets a second page with them.

### Steps 9 to 11

Each stands alone. Step 9 needs 8a to show anything; its keyboard half could come at any time, and would end the worst fault in the table of section 1: Ł arriving as £.

## 6. What is out of reach, and what GUS does then

| | Why | What happens, honestly |
| --- | --- | --- |
| 16 bits or UTF-8 in memory | Section 2: memory on DOS, the budget of a key, all files and the protocol | The tag. The files are UTF-8, so a later GUS for large machines only could do it and read all of them |
| Whole texts in Greek, Russian and the like | Eight bytes a letter, a cell with 255 bytes holds 31 of them, no dictionary, no capitals | Every letter is kept and goes out right. It is not a way to write a letter, and the help says so |
| Arabic, Hebrew | The line runs the other way, and Arabic letters change shape with their place | Kept in the order in which they were typed. An export is right; the screen of GUS is not |
| Combining accents that have no single character | One cell would hold two characters | Two: the letter, and the accent as a tag behind it. An export puts them back together |
| Chinese, Japanese, Korean, emoji | Two cells each, thousands of shapes, an input method | Kept, shown as the tag, later as one marked `?`. Right in an export |
| Emoji made of several characters | They are joined by invisible ones | Each part is a tag. An export gives the whole |
| Ligatures, private characters | They mean something only in one font | Kept by number |

## 7. Questions for the owner

| | Question | Recommended |
| --- | --- | --- |
| 1 | Does the tag stay in memory, journals and packets for good, and is "learning" a letter a matter of showing it (section 4, D)? | **Yes.** It is the only way in which two versions on one server cannot disagree |
| 2 | Is 8a next, before steps 6 and 7? | **Yes.** It is what a user with the name Łukasz sees. Its price is up to 500 resident bytes on DOS and up to 3 % on a key, both to be measured first |
| 3 | In one cell, a marked L for Ł where the screen has no Ł? Or the tag in full, as now? | **The marked L**, as for é on a VT100. What has no such letter, я or 日, gets a marked `?` |
| 4 | Step 9, code page 852 and ISO 8859-2: wanted at all? | **The keyboard half yes, soon:** today such a terminal puts £ into a text where Ł was typed, and that breaks the promise. The screen half after 8a |
| 5 | A foreign text that has `{u+0141}` in it on purpose is taken for the letter. Should an import write its brace as `{u+007b}`? | **No.** An export of GUS in ASCII writes such tags itself, and must come back as it was |
| 6 | Should files hold the real letter (section 4, C), with step 6? | **Yes.** Older versions keep it as a mark |
| 7 | Printers: PostScript could take the letters as PDF does, but the oldest printers leave a gap where the letter should be | **Not by default.** A setting with step 10; a gap on paper is worse than a tag |
| 8 | The message: `L stroke is kept as {u+0141}: GUS cannot show it yet`. Are the words right? | Yes, until 8a; then the message is not needed any more |

## 8. What was measured

| | Before | Now |
| --- | --- | --- |
| DOS, resident | 202,274 bytes | 202,402 (+128) |
| DOS, all overlays | 1,750 KB | 1,759 KB |
| DOS, free with an empty document in Write | 289 KB | 288 KB |
| DOS, overlays read while one types or moves in a program | 0 | 0 |
| 68010, a letter typed (mean of 3 runs, 15 places) | 149,000 cycles | the same: the differences go both ways, and are noise |
| 68010, Backspace | 177,000 to 187,000 | +2,700 to +6,300 |
| 68010, cursor to the right | 46,000 to 55,000 | +5,000 |
| Four users typing 5 characters a second, 95th percentile, 128 pairs of runs, twice | 160 and 159 ms | +14 (error 6.7) and +3 (error 5.3): no clear difference |

Known gaps of what is built:

- Find in Files does not find a letter that stands in a file as UTF-8 or as a mark (step 7).
- PostScript, PCL and ESC/P print the tag. So does PDF for what its fonts lack: Greek, Cyrillic, ĉ.
- The preview of pages and the numbers of pages on the screen are made with the width of the tag, the PDF with the width of the letter. In a text with many of them a line can break elsewhere.
- ď, ľ and ť are drawn a little wider in a PDF than GUS measures them.
- The word count of Write counts the signs of a tag.
- `CODE()` gives 123, the brace.
- The dialog that asks for the directory of packets (src/sync) still takes a tag.

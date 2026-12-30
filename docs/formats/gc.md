# The `.gc` format: Calc workbooks (version 1)

Line-oriented ASCII, like `.gw`. Lines end in LF; CR LF is accepted, and
written on DOS or if the file had it (FF-1). Bytes above 127 are data. A line
has at most 3,000 bytes. A line is a property, which begins with `%`, a cell,
or a line for the program, `%m`, which stands in front of a group of cells.

```
%gus calc 1
%rev 12
%code 33194
%look 1 #,##0.00	bold
%name 0 prices 0 B2:B40
%sheet 0 Costs
%col B 14 1
%m 02>01B=D88G_T000100000400423oh000000000I001374@003o0421D0To00Q00323o@000000000:3oP0000000000 
A2	"Bolt
B2	1.5
C2	=B2*2	1	3
A3	"Nut
B3	0.25
C3	=B3*2	1	0.5
%check 20711
```

The first line is `%gus calc <major>`; a reader refuses another major version
(FF-4).

## Properties

Before the first `%sheet` they are of the workbook, behind it of that sheet.

| Line | |
|---|---|
| `%rev N` | revision of the document service |
| `%code N` | version of the byte code in this file (`fm_code_version`) |
| `%look N FORMAT<TAB>STYLE` | a look, N from 1; numbers may be left out. FORMAT is a number format code, empty for General. STYLE is words: `left`, `right`, `center`, `bold` |
| `%name N NAME [SHEET RANGE]` | a name; without a range it is not defined, but a formula uses it |
| `%sheet N NAME` | begins a sheet. N, 0-63, is its number in `%name`; the sheets stand in the order of their tabs |
| `%col LETTERS WIDTH LOOK` | a column; 0: the usual width or look |
| `%check N` | the last line, see below |

Of a sheet, all optional: `%freeze ROWS COLUMNS`, `%print RANGE` (the print
area), `%titles RANGE` (rows repeated on each page), `%lines grid heads` (one
word or both), `%page` (as in `.gw`), `%header` and `%footer`
(`left|centre|right`). `%lines` may also have `nocharts`: the charts are not
printed below the cells.

`%chartN` (N from 1 to 9999) is a chart of cells of the sheet:

```
%chart1 range=A1:C13 heads=both kind=line title="Sales by region"
```

Words are `key=value` in any order, the last of two alike counts; a value with
blanks or quotation marks stands in quotation marks, and `""` in it is one. A
word that is unknown, or whose value is, is left out of account and kept when
the chart is changed (but a value of a known word is replaced). Older versions
of Calc keep the line and do not move its range.

| Word | |
|---|---|
| `range` | the cells, with their titles; needed. It moves along when rows and columns are inserted, deleted and moved; the chart goes when all its cells are deleted |
| `by` | `columns` (the usual): each is a series; or `rows` |
| `heads` | `names`: the first cell of a series is its name; `labels`: the first column (or row) has the categories; `both`; `none` (the usual) |
| `kind` | `bar`, `line`, `scatter` (the first column is x if there are two or more), `pie` (the first series) |
| `title`, `xtitle`, `ytitle` | up to 63, 39 and 39 characters |
| `legend` | `yes` (the usual) or `no` |
| `min`, `max`, `step` | of the scale of y; without them they are chosen |
| `format`, `xformat` | number formats of the scales |

A line that is not understood is kept with the workbook or the sheet it
stands in and written back unchanged (FF-3), in front of the cells of the
sheet.

## Cells

```
ADDRESS <TAB> content <TAB> look <TAB> value
```

Empty fields at the end are left out. The cells of a sheet stand in rows,
from left to right; a reader takes any order.

- **content** is what a person typed: a number, `TRUE`, `FALSE`, an error such
  as `#N/A`, a formula from `=` on, or `"` and a text. There is no closing
  quotation mark. In a text `\\`, `\t`, `\n` and `\xHH` stand for a
  backslash, a tab, a line end and another control character.
- **look** is the number of a `%look`.
- **value** is the last result of a formula, written like content, a fraction
  with 15 digits.

A person or a program that writes such a file needs only the address and the
content; `%m` lines and `%check` can be left out, or left as they are.
Formulas are then compiled and calculated when the file is opened.

Files of earlier versions have a fifth field, with the bits of
the number and the byte code of the formula. It is not read any more: such a
file is shown with its values and calculated in idle time, once.

## Groups

Up to 20 cells follow a line that has all that is in them in a form that needs
no working out. Opening a workbook reads only these lines; the readable ones
are for people, for other programs, and for the cases below.

```
%m LEN DLEN SUM [blank] DATA [blank]
```

without anything between the parts. A digit has six bits: the 64 characters
from `0` on (`0` to `o`). Three digits are a number of 16 bits, high one
first.

| Part | |
|---|---|
| LEN, 3 digits | the bytes from DATA to the end of the last line of the group |
| DLEN, 3 digits | those of them up to the end of the line with DATA |
| SUM, 6 digits | SUM of the group before (of any sheet; 0 at first) plus both sums of `GusSum` over the LEN bytes, 32 bits |
| blank | if DATA would begin at an odd place of the file, and before the line end if DLEN would be odd: checksums are faster over even places |

DATA has for each cell:

| Part | |
|---|---|
| tag, 1 digit | type of the value (0 empty, 1 integer, 2 number, 3 truth value, 4 text, 5 error; `FMV_*`), + 8 formula, + 16 look, + 32 place |
| place | 1 digit: how many columns behind the cell before; 63: in the next row, below the first cell of the row before; 0: 3 digits row and 3 digits column follow, from 0. Without it the cell is right of the one before |
| look | 3 digits. Without it: that of the last cell in this column (modulo 32), 0 at first |
| value | integer: a digit below 32, or 32 + 8 if negative + the number of digits that follow. Number: the four halves of an IEEE double, high one first. Truth value and error: a digit. Text: 3 digits place, 3 digits length; place counts from the first byte behind the line with DATA, + 32,768 on the length: it has escapes |
| code | 1 digit: 0, the byte code of the last formula in this column (modulo 32); 1 to 28, its length, and 63, followed by 3 digits with the length: three digits for two bytes of code follow; 62: not compiled, 3 digits place and 3 digits length of the source in the lines |

What a column remembers goes on over groups and sheets. Code longer than 28
bytes is not remembered.

## What is trusted

Everything on the screen after opening comes from the file: contents and the
last results. When these results may be wrong, formulas are calculated again
in idle time, all of them; until then the status line says so.

- A SUM that is not right shows that somebody has edited the group (or a group
  before it, or has put one in, taken one out or moved one). It and all groups
  behind it are read from their readable lines, and all is calculated.
- Cells outside of groups: all is calculated.
- `%check N`, the last line, is the exclusive-or of the halves of the last
  SUM. It is written only if every result was right when the workbook was
  saved: nothing left to calculate, no calculation given up for lack of
  memory. If it is missing or wrong, all is calculated.
- If `%code` is not the version of the program, groups are not used: values
  are shown from the lines, formulas compiled and calculated in idle time.
- `NOW()` and other volatile formulas are always calculated after opening.

A save in idle time (DR-18) writes the results as they were when the user
saved. If these are not known any more, there is no `%check`.

New versions add information about cells in lines of their own, not in more
fields: a program that does not know a field would drop it.

Limits: 8,192 rows, 256 columns, 64 sheets, 255 bytes of text in a cell.

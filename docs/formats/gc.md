# The `.gc` format: Calc workbooks (version 1)

Line-oriented ASCII, like `.gw`. Lines end in LF; CR LF is accepted, and
written on DOS or if the file had it (FF-1). Bytes above 127 are data. A line
has at most 3,000 bytes. A line is a property, which begins with `%`, or a
cell.

```
%gus calc 1
%rev 12
%code 33194
%look 1 #,##0.00	bold
%name 0 prices 0 B2:B40
%sheet 0 Costs
%col B 14 1
A2	"Bolt
B2	1.5			0155n3??8000000000000
C2	=B2*2		3	0>5?c07440000??010215
%check 28242
```

The first line is `%gus calc <major>`; a reader refuses another major version
(FF-4).

## Properties

Before the first `%sheet` they are of the workbook, behind it of that sheet.

| Line | |
|---|---|
| `%rev N` | revision of the document service |
| `%code N` | version of the byte code in this file (`fm_code_version`) |
| `%look N FORMAT<TAB>STYLE` | a look, N from 1. FORMAT is a number format code, empty for General. STYLE is words: `left`, `right`, `center`, `bold` |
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
ADDRESS <TAB> content <TAB> look <TAB> value <TAB> machine
```

Empty fields at the end are left out. The cells of a sheet stand in rows,
from left to right; a reader takes any order.

- **content** is what a person typed: a number, `TRUE`, `FALSE`, an error such
  as `#N/A`, a formula from `=` on, or `"` and a text. There is no closing
  quotation mark. In a text `\\`, `\t`, `\n` and `\xHH` stand for a
  backslash, a tab, a line end and another control character.
- **look** is the number of a `%look`.
- **value** is the last result of a formula, written like content. For a
  result with a fraction it is empty: the bits in the last field say it.
- **machine** saves work when the file is opened. It is never needed.

A person or a program that writes such a file needs only the address and the
content. Formulas are then compiled and calculated when it is opened.

## The machine field

Bytes are written as two digits of four bits, high one first. The digits are
the 16 characters from `0` on: `0`-`9 : ; < = > ?`.

| Part | |
|---|---|
| 4 digits | hash of content and value |
| `n` and 16 digits | an IEEE double, big-endian: the number, or the result |
| `s` | the result is out of date |
| `c`, 2 digits, code | the byte code; the digits give its length |
| `C`, 4 digits, code | the same for a length above 255 |

The hash runs over the characters of the content and then of the value: `h =
(h rotated left by 1) + character`, in 16 bits, from 0, without the `"` in
front of a text. An integer of up to nine digits counts as one character, the low half of the number exclusive-or the high
half. If the hash differs, somebody has edited
the line; only the content counts then.

`%check` is made in the same way of the hashes of all cells, each followed by
`row * 8 xor column` (from 0). If it differs, or is missing, all formulas are
calculated when the file is opened. If `%code` is not the version of the
program, the code is not used: the last results are shown at once, and the
formulas are compiled in idle time.

New versions add information about cells in lines of their own, not in more
fields: a program that does not know a field would drop it.

Limits: 8,192 rows, 256 columns, 64 sheets, 255 bytes of text in a cell.

# Formulas (version 1)

The language of formulas in Calc, Base and fields in Write, its numbers and
number formats. The library is `gusform` (`src/form`, contract
`gusform.h`). Files hold formulas as text, in the normal form described here;
the byte code is private to a version of the library: fm_code_version()
names it, and it is the same in both editions. A program may store code beside the source (Calc does, see gc.md)
and must compile the source again when the version differs.
`tests/data/form/conform.inc` has about a thousand formulas with their exact
results.

## Text of a formula

```
formula    = [ "=" ] expr
expr       = operand { binary operand }
operand    = { "-" | "+" } primary { "%" }
primary    = number | string | array | "TRUE" | "FALSE" | error | reference | name
           | [ "@" ] function "(" [ argument { "," argument } ] ")"
           | "(" expr ")"
argument   = [ expr ]
binary     = "^" | "*" | "/" | "+" | "-" | "&"
           | "=" | "<>" | "<" | "<=" | ">" | ">="
number     = digits [ "." digits ] [ "E" [ "+" | "-" ] digits ]
string     = '"' { character | '""' } '"'
array      = "{" row { ";" row } "}"      row = constant { "," constant }
error      = "#DIV/0!" | "#VALUE!" | "#REF!" | "#NAME?" | "#NUM!" | "#N/A"
reference  = [ sheet "!" ] cell [ ( ":" | ".." ) cell ]
sheet      = letters, digits, "_", "." | "'" any characters, "'" doubled "'"
           | "[" file "]" letters, digits, "_", "."
cell       = [ "$" ] column [ "$" ] row          A..IV, 1..8192
```

Case and spaces between the parts do not count. The normal form has a leading
`=`, function names, columns, TRUE and errors in upper case, names and sheets
as they were defined, `:` in ranges, no `@` and no spaces, and numbers in
their shortest exact form. `@SUM(A1..A5)`, as in 1-2-3, is accepted.

Precedence, from the strongest. Operators of one level work from the left:

| | |
|---|---|
| `-` `+` before an operand | `-2^2` is 4; `0-2^2` is -4 |
| `%` after an operand | |
| `^` | `2^3^2` is 64 |
| `*` `/` | |
| `+` `-` | |
| `&` | |
| `=` `<>` `<` `<=` `>` `>=` | `1<2=TRUE` is TRUE |

A constant in an array is a number, with a sign or not, a string, TRUE, FALSE
or an error. All rows have the same length. `[costs.gc]Sheet1!A1` is written
back as `'[costs.gc]Sheet1'!A1`: to this library it is a sheet with that name.

A word that is no function, no defined name and no cell is kept, and its value
is `#NAME?`. So is an unknown function. GUS-Lite, the edition for DOS, knows all
functions by name, number and count of arguments, but does not have 64 of them:
formulas with these are read, shown, copied and saved as in Full, and the value
of such a function is `#LITE!`, whatever its arguments are. An unknown sheet, a cell off the sheet
written with `$`, and a wrong number of arguments are errors of the text: the
formula is refused, with the reason and the place.

Limits: 511 characters of text, 512 bytes of code, 24 levels of parentheses
and functions, 30 arguments, 32 values waiting, 31 characters for a name.

## Values

| Type | |
|---|---|
| number | see Numbers; dates and times are numbers |
| text | up to 255 bytes; a longer result is `#VALUE!` |
| boolean | TRUE, FALSE |
| error | below |
| empty | a cell with nothing in it |

What an operator or function needs is made of what it gets:

| | as a number | as text | as a condition |
|---|---|---|---|
| number | itself | General format, 15 digits | not 0 |
| text | if it can be read as a typed number, date, percentage or amount; else `#VALUE!` | itself | `TRUE` or `FALSE`, else `#VALUE!` |
| boolean | 1 or 0 | `TRUE`, `FALSE` | itself |
| empty | 0 | nothing | FALSE |

- A range where one value is needed is `#VALUE!`, also if a row or column
  of it crosses the cell.
- An argument left out (`F(1,,2)`) is 0, or empty text.
- **Functions over ranges** (SUM, AVERAGE, MIN, COUNT, ...) skip text,
  booleans and empty cells inside a range or a cell referred to, but convert
  the values written as arguments: `SUM(B5)` with the text 12 in B5 is 0,
  `SUM("12")` is 12.
- **Comparison.** Numbers come before text, text before booleans. Text is
  compared without regard to case, by character code. An empty cell is equal
  to 0, to "" and to FALSE. Two numbers whose difference 15 digits do not show
  (at most 4 units in the last place) are equal: `0.1+0.2=0.3` is TRUE. MATCH,
  the lookups and the criteria compare in the same way.
- A formula that is only a reference to an empty cell is 0.

### Errors

| | |
|---|---|
| `#DIV/0!` | division by zero, an average of nothing |
| `#VALUE!` | a wrong type, a text too long, a wrong choice |
| `#REF!` | the cell referred to was deleted or lies off the sheet |
| `#NAME?` | an unknown name or function |
| `#NUM!` | a result too large, an argument out of range, no solution found |
| `#N/A` | not found; `NA()` |
| `#CIRC!` | the formula depends on its own result |
| `#LITE!` | GUS-Lite does not have the function; never in Full |

An error as an operand or argument is the result; of two the first. Only
IFERROR, IFNA, the IS functions, COUNT, COUNTA and CHOOSE (for what it does not
choose) see errors. IF does not calculate the branch it does not take. AND and OR look at all
their arguments.

`#LITE!` is an error like the others: ISERROR and ISERR see it, IFERROR hides it.
It cannot be written in a formula. CSV, TSV and SYLK files get `#NAME?` in its
place, which other programs know. WK1 has one error for all but `#N/A`.

`#CIRC!` cannot be hidden or tested: a formula that reads a circular cell is
circular, whatever functions stand around the reference. It is a circle only
if the cells are really read: `=IF(A1=1,5,B1)` does not depend on B1 while A1
is 1. So the results never depend on the order of calculation. There is no
iteration.

## References

`A1` is relative, `$A$1` absolute, `$A1` and `A$1` mixed. A relative part keeps
its distance when the formula is copied. What leaves the sheet becomes `#REF!`.

- **Rows or columns inserted**: what lies behind moves. A range grows if
  the place is inside it, not if it is directly before the first or after the
  last row. References pushed off the end of the sheet are `#REF!`; a range is
  cut there.
- **Deleted**: references to a deleted cell become `#REF!`. A range
  shrinks, and is `#REF!` if all of it is gone. A range over all rows or
  columns stays.
- **Cells moved** (on their sheet): references to a moved cell, or to a range
  that lies inside the moved area, follow. The moved formulas point at the same
  cells as before.
- **Sheet deleted**: `#REF!`, without the name of the sheet.

Names stand for a cell, a range or a value. The cells of a name are absolute.

## Numbers

A number is an IEEE 754 double without infinities, NaNs, subnormals and
negative zero: too large a result is `#NUM!`, too small a one is 0. Whole
numbers of 32 bits are kept as integers inside, which nobody can see.

`+ - * /` and square roots are rounded correctly (to nearest, ties to even) and give the
same bits on all machines, with and without an FPU card. The functions are
integer code, too, and give the same bits wherever that code runs; but where
an FPU card is fitted the card does them, unless the setting
`fpu.functions=off` says otherwise (below). Errors in units in the last place, against 113-bit
references (300,000 points for each range):

| | largest error |
|---|---|
| EXP, LN, SIN, COS, ATAN | 0.51 |
| `x^y` for compound interest (1.005^n) | 0.54 |
| `x^360`, `x^37.3` | 0.76, 1.1 |

SIN, COS and TAN take angles below 2^27; beyond that they are `#NUM!`. LOG,
LOG10, ASIN, ACOS, ATAN2, TAN and the money functions combine a few of these
steps and have 15 digits right where the problem itself allows it.

Whole powers up to 256 multiply (up to 8 with the card); `0^0` is `#NUM!`, `0^-1` `#DIV/0!`, a negative
base needs a whole exponent.

**Decimal and binary.** Text becomes the nearest double (19 digits are read).
For files a number is written with the fewest of 15 to 17 digits that give
the same number again. On the screen it has at most 15 digits.

**Rounding.** ROUND and number formats round the 15 digits, half away from
zero: `ROUND(1.005,2)` is 1.01 and `ROUND(-2.5,0)` is -3, although 1.005 is
stored as a little less.

### Why not the compiler's floating point

Neither base machine has an FPU. Cycles on the CMMC-68 (68010, 8 MHz,
emulator), with inputs like 19.99 and 1.2:

| | libgcc | this library | with the FPU card |
|---|---|---|---|
| add, subtract | 1,540-2,600 | 1,540-2,100 | 780 |
| multiply | 6,340-7,000 | 1,900-3,500 | 940 |
| divide | 4,460-6,700 | 3,500-6,800 | 1,110 |
| square root | | 38,000 | 1,320 |
| add to a sum | | 1,540-2,100 | 260 on the card |
| compare | 140 | 460 (15 digits) | not used |
| integer to double | | 590 | not used |

On DOS the emulated floating point of Open Watcom would add 12 KB that must
stay resident; this library's arithmetic is 5 KB. Results are the same on
both machines, with and without a card, which no use of two compilers and two
kinds of FPU would give.

### The FPU card

The CMMC-68 can have an MC68881 or MC68882 on a card. GUS looks for it when the
first formula of a session is about to be calculated (`os_fpu_probe`) and then
does `+ - * /`, square roots and the running sum of SUM, AVERAGE, SUMSQ, VAR,
STDEV, SUMIF and AVERAGEIF on it. Results are the same bits as without it:

- The chip rounds each result to 53 bits, to nearest even, as the library does.
- An infinite result is `#NUM!`. Results near or below the smallest normal
  number are calculated again in integers, because the chip rounds them twice.
- A sum stays in the chip only while all its numbers lie between 2^-959 and
  2^961. The chip's registers have a wider range than a double and would hide
  an overflow or a result that has to be 0.

`tests/unit/t_fpu.c` compares card and integer code. Without the card nothing
changes; the 8087 is the next section.

### The 8087

On DOS an 8087, 80287 or 80387, if fitted (FNINIT, then FNSTSW and FNSTCW must
change what lies in memory), does the same operations through the same table,
with its control word set to round to 53 bits. The bits are the same as in
integers, with the same exceptions for infinite and very small results and for
sums. SIN, LN, powers and the other functions come from the chip as well, unless
`fpu.functions=off`; their last digit can then differ from the integer code and
from the CMMC-68's card. `t_fpu` compares them: on the build host with its own
coprocessor, under emu2 with the emulator of Open Watcom. No real 8087 has been
tried.

**What is done where.** All arithmetic and functions the card has were measured
to be faster there than in integers, and go to it. Cycles per call
(`tests/bench/b_form.c`):

| | integer code | card |
|---|---|---|
| add, subtract | 1,540-2,100 | 780 |
| multiply | 1,900-3,500 | 940 |
| divide | 3,500-6,800 | 1,110 |
| square root | 38,000 | 1,320 |
| ROUND to 0-4 places | 3,100 | 1,500 |
| SIN, COS | 95,000 | 580, 660 |
| ATAN | 78,000 | 590 |
| EXP | 78,000 | 700 |
| LN | 62,000 | 660 |
| `x^y` | 146,000 | 1,100 |
| 64-bit add, subtract | 2,300 | 1,120 |
| 64-bit multiply | 3,500 | 1,140 |
| 64-bit divide | 5,700 | 1,330 |

ASIN and ACOS take 680 and 730 on the card, TAN and LOG10 630 and 700; in
integers they are made of the steps above. ATAN2, LOG with a base, DEGREES,
RADIANS and the money functions keep their 64-bit steps and do each of those
on the card, in its extended precision. Whole powers above 8 are done by EXP
and LN there; without the card, up to 256, by multiplying.

In integers stay comparing (460) and integer to double and back (590 and 620):
they were not tried on the card, but its quickest operation with two numbers,
all of it bringing them there and fetching the result, takes 510. So do decimal
text to double and back (their products need more than 64 bits), and arithmetic
on whole numbers with a small result. ASIN and ACOS of 1 and -1 and SIN, COS and
TAN of large angles are left to the integer code, too. Keeping intermediate
values on the card between the operations of a formula would save, by an estimate from the listing, 250 of
some 8,000 cycles for each operation, and is not done.

Settings, in `gus.ini`:

| | |
|---|---|
| `fpu=auto` | use the card if it is there (default) |
| `fpu=off` | never look for it |
| `fpu.functions=on` | functions, powers and 64-bit steps are done on the card (default) |
| `fpu.functions=off` | functions are integer code |

**With the card doing the functions the last digits of a sheet depend on the machine.** The
same file can show other values on a PC, on a CMMC-68 without the card, and
for a user with the other setting, and comparisons of calculated values can
turn out differently. `+ - * /`, SQRT, ROUND and sums are the same bits
everywhere. In 2,000 random arguments each, card and integer code gave
different doubles this often, always by one unit of 2^-52:

| | differ | of them in 15 digits |
|---|---|---|
| SIN, ATAN, EXP, LN, LOG10, ACOS | 0 | 0 |
| COS, TAN | 1 | 0 |
| ASIN | 2 | 0 |
| `x^y`, both up to 100 | 268 | 18 |

The money functions and ATAN2 were not compared in this way.

The emulator takes these functions from the C library of the PC it runs
on: a real chip has its own errors, and this has to be measured again there.

What the card brings (`tests/bench/b_form.c`, cycles; the host's part of finding
a cell is small there):

| | without | with |
|---|---|---|
| `=A1` (no arithmetic) | 5,300 | 5,300 |
| `=A1*B2+C1` | 12,400 | 8,600 |
| `=ROUND(A1*C1,2)` | 13,200 | 9,200 |
| `=SUM` of 100 fractions | 427,000 | 273,000 |
| `=STDEV` of 100 fractions | 1,460,000 | 786,000 |
| `=SQRT(A1)` | 48,800 | 12,000 |
| `=SIN(A1)` | 105,000 | 10,600 |
| `=A1^1.5` | 135,000 | 8,600 |
| `=PMT(0.05/12,360,200000)` | 169,000 | 34,600 |
| 1,000 times `=A1*B1` | 1.9 s | 1.7 s |
| 1,000 times `=IF(A1>10,ROUND(A1*B1,2),0)` | 2.9 s | 2.6 s |
| one input, 10 dependents and a total | 27 ms | 22 ms |
| one input, 50 dependents and a total | 89 ms | 69 ms |

The 1,000 formulas take less than the 3 s of the specification without the
card, but not the 1 s with it: of about 21,000 cycles for each formula the
arithmetic is about 3,000, and the bench's own cells and the kernel are about
7,500. The rest is finding stale cells, fetching values, and the evaluator.

**Several users.** The chip belongs to one process at a time. NetBSD moves it when
another process touches it, which costs about 8,100 cycles (1 ms) for saving
one state and loading the other, and as much for the first use. That happens at
most once each time the system switches between two sessions that are both
calculating, and a switch alone costs about 50,000 cycles: two or more users who
recalculate at once lose at most a sixth of the switching time more. Sessions
that do not calculate never touch the chip and pay nothing.

## Dates and times

A date is the number of days since 1899-12-30, a time the fraction of a day.

| Number | Date | 1-2-3 and Excel |
|---|---|---|
| 1 | 1899-12-31, a Sunday | 1900-01-01 |
| 60 | 1900-02-28 | 1900-02-29, which never was |
| 61 | 1900-03-01 | the same, and from here on |
| 2958465 | 9999-12-31, the last | the same |

So weekdays and differences are right everywhere, and files of other programs
differ only in January and February 1900. Times are shown to the nearest
second. Two-digit years: 00-29 are 2000-2029, 30-99 are 1930-1999. In `DATE`
a year below 1900 has 1900 added.

## What is typed into a cell

1. Nothing but spaces: the cell is empty.
2. `'` first: the rest is text.
3. `=` first, or `@` and a letter: a formula. Also `+` or `-` before a letter,
   `(`, `$` or `@`, unless it is an amount such as `-$5`.
4. TRUE, FALSE.
5. A number: sign, digits, point, exponent; with commas between thousands (in
   the right places), `$`, `%`, or in parentheses for a negative amount.
6. A date, a time, or a date and a time after a space or `T`:

| Typed | Format it gets |
|---|---|
| `2026-12-29`, `2026/12/29` | `yyyy-mm-dd` |
| `12/29/2026`, `12/29/26`, `12/29` (this year) | `m/d/yyyy`; with the setting `date.order=dmy`: `29/12/2026`, `d/m/yyyy` |
| `29 Dec 2026`, `29-Dec-26`, `29 December`, `Dec 29, 2026` | `d mmm yyyy` |
| `Dec 2026` | `mmm yyyy` |
| `13:45`, `13:45:30`, `1:45 pm`, `1 pm` | `h:mm`, `h:mm:ss`, `h:mm AM/PM` |
| `30:15` | `[h]:mm:ss` |
| date and time | `yyyy-mm-dd hh:mm` |

7. Anything else is text.

Currency gets `$#,##0` or `$#,##0.00`, grouped digits `#,##0` or `#,##0.00`,
percentages `0%` or `0.00%`. VALUE and arithmetic with text read 5 and 6 too.

## Number formats

A format has up to 47 characters and up to four sections separated by `;`: for
positive numbers, negative numbers, zero, and text. A section left out: negative
numbers use the first with a `-`, zero the first, text is shown as it is. The
section for negative numbers has to show the sign itself. A number that rounds
to zero has no sign.

| | |
|---|---|
| `General` or nothing | up to 15 digits; `1E+15` from 1E+15 on and below 0.0001. Rounded to fit the width of the column |
| `0` | a digit, 0 if there is none |
| `#` | a digit, nothing if there is none |
| `?` | a digit, a space if there is none |
| `.` | the point |
| `,` | between places: groups of three; after the last place: divides by 1,000 |
| `%` | times 100, and the sign |
| `E+00` `E-00` | exponent, always with a sign or only with `-` |
| `d` `dd` `ddd` `dddd` | 5, 05, Tue, Tuesday |
| `m` `mm` `mmm` `mmmm` `mmmmm` | 3, 03, Mar, March, M. After `h` or before `s`: minutes |
| `yy` `yyyy` | 26, 2026 |
| `h` `hh` `s` `ss` | 24 hours, or 12 with `AM/PM` or `A/P` in the section |
| `[h]` `[m]` `[s]` | all the hours, minutes, seconds |
| `@` | the text; for a number as General |
| `"text"` `\x` | as it is |
| `_x` | one space |
| `*x`, `[Red]` | accepted and ignored |
| `<` `>` `^` first in a section | left, right, centred |

Other letters need quotes. Other characters stand for themselves. A number
that does not fit into the column, or a date below 0, is a row of `#`.
Without an alignment numbers go right, text left, booleans and errors to the
centre.

### The format of a result

A cell with a formula and no format of its own, nor one of its column, shows its
result in the format that the formula implies. Nothing of it is in a file, and a
format that is chosen, `General` included, always comes first.

| Formula | Format |
|---|---|
| a cell, `IF`, `IFERROR`, `MIN`, `MAX`, `SUM`, `AVERAGE`, `+` and `-` of cells with one format | that format; with others, or a number without one, General |
| date + number, number + date, date - number | that of the date |
| date - date; `*`, `/`, `^` | General |
| date + time | `yyyy-mm-dd hh:mm` |
| `TODAY`, `DATE`, `DATEVALUE` | `yyyy-mm-dd` |
| `EDATE`, `EOMONTH`, `WORKDAY` | that of the first argument, or `yyyy-mm-dd` |
| `NOW` | `yyyy-mm-dd hh:mm` |
| `TIME`, `TIMEVALUE` | `h:mm` |
| `SUM` of times | `[h]:mm` |
| others | General |

Of a range the first 1,000 cells decide. Where such a format does not fit into the
column, or would show a date or time below 0, General is used. It follows when a cell
that the formula refers to gets another format. What a formula implies is kept in six
spare bits of the length of its byte code: a cell takes no more memory for it.

## Functions

Arguments in brackets may be left out. "Values" are values, cells and ranges,
up to 30.

**Arithmetic.** ABS(x), SIGN(x), INT(x) (down), TRUNC(x, [places]),
ROUND(x, places), ROUNDUP, ROUNDDOWN (places below 0 round before the point),
CEILING(x, unit), FLOOR(x, unit), EVEN(x), ODD(x) (away from zero), MOD(x, y)
(has the sign of y), QUOTIENT(x, y), POWER(x, y), SQRT(x), FACT(n) (n to 170),
EXP(x), LN(x), LOG(x, [base 10]), LOG10(x), PI(), SIN, COS, TAN, ASIN, ACOS,
ATAN(x), ATAN2(x, y), DEGREES(x), RADIANS(x).
CEILING and FLOOR take the quotient by its 15 digits: 0.3 is three units of
0.1.

**Statistics.** SUM, PRODUCT, SUMSQ, AVERAGE, COUNT (numbers), COUNTA (all
that is not empty), MIN, MAX, VAR, STDEV (sample), VARP, STDEVP (population) of
values; COUNTBLANK(range), MEDIAN(range), LARGE(range, k), SMALL(range, k),
RANK(x, range, [ascending]), SUMPRODUCT(range, ...) (of equal shape; what is
no number counts as 0), COUNTIF(range, criterion), SUMIF(range, criterion,
[sum range]), AVERAGEIF(range, criterion, [average range]).
A criterion is a value, or text with `=`, `<>`, `<`, `<=`, `>`, `>=` before a
value. Text matches as a whole, without case; `?` is any character, `*` any
number of them, `~` takes their meaning away. A sum range is used from its
first cell, in the shape of the first range.
MEDIAN, LARGE and SMALL need no memory; they read the range several times.

**Logic.** IF(test, value, [else FALSE]), AND, OR, XOR of values, NOT(x),
TRUE(), FALSE(), IFERROR(x, else), IFNA(x, else), NA(), ISBLANK, ISERR (not
#N/A), ISERROR, ISLOGICAL, ISNA, ISNUMBER, ISTEXT, N(x), T(x).

**Text.** LEFT(t, [n]), RIGHT(t, [n]), MID(t, from, n), LEN(t), UPPER, LOWER,
PROPER, TRIM(t), CONCATENATE(t, ...), FIND(what, in, [from]) (exact),
SEARCH(what, in, [from]) (without case; no wildcards), REPLACE(t, from, n, new),
SUBSTITUTE(t, old, new, [which]), REPT(t, n), EXACT(a, b), CHAR(n), CODE(t),
VALUE(t), TEXT(x, format). Places count from 1. Characters are bytes.

**Dates.** DATE(y, m, d) (months and days beyond their end run on),
TIME(h, m, s), TODAY(), NOW(), YEAR, MONTH, DAY, HOUR, MINUTE, SECOND,
WEEKDAY(d, [type]) (1: Sunday is 1; 2: Monday is 1; 3: Monday is 0),
DAYS(end, start), EDATE(d, months), EOMONTH(d, months), DATEVALUE(t),
TIMEVALUE(t).

**Lookup.** VLOOKUP(key, range, column, [nearest TRUE]), HLOOKUP(key, range,
row, [nearest]), LOOKUP(key, range, [result range]), MATCH(key, range, [type])
(1: the last not above, in ascending order; 0: equal; -1: the last not below,
in descending order), INDEX(range, row, [column]) (0: all of them),
CHOOSE(n, ...), ROW([ref]), COLUMN([ref]), ROWS(range), COLUMNS(range).
They look at values of the key's type only, from the first on; text has no
wildcards. IF, CHOOSE and INDEX can give a range to the function around them:
`SUM(IF(A1,B1:B9,C1:C9))`.

**Money.** PMT(rate, n, pv, [fv], [type]), PV(rate, n, pmt, [fv], [type]),
FV(rate, n, pmt, [pv], [type]), NPER(rate, pmt, pv, [fv], [type]),
RATE(n, pmt, pv, [fv], [type], [guess]), IPMT and PPMT(rate, period, n, pv,
[fv], [type]), NPV(rate, values), IRR(range, [guess]), SLN(cost, salvage, life),
SYD(cost, salvage, life, period), DDB(cost, salvage, life, period, [factor]).
Money received is positive, money paid negative; type 1 pays at the beginning
of a period. RATE and IRR approach the result in at most 60 and 50 steps, else
`#NUM!`; they work in slices like everything else.

TODAY and NOW take the time from the host and change only when it says so.

**More arithmetic.** MROUND(x, multiple), GCD, LCM of values, COMBIN(n, k),
PERMUT(n, k), ISEVEN(x), ISODD(x), SINH, COSH, TANH, ASINH, ACOSH, ATANH(x),
DEC2BIN(x, [digits]), DEC2HEX(x, [digits]), BIN2DEC(t), HEX2DEC(t) (10 digits,
negative numbers as a complement), RAND(), RANDBETWEEN(from, to).

**More statistics.** SUMIFS(sum range, range, criterion, ...),
COUNTIFS(range, criterion, ...), AVERAGEIFS (all ranges of one shape),
SUBTOTAL(function, range, ...), MODE (at most 2,040 numbers), GEOMEAN,
HARMEAN, AVEDEV, DEVSQ, PERCENTILE(range, 0 to 1), QUARTILE(range, 0 to 4),
PERCENTRANK(range, x), CORREL, COVAR (x range, y range), SLOPE, INTERCEPT, RSQ
(y range, x range), FORECAST(x, y range, x range),
FREQUENCY(numbers, limits): an array with one row more than there are limits.
SUBTOTAL: 1 AVERAGE, 2 COUNT, 3 COUNTA, 4 MAX, 5 MIN, 6 PRODUCT, 7 STDEV,
8 STDEVP, 9 SUM, 10 VAR, 11 VARP, without the rows a filter hides; 101 to 111
leave out rows hidden by hand, too. The host says which rows are hidden
(`FmHost.hidden`). Cells with a SUBTOTAL of their own are left out.

**Matrices.** TRANSPOSE(a), MMULT(a, b), MINVERSE(a), MDETERM(a) (to 45 x 45;
pivots are chosen by size). SUMPRODUCT takes arrays, too.

**More dates.** DATEDIF(from, to, unit) (`Y`, `M`, `D`, `YM`, `MD`, `YD`),
WORKDAY(from, days, [holidays]), NETWORKDAYS(from, to, [holidays]),
WEEKNUM(d, [type]), ISOWEEKNUM(d), DAYS360(from, to, [European]),
YEARFRAC(from, to, [basis 0 to 4]).

**More money.** MIRR(range, finance rate, reinvest rate), CUMIPMT and
CUMPRINC(rate, n, pv, first, last, type), EFFECT(rate, n), NOMINAL(rate, n),
DB(cost, salvage, life, period, [months]).

**More text, information, places.** TEXTJOIN(between, skip empty, ...),
CLEAN(t), FIXED(x, [places to 30], [no commas]), TYPE(x), ISREF(x),
ISNONTEXT(x), ADDRESS(row, column, [kind], [A1 TRUE], [sheet]),
INDIRECT(text) (A1 style only), OFFSET(ref, down, right, [rows], [columns]).

RAND and RANDBETWEEN are new at each calculation of all. Their numbers come
from a seed of the host (`FmHost.seed`), the cell and the place in the formula:
the same seed gives the same numbers on every machine. What INDIRECT and OFFSET
refer to is known only when they are calculated: such formulas are calculated
again after every change.

Modules can add up to 64 functions (`fm_func_add`).

## Arrays

An array formula belongs to a rectangle of cells. Its first cell has the text
`=ARRAY(rows,cols,body)`, the others `=ARRAYPART(down,right)` with their
distance from it; both are only written by programs. In it, operators and the
functions of one value work on whole ranges, value by value: `A1:A9*B1:B9`. A
single row, column or value is repeated; what is missing elsewhere is `#N/A`.
Outside an array formula a range where one value is wanted is `#VALUE!`, but
SUMPRODUCT, MMULT and other functions that take arrays calculate their
arguments in this way everywhere.

An array has at most 2,040 values (`FM_ARRAY_MAX`), else `#NUM!`. IF with
arrays can be nested six deep. Criteria (COUNTIF...) are single values. An
array formula that reads its own cells is `#CIRC!`.

## Byte code

Postfix, one byte for an operation, then its operands, high byte first. The
numbers of the operations are in `form_int.h`.

| | Bytes |
|---|---|
| whole number | 2, 3 or 5 |
| other number | 9 |
| text | 2 + length |
| cell | 4: operation, row (2), column (1); 5 with a sheet |
| range | 7; 8 with a sheet |
| name | 3 |
| operator, parentheses | 1 |
| function | 3 |
| IF | two jumps of 3 more |
| array constant | its rows and columns, then its values |
| first cell, other cell of an array formula | 5 in front; 5 |

The operation of a reference says which parts are absolute. The others are
distances from the formula's cell, modulo the size of the sheet, so copies of
a formula have the same code. Row 0xFFFF is `#REF!`. `=A1*B1+C1` takes 14
bytes, `=SUM(A1:A100)` 10, `=IF(A1>0,B1*1.2,0)` 32.

## Dependencies and recalculation

Formulas that lie together in a rectangle and have the same references, at the
same distances, share one entry of 16 bytes and 16 more for each different
reference. A column of 1,000 copies of `=A1*B1` takes 48 bytes; 1,000 formulas
that have nothing in common 48 bytes each. Ranges are one reference, whatever
their size. An index of 1 KB finds the readers of a cell in at most eight short
lists.

After a change the formulas that depend on it are marked, area by area. Then
each marked one is calculated. If it needs one that is still marked, that one
goes first; 6 bytes for each one waiting. All is done in slices of a few
operations. If memory is short, everything can be recalculated without the
dependencies.

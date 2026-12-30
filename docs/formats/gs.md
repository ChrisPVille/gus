# The `.gs` format: Show decks (version 1)

A deck is a text in the format of [gw.md](gw.md) with another first line,
other styles and a few more properties. Everything said there holds: one line
is one header or one paragraph, the escapes and inline marks, comments, how
unknown keys, tags and marks are kept, and that writing back what was read
yields the same bytes.

```
%gus show 1
%title Pumps
%theme board
@slide-title Pumps for all
@p The year in figures
@slide Sales are up
@li Revenue grew by \b{12 per cent}
@li The north sold more:
@li2 pumps
@note Mention the new customer.
@slide-two For and against
@li cheap
@li:pb loud
@slide-chart Sales by region
@object chart file=sales.gc range=B2:E9 kind=bar
```

- The first line is exactly `%gus show <major>`. A reader refuses another
  major version ("unknown version") and another kind (`%gus write 1`).
- A template, `.gt`, is a deck: the same bytes under another name.
- There is no checksum in the file, as in `.gw`: it is made to be written by
  hand, too. The journal beside it holds size and CRC-32 of the file it belongs
  to (gj.md); edits, undo, recovery and versions are operations of the text.

## Slides

A paragraph whose tag is `slide` or begins with `slide-` starts a slide; its
text is the title, the tag the layout. The slide goes on to the next such
paragraph.

| Tag | Layout | What it is for |
|---|---|---|
| `slide` | bullets | the usual one |
| `slide-title` | title | title in the middle of the slide, text below it centred |
| `slide-two` | two columns | |
| `slide-table` | table | |
| `slide-chart` | chart | an object |
| `slide-quote` | quotation | the text in the middle of the height, `@p` at the right: who said it |
| `slide-code` | code | |

Layouts say where text stands and what a program offers next, not what is
allowed: every slide may hold every kind of paragraph.

- A `slide-...` tag a reader does not know is a slide with bullets. The tag is
  kept.
- `@h1` and `@title` start a slide like `slide` and `slide-title`, and `@h2` to
  `@h4` count as list items of level 1 to 3, so that a text of Write whose
  first line was changed is a deck.
- Paragraphs before the first title are a slide without one.
- An empty deck has one slide.
- A program shows at most 4000 slides and, on a slide, items of the first 65,535
  paragraphs; what is behind them stays in the file.

## On the slide

| Tag | |
|---|---|
| `li li2 li3` | bullets of three levels |
| `ol ol2 ol3` | numbered items; levels 1 and 3 count 1, 2, level 2 a, b |
| `p` | text |
| `quote` | quotation |
| `code` | one line of a program; it is not wrapped |
| `th tr` | heading and row of a table, cells separated by TAB; a column of numbers stands at the right |
| `caption` | small text, centred |
| `object` | something another module draws, see below |
| `note` | speaker notes: never on the slide |

Other tags are text. Unknown ones keep their names.

Two flags have a meaning of their own:

- `:pb`: the second column of `slide-two` starts here. Without one the items
  are shared evenly.
- `:kn`: the next item appears together with this one. On a title: the whole
  slide appears at once.

## Steps

While presenting, a slide first shows its title and then a step more at a time.
A step is an item of the first level with those below it, a paragraph, a table
row (the heading comes with the first one), a run of code lines, a quotation or
an object. A caption comes with what is above it. Titles and quotations appear
at once, and so does everything if the deck has `%reveal all`.

## Objects

`@object TYPE key=value ...` is a place for something that is not text. Show
gives it the room the text of the slide leaves, two objects sharing it evenly.
It knows nothing about it but the first word; the module that has registered the
TYPE (src/show/gusshow.h) draws it. Without one there is a frame with the text
of the paragraph.

The paragraph has at most 999 characters. Words are `key=value`; a value with
blanks stands in quotation marks, and `""` in it is one.

### chart

A chart is drawn by Calc (src/calc/cashow.c). `kind=`, `title=`, `xtitle=`,
`ytitle=`, `legend=`, `min=`, `max=`, `step=`, `format=` and `xformat=` are
those of a chart in a workbook ([gc.md](gc.md)). Its numbers are in the deck:

```
@object chart kind=line labels="Jan;Feb;Mar" names="North;South"
 v1=120;135;90 v2=80;;110
```

(one line in the file)

| Word | |
|---|---|
| `labels` | the categories, separated by `;`. Without them: 1, 2, 3 ... |
| `names` | of the series |
| `v1` ... `v6` | the numbers of each series, with a point for decimals; an empty place is a gap |
| `x` | of `kind=scatter`: the numbers of x. Without them: 1, 2, 3 ... |

or in a workbook (not on DOS, where such a chart is a frame with its text):

| Word | |
|---|---|
| `file` | the workbook, relative to the deck |
| `sheet` | its sheet; without it the first one |
| `chart=N` | the chart `%chartN` of that sheet; other words change it |
| `range`, `by`, `heads` | cells instead, as in gc.md; without `by` and `heads` they are found out |

Chart... in the Slides menu asks for these words. It writes those it has fields
for first and keeps all others behind them; with `chart=N` it writes `kind` and
`legend` only if the user has changed them.

### table

Cells of a workbook, drawn by Show (src/show/shtable.c; not on DOS, where
there is a frame with the text):

```
@object table file=sales.gc sheet=May range=A1:C5
```

| Word | |
|---|---|
| `file` | the workbook, relative to the deck |
| `sheet` | its sheet; without it the first one |
| `range` | the cells or the name of a range, as in gc.md: at most 12 columns and 60 rows |
| `heads=no` | the first row is no heading |

Linked Table... in the Slides menu asks for them.

### files

The saved file is read when the slide is shown or printed, and again when its
size or time has changed or the user asks for it (Refresh Links).

## Properties

| Key | |
|---|---|
| `title` | of the deck: at the foot of each slide |
| `author` | |
| `theme` | `classic` (the default), `plain`, `board`, `paper`; another name is `classic` and is kept |
| `style` | style sheet for paper, `.gss`, as in `.gw`; it says what differs from the sheet of the theme |
| `reveal` | `all`: slides appear at once |
| `page`, `header`, `footer` | paper, as in `.gw`; without `footer` the title and the page number are printed |
| `lang`, `rev`, `history` | as in `.gw` |

## On paper

A slide is printed in the size of its style sheet, or smaller until its text
fits. What does not fit in the smallest size is left out: whole lines at the end
of the slide, and what is too long for a cell of a table or a line of code on a
line printer. GUS then says from which slide on, and on how many; `gus show`
says it on standard error, and its exit status stays 0.

## Conversion

From a text of Write or from Markdown: headings of level 1 are slides, those
below list items, whose own lists go a level deeper. If there is exactly one
heading 1 and there are headings 2, it is the title slide and those are the
slides. Lists, tables, quotations and code stay what they are, and a slide with
nothing else gets their layout. Text of up to 100 characters stays on the
slide; longer text, and all that follows a paragraph beginning with `Note:`, up
to the next heading, becomes speaker notes.

To Markdown or plain text: the same the other way, notes as paragraphs that
begin with `Note:`. Layouts other than the title, `:pb`, `:kn` and themes are
lost.

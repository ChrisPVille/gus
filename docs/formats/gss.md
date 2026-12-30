# Style sheets: `.gss` (version 1)

A style sheet says how each paragraph style looks on the screen and in
print. A document names its sheet in `%style name.gss`; the sheet is looked
for beside the document, then in `<config>/styles/`, then in the library
directory. Without one (or for styles the sheet does not define), the
built-in defaults below apply. Editing a style sheet is a checked-out
operation (one editor at a time).

```
%gus style 1
%name Report
@p      font=times size=11 lead=13 align=justify after=6
@h1     font=helv-bold size=18 lead=22 before=18 after=9 keep screen=bold,upper
@li     font=times size=11 lead=13 left=18 first=-12 marker=bullet
@code   font=courier size=9 lead=11 left=18 screen=dim
@mine   base=quote left=36 right=36
```

One line per style: the tag as in `.gw` files, then `key=value` settings.
Unknown keys are kept and ignored (FF-3). `base=` names the style whose
settings are the starting point (default: the built-in of the same name, or
`p`).

| Key | Meaning | Default (`p`) |
|---|---|---|
| `font` | `times`, `helv`, `courier`, optionally `-bold`, `-italic`, `-bolditalic` | `times` |
| `size`, `lead` | font size and baseline distance in points (decimals allowed: `10.5`) | 11, 13 |
| `before`, `after` | space above and below in points | 0, 6 |
| `left`, `right`, `first` | indents in points; `first` is relative to `left` and may be negative | 0 |
| `align` | `left`, `center`, `right`, `justify` | `left` |
| `keep` | keep with the next paragraph | off |
| `break` | start a new page | off |
| `widow` | widow and orphan control, `on`/`off` | on |
| `marker` | `bullet`, `dash`, `number` (1. 2. 3., restarting after a paragraph of another style family), `alpha`, or none | none |
| `screen` | comma list for the editor: `bold`, `under`, `dim`, `upper` (shown in capitals), `center`, `indent=N` cells, `prefix=TEXT` | none |

Built-in defaults:

| Style | Print | Screen |
|---|---|---|
| `p` | Times 11/13, after 6 | |
| `title` | Helvetica-Bold 24/28, centred, after 18 | bold, centred, upper |
| `h1` | Helvetica-Bold 18/22, before 18, after 9, keep | bold, upper |
| `h2` | Helvetica-Bold 14/17, before 14, after 6, keep | bold |
| `h3` | Helvetica-Bold 12/15, before 12, after 4, keep | bold, under |
| `h4` | Helvetica-BoldOblique 11/13, before 10, after 3, keep | under |
| `li`, `li2`, `li3` | as `p`, left 18/36/54, first -12, marker bullet/dash/bullet, after 2 | indent 2/4/6, prefix `* `/`- `/`* ` |
| `ol`, `ol2`, `ol3` | as `li*` with marker number/alpha/number, first -18 | indent 2/4/6, prefix by number |
| `quote` | Times-Italic 11/13, left 24, right 24 | indent 4 |
| `code` | Courier 9/11, left 12, after 0, align left, widow off | dim |
| `caption` | Helvetica 9/11, centred, after 9 | centred, dim |
| `tr` | Times 10/12, rules all | cells in a grid |
| `th` | Times-Bold 10/12, rules all, repeats at page tops | bold cells |
| unknown | as `p` | dim, prefix `@name ` |

A page header and footer are set in the font family of `p`, upright, 10 points.
A sheet that defines styles of the names `header` and `footer` says otherwise;
of these only `font` and `size` count.

## Clarifications (from the implementation)

- `tr` and `th` have 2 pt of space before and after, as padding inside the
  rules.
- Each `@style` line starts afresh from `base=`, else the built-in of that
  name, else the sheet's current `p`; a second line for a style replaces the
  first.
- `screen=` replaces the look flags only; indent and prefix change only if
  named. `marker=` also sets the screen prefix or numbering.
- `keep` and `break` accept `=on`/`=off`; `marker=none` and `screen=none`
  clear.
- A deeper bullet level does not interrupt an outer numbered list; a bullet
  at the same level restarts it.
- `prefix=` cannot contain spaces; `~` in it is shown as one. Columns of a table share the width
  equally (no width key in version 1).

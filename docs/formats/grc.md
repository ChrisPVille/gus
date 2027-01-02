# TUI resources: `.grc` (version 1)

Menus, dialogs, strings, commands, key maps and key contexts are defined in
text files under `src/res/` and compiled on the build host by `tools/grc.py`
into compact tables of bytes and words, read through `src/tui/tui_res.c`:

| File in `build/gen` | Contents |
|---|---|
| `gusres.h` | the constants |
| `gusres.c` | what finds a string, command, menu or dialog: resident |
| `gr_maps.c` | the key maps |
| `gr_NAME.c` | strings and contexts of `NAME.grc` |
| `gr_NAME_m.c` | commands, menus and dialogs of `NAME.grc` |

`--leave-out src/res/full.lst` makes the resources of the DOS edition: the commands,
menu items, controls, key maps and help topics of that list are missing, and in help sources what
stands between the lines `@full` and `@all`. The numbers in gusres.h do not change.

In GUS.EXE each `gr_` file is an overlay (`tools/mk/ovl.mk`), and `tui_res.c` copies
out of it: text into a ring of 2 KB, the open menus and the key map into
gusmem. So the pointer that `tui_str` returns is good only until about 1,000
more characters of text were fetched: use it at once or copy it. The build
host does the same and overwrites old text with `#`, so that the tests find
pointers that are kept too long. The CMMC-68 reads the tables in place.
Nothing is parsed at run time except a user's own key map.

`src/res/test.grc` is not part of GUS. The tests of the kit (`t_tui_*`) are linked
with `core.grc` and it alone, in `build/kit`: they do not depend on what the
modules define.

All `src/res/*.grc` files are compiled together, `core.grc` first and the others
in alphabetical order; a name may be defined once. Lines are ASCII; `#` starts a comment; blank lines
are ignored; strings are in double quotes with `\"`, `\\`, `\n` escapes. In
a label, `&` marks the hot letter (`&&` is a literal ampersand).

## Commands

```
command file.save "Save" "Save the document to its file"
command edit.goto "Go To..." "Move to a page, line or bookmark" arg
```

`command NAME "Title" ["Help line"] [arg]`: NAME is dotted lower case
`[a-z0-9.]+`; it becomes `CMD_FILE_SAVE` in gusres.h, numbered from 1 in
compile order. `arg` marks a command that takes an argument when run from
the palette. The title is what the palette lists; the help line shows on the
status line while the item is highlighted in a menu.

## Key contexts and key maps

```
context KC_EDIT
context KC_NOTE in KC_EDIT
own KC_NOTE Ctrl+N
keymap modern
  *      F10        app.menu
  *      Alt+X      app.quit
  KC_EDIT Ctrl+B    text.bold
  KC_EDIT Shift+Left edit.select.left
end
keymap modernvt inherits modern
  *      PF1        app.menu
end
```

`context NAME` defines a key context constant, numbered from 1 (`KC_GLOBAL`
= 0 is predefined and written `*` in maps). `in` names an outer context, defined
before, whose keys count where the inner one has none of its own. A `keymap` block lists
`context key command [argument]` bindings; `inherits` starts from another
map. Key names: a printable character (`a`, `/`), `Space`, or `Enter Tab Esc
Bksp Up Down Left Right Home End PgUp PgDn Ins Del F1..F12 PF1..PF4`, with
prefixes `Shift+ Ctrl+ Alt+` in that order; `Esc x` is accepted as another
spelling of `Alt+x`. The compiled map is sorted for binary search. The name of a
map has at most 9 characters.

`Ctrl+H`, `Ctrl+I`, `Ctrl+M` and `Ctrl+Space` may be bound, but many terminals cannot tell
the first three from Backspace, Tab and Enter: the command needs a second key, which the
menus show until such a key has arrived. Where there is no binding, or not in this
window, they are Backspace, Tab, Enter and Space.

A program must not take away a key that is the same everywhere. The compiler refuses a
binding of a context that hides another one of `*` or of the outer context, and one of
Alt and a letter that hides a title in a menu of this context (see Menus). Where it is
meant, `own CONTEXT KEY...` says so; an `own` that hides nothing is an error, too. This
holds for `modern` and its twin; `classic`, `wordstar` and `lotus` are as they always were.
`tools/keycheck.py` compares `modern` with its tables in `docs/phase2a/keys.md`, in both
directions, as part of `make test`: who changes a key changes the table.

A binding may have two keys, `KC_EDIT Ctrl+K S file.save`: the first one waits
for the second, which counts with and without Ctrl, in either case. The status
line shows the first; Esc takes it back. The first key cannot be Esc or a character
that is typed, nor have a command of its own in the same context. A key that
begins a sequence but is not followed by one of its second keys is never lost
silently: the bell rings.

`Ctrl+S` and `Ctrl+Q` arrive on a PC and on terminals without flow control (the setting
`flow`). On a VT100 they stop and start the line and never arrive, so a map that uses them
must have another key for the same command: `modern` has `Alt+-` and `Alt+X`, `wordstar`
the arrow keys, and `Esc Q` for `Ctrl+Q`.

The built-in maps are `modern` and `classic` (`core.grc` and the modules' files), their
twins `modernvt` and `classicvt`, which GUS takes by itself on a terminal without Alt, and
`wordstar` and `lotus` (`keymaps.grc`), which inherit `classicvt`. A settings file may say
`cua` or `vt100`, the names of before: that is `classic`.

A second `keymap NAME` block for a map that is already defined, in the same
or a later file, adds its bindings to that map; it cannot have an `inherits`
clause. Binding a context and key twice in one map is an error, whichever
blocks the two are in. Inheritance is resolved when all files are read: what
`src/res/edit.grc` adds to `classic` also reaches `classicvt`, unless a block of `classicvt`
itself binds that context and key. In menus the key bound first is shown, so
bindings added later come after those of the first block.

The same binding lines, without the block, form a user's `keys.gk` file in the
settings directory, which is parsed at start-up and laid over the built-in map; a
binding to the command `none` removes a key. It has at most 128 bindings with 256
bytes of arguments, and lines of at most 119 characters; of two lines for one key
the last one counts. `gus keys --check [FILE]` tells what is wrong with such a
file, line by line (status 1), `gus keys --list MAP` prints a built-in map in its
form, and `gus keys --maps` the names of the maps.

## Strings

```
string STR_SAVED "Saved %s"
```

Available as `tui_str(STR_SAVED)`. Behind a number, `%{one|many}` is the first text
if that was 1 and the second if not: `"%u file%{|s} %{was|were} copied"`.

## Menus

```
menu MENU_WRITE
  popup "&File"
    item "&New" file.new
    item "&Open..." file.open
    separator
    item "E&xit" app.quit
  end
  popup "&Edit"
    item "&Undo" edit.undo
    popup "&Case"
      item "&Upper" text.upper
    end
  end
end
```

`menu MENU_X KC_A [KC_B...]` names the key contexts of the windows that have this menu,
for the check of their Alt keys.

A menu is a bar of popups; a popup holds items, separators and nested
popups (one level of nesting). An item names a command; the kit shows that
command's key from the active key map at the right edge, greys the item
when `tui_cmd_state` lacks `TUI_CS_ENABLED`, and shows a check mark with
`TUI_CS_CHECKED`. `item "Label" command "argument"` passes an argument.

The marked letter of a popup in the bar opens it with Alt. It has to be there once
in the bar, and must not be an Alt key that a map binds everywhere (`*`), which
would come first: the compiler refuses both. A menu with one popup has no bar.

`extend "&Help"`, items, `end` at the top level adds items to the popup of this
label in every menu bar that has it, behind a separator: this is how the
accessories come into the menus of all modules.

## Dialogs

```
dialog DLG_FIND "Find" 54 14
  label  -             2 1 11 "Fi&nd what:"
  edit   ID_FIND_TEXT 14 1 24 max=80
  label  -             2 2 11 "&Style:"
  combo  ID_FIND_STYLE 14 2 24
  check  ID_FIND_CASE  2 4 20 "Match &case"
  group  -            24 3 14 4 "Direction"
  radio  ID_FIND_DOWN 26 4 10 "&Down"
  radio  ID_FIND_UP   26 5 10 "&Up"
  list   ID_FIND_LIST  2 7 48 3
  text   ID_FIND_NOTE  2 10 48 1 ""
  progress ID_FIND_BAR 2 11 48
  button IDOK         40 1 10 "OK" default
  button IDCANCEL     40 3 10 "Cancel"
end
```

`dialog NAME "Title" width height [test]` gives the outer size in cells (frame
included); the kit centres it. Each control line is `kind id x y width
[height] ["Label"] [options]`, positions relative to the client area (inside
the frame). `-` as the id is for controls never addressed from code. Other
ids become constants numbered from 100 within the whole resource set, except
the predefined `IDOK 1 IDCANCEL 2 IDYES 3 IDNO 4 IDHELP 5`.

| Kind | Height | Notes |
|---|---|---|
| `label` | 1 | static text; its hot letter focuses the next control |
| `text` | given | static multi-line text, set from code |
| `edit` | 1 | one-line field; `max=N` (default 80, up to 255), `num` digits only, `password` shows stars, `file` for the name of a file, a printer or a device: a character that GUS does not have is refused, not entered as `{u+0141}` |
| `check` | 1 | `[X] Label` |
| `radio` | 1 | `(*) Label`; consecutive radio lines form a group |
| `list` | given | scrolling list with a scroll bar; rows from `tui_dlg_list` |
| `combo` | 1 | field that drops down a list of the rows from `tui_dlg_list`; `edit` option lets the user type too |
| `group` | given | a frame with a title |
| `progress` | 1 | bar, 0..1000 |
| `button` | 1 | `< Label >`; option `default` (Enter presses it) |
| `tabs` | 1 | a row of tabs from the text `"&One|&Two"`; the controls behind it with the option `page N` (from 1) show only with that tab |
| `tree` | given | a list whose rows can be opened and closed; rows from `tui_dlg_tree` |
| `grid` | given | cells in rows and columns with a heading, a cell cursor and scrolling both ways; its cells from `tui_dlg_grid` |

The compiler refuses a text that does not fit: a `text` is broken into lines as the program
does it, and a check box takes 4 cells more than its label, a button 2. Texts that the
program sets (`tui_dlg_set_text`) it cannot see.

Tab order is file order. Controls with a hot letter are reached with
Alt+letter, with F10 (PF1 on a VT100) and then the letter, or with the letter alone
unless the focus is on a control that takes letters itself (edit, list, combo).
F10 and then Tab is Shift+Tab. Esc cancels a dialog; it stands for Alt only where
the letter follows at once, as when a terminal program sends Alt+letter that way.
A hot letter presses a button, switches a check box, selects a radio button,
and for a label or group moves to the next control that takes the focus.

Every control has a marked letter, its own or that of the label or group before it, and
none stands twice on a page: the compiler refuses a dialog without them. OK and Cancel
need none. Alt+O is OK and Alt+C is Cancel, unless something else in the dialog has the
letter; that is an error as long as its label has another free letter, and else
`grc.py --notes` tells it. A field beside another one has the option `with` and no label of
its own: it shares the letter before it in this row, and the letter pressed again goes
on to it. The text of a check box without a label comes from the program, which marks a
letter with `tui_dlg_mark`. `test` behind the size is for dialogs of the unit tests, which
are not checked.

## Help topics

Help text lives in `src/res/help/*.txt`, compiled by `grc.py` into one
`gus.hlp` data file installed in the library directory: `@topic name
Title` starts a topic; text follows as paragraphs; `[[name|shown text]]`
is a link. `@index word, other word` lines within a topic name further words
under which it is to be found. The compiler adds a topic `index` with a link to
each topic under its title and its words, sorted; what would read the same gets
the program it is of: "Export and Import (Calc)".

A line `@functions A D` stands for the functions of Calc from A to D, made from the
strings `STR_FN_*` of `src/res/func.grc`, which the helper of the entry line shows as
well.

`@for name name ...` says that F1 on a menu line with one of these commands, or in
one of these dialogs (`DLG_...`), leads to this topic, and to the line or paragraph
that follows. Topics of different programs (the part of the name before the `.`) can
have a place for the same command. `make help-check` (`grc.py --anchors FILE...`)
lists the commands of menus and the dialogs that have none.

A line that begins with a blank is shown as it is and must fit into the narrowest box
help is shown in, 68 characters. A longer one is an error unless it is a row of a
table whose last column, after two blanks or more, begins at character 34 or before:
the viewer wraps that column. `\[[` stands for two brackets that are no link. The same
sources produce the printed manual, `gus help --print` or `--export` (`src/app/appman.c`).

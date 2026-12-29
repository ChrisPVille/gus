# TUI resources: `.grc` (version 1)

Menus, dialogs, strings, commands, key maps and key contexts are defined in
text files under `res/` and compiled on the build host by `tools/grc.py`
into compact tables of bytes and words, read through `src/tui/tui_res.c`:

| File in `build/gen` | Contents |
|---|---|
| `gusres.h` | the constants |
| `gusres.c` | what finds a string, command, menu or dialog: resident |
| `gr_maps.c` | the key maps |
| `gr_NAME.c` | strings and contexts of `NAME.grc` |
| `gr_NAME_m.c` | commands, menus and dialogs of `NAME.grc` |

In GUS.EXE each `gr_` file is an overlay (`mk/ovl.mk`), and `tui_res.c` copies
out of it: text into a ring of 2 KB, the open menus and the key map into
gusmem. So the pointer that `tui_str` returns is good only until about 1,000
more characters of text were fetched: use it at once or copy it. The build
host does the same and overwrites old text with `#`, so that the tests find
pointers that are kept too long. The CMMC-68 reads the tables in place.
Nothing is parsed at run time except a user's own key map.

`res/test.grc` is not part of GUS. The tests of the kit (`t_tui_*`) are linked
with `core.grc` and it alone, in `build/kit`: they do not depend on what the
modules define.

All `res/*.grc` files are compiled together, `core.grc` first and the others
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
keymap cua
  *      F10        app.menu
  *      Alt+X      app.quit
  KC_EDIT Ctrl+B    text.bold
  KC_EDIT Shift+Left edit.select.left
end
keymap vt100 inherits cua
  *      PF1        app.menu
end
```

`context NAME` defines a key context constant, numbered from 1 (`KC_GLOBAL`
= 0 is predefined and written `*` in maps). A `keymap` block lists
`context key command [argument]` bindings; `inherits` starts from another
map. Key names: a printable character (`a`, `/`), `Space`, or `Enter Tab Esc
Bksp Up Down Left Right Home End PgUp PgDn Ins Del F1..F12 PF1..PF4`, with
prefixes `Shift+ Ctrl+ Alt+` in that order; `Esc x` is accepted as another
spelling of `Alt+x`. `Ctrl+S` and `Ctrl+Q` are rejected by the compiler
(rule 10). The compiled map is sorted for binary search.

A second `keymap NAME` block for a map that is already defined, in the same
or a later file, adds its bindings to that map; it cannot have an `inherits`
clause. Binding a context and key twice in one map is an error, whichever
blocks the two are in. Inheritance is resolved when all files are read: what
`res/edit.grc` adds to `cua` also reaches `vt100`, unless a block of `vt100`
itself binds that context and key. In menus the key bound first is shown, so
bindings added later come after those of the first block.

The same binding lines, without the block, form a user's `keys.gk` file,
which is parsed at start-up and laid over the built-in map; a binding to
the command `none` removes a key.

## Strings

```
string STR_SAVED "Saved %s"
```

Available as `tui_str(STR_SAVED)`.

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

A menu is a bar of popups; a popup holds items, separators and nested
popups (one level of nesting). An item names a command; the kit shows that
command's key from the active key map at the right edge, greys the item
when `tui_cmd_state` lacks `TUI_CS_ENABLED`, and shows a check mark with
`TUI_CS_CHECKED`. `item "Label" command "argument"` passes an argument.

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

`dialog NAME "Title" width height` gives the outer size in cells (frame
included); the kit centres it. Each control line is `kind id x y width
[height] ["Label"] [options]`, positions relative to the client area (inside
the frame). `-` as the id is for controls never addressed from code. Other
ids become constants numbered from 100 within the whole resource set, except
the predefined `IDOK 1 IDCANCEL 2 IDYES 3 IDNO 4 IDHELP 5`.

| Kind | Height | Notes |
|---|---|---|
| `label` | 1 | static text; its hot letter focuses the next control |
| `text` | given | static multi-line text, set from code |
| `edit` | 1 | one-line field; `max=N` (default 80, up to 255), `num` digits only, `password` shows stars |
| `check` | 1 | `[X] Label` |
| `radio` | 1 | `(*) Label`; consecutive radio lines form a group |
| `list` | given | scrolling list with a scroll bar; rows from `tui_dlg_list` |
| `combo` | 1 | field that drops down a list of the rows from `tui_dlg_list`; `edit` option lets the user type too |
| `group` | given | a frame with a title |
| `progress` | 1 | bar, 0..1000 |
| `button` | 1 | `< Label >`; option `default` (Enter presses it) |

Tab order is file order. Controls with a hot letter are reached with
Alt+letter, or with the letter alone unless the focus is on a control that
takes letters itself (edit, list, combo): from those the user of a VT100 tabs
out first. Esc cancels a dialog; it stands for Alt only where the letter
follows within 60 ms, as when a terminal program sends Alt+letter that way.
A hot letter presses a button, switches a check box, selects a radio button,
and for a label or group moves to the next control that takes the focus.

## Help topics

Help text lives in `res/help/*.txt`, compiled by `grc.py` into one
`gus.hlp` data file installed in the library directory: `@topic name
Title` starts a topic; text follows as paragraphs; `[[name|shown text]]`
is a link. The compiler adds a topic `index` with links to all others,
sorted by title. The same sources produce the printed manual.

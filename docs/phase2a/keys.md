# Phase 2A: one modern set of keys

Status: design, nothing built. It answers UX-012, UX-040, OWN-06, OWN-13 and
OWN-20 and the owner's decisions on keys. Once agreed, the tables here are
what `src/res/*.grc` must say.

What was checked and how: today's keys were read from the resource files by a
script, with the project's own compiler (`tools/grc.py`). The behaviour of Esc,
of the decoder and of DOS was read in the code; the decoder was also run on the
byte strings named here. What is said about window managers, and about
terminals other than Konsole, is general knowledge and is marked (K). It should
be tried on the real machines before the work is called done.

## a. Principles

1. The default keys are those of MS Office and LibreOffice.
2. Today's keys stay, as a map one can choose. It is called `classic`.
3. A common operation has one key, the same in every program.
4. A menu shows only a key that this terminal can send. If the modern key
   cannot arrive, the menu shows the second key.
5. Every command that has a key today keeps one, or this document says that it
   does not. Three do not; they are listed in f.
6. Left closes one level of a menu. Esc closes the whole menu.
7. Flow control (Ctrl+S, Ctrl+Q) is left to the line only on terminal types
   that need it. Save and Exit have second keys there.
8. A program may give a common key its own meaning only where this document
   lists it. The compiler of resources checks this.

Names in the setting Key Map: `auto` (the same as `modern`), `modern`,
`classic`, `wordstar`, `lotus`. Inside, `modern` and `classic` each have a
small twin for terminals without Alt and F1 to F4 (`modernvt`, `classicvt`),
and GUS chooses it by itself. Today's `cua` becomes `classic` and today's
`vt100` becomes `classicvt`. A settings file that says `cua` or `vt100` is read
as `classic`. `wordstar` and `lotus` build on `classicvt` and do not change.

## b. What a terminal can send

"Yes" means that GUS can tell the combination from every other one.

| Keys | xterm | Konsole | Linux console | VT100 | VT220 | PC (DOS) |
| --- | --- | --- | --- | --- | --- | --- |
| Ctrl+letter, other than the next three rows | yes | yes | yes | yes | yes | yes |
| Ctrl+I, Ctrl+M (Tab, Enter) | only if asked (1) | only if asked (1) | no | no | no | yes, after a change (2) |
| Ctrl+H (Backspace) | only if asked (1) | only if asked (1) | no | no | no | yes, after a change (2) |
| Ctrl+S, Ctrl+Q | yes, flow control off | yes, flow control off | yes, flow control off | no, the line keeps them | no, the line keeps them | yes |
| Ctrl+Space | yes, as byte 0 | yes, as byte 0 | yes, as byte 0 | not used (3) | not used (3) | yes, after a change (2) |
| Ctrl+digit | no | no | no | no | no | no |
| Alt+key | yes (4) | yes | yes | Esc, then the key | Esc, then the key | yes |
| Esc by itself | yes, after 60 ms | yes, after 60 ms | yes, after 60 ms | see d | F11 stands there; see d | yes |
| Arrows | yes | yes | yes | yes | yes | yes |
| Shift+arrows, Ctrl+arrows | yes | yes | no | no | no | yes |
| Shift+Tab | yes | yes | arrives as Alt+Tab (5) | no | no | yes |
| F1 to F4 | yes | yes | yes | PF1 to PF4 | PF1 to PF4 | yes |
| F5 | yes | yes | yes | no | no | yes |
| F6 to F10 | yes | yes | yes | no | yes | yes |
| F11, F12 | yes | yes | yes | no | F12 yes; F11 is used as Esc | yes |
| Shift, Ctrl or Alt with a function key | yes | yes, see f.1 | no | no | no | yes |
| Ins, Del, PgUp, PgDn | yes | yes | yes | no | yes (Insert Here, Remove, Prev, Next) | yes |
| Home, End | yes | yes | yes | no | Find, Select | yes |
| Help, Do | - | - | - | no | as F1 and F10 | - |

Notes:

1. A terminal sends these only after a request: `CSI > 4 ; 2 m`
   (modifyOtherKeys, xterm) or `CSI > 1 u` (the kitty protocol). GUS asks for
   neither today, and its decoder ignores the answers. Konsole 26.08, which is
   installed here, holds code for the kitty protocol as a choice of its
   profile; whether it is on by default is not known. Terminals built on VTE
   may have neither (K).
2. `scr_pc.c` turns these into Tab, Backspace, Enter and a plain space. The
   scan code in the same word tells them apart, so the change is small.
3. Byte 0 is also what a bad line gives. On a serial terminal it stays
   ignored.
4. The Terminal of macOS does not send Alt unless told to (K). See the setting
   in d.
5. This opens the next window today. On this terminal type GUS should read
   `ESC Tab` as Shift+Tab.

Linear mode is a way of drawing, not a terminal. It can have any row above. It
shows no menus, so the second key must also be what help and prompts say.
Ctrl+^ (Where Am I) stays its main key.

What GUS does about each gap:

| Gap | Rule |
| --- | --- |
| Ctrl+I, Ctrl+H, Ctrl+M not told apart | They are Tab, Backspace and Enter. The menu shows `Ctrl+T`, `Ctrl+\`, `Alt+I`. |
| The terminal was asked, but has not shown that it obeys | The menu shows the second key until the first such key has arrived. |
| Ctrl+S kept by the line | The menu shows `Esc -` for Save, and `Esc X` for Exit. |
| No Alt | Esc, then the key. The menu shows `Esc X` and not `Alt+X`. |
| No function keys | PF1 menu, PF2 help, PF3 select, PF4 palette. Esc and a digit is F1 to F9, except for the styles in a text (see f). |
| No Shift+arrows | PF3 (F8 where there is one) starts a selection, then move. |
| No Home, End, PgUp, PgDn | `Esc (` and `Esc )`, `Esc Up` and `Esc Down`, `Esc <` and `Esc >`. |
| No Shift, Ctrl or Alt with a function key | A second key, or the menu or the palette. The table says which. |

Flow control is on for the types vt52, vt100, vt102, vt220, vt320 and for a
type GUS does not know on a real serial line. It is off on a pseudo terminal
(xterm, Konsole, ssh) whatever the type, and on the Linux console. A setting
"Flow control: auto, on, off" covers a VT220 behind ssh and the like.

As built: GUS obeys the two bytes itself and does not leave them to the driver of
the system (`IXON` is off). Ctrl+S stops the output with `tcflow()`, only Ctrl+Q
starts it again, no other key. Neither reaches the key maps there. If the output
was stopped for a second or more, the last line then says so and names the key of
Save; a terminal that stops the line because its buffer is full takes less.

## c. The key table

How to read it:

- "Modern default" is what the menu shows where the terminal can send it.
  "Second key" works at the same time.
- "VT100 / VT220" is what the menu shows there, with flow control on. One entry
  means both are the same. `Esc X` is two keys: Esc, then X. "(menu)" means no
  key there, use the menu; "(palette)" means no key and not in the menu of the
  program either, use PF4.
- "Key today" is the present map. "(VT: ...)" are keys only the present VT100
  map has. This column becomes `classic`.
- "Change" is against today. **new default**: the first key is another one.
  **added**, **gone**: other keys. **new key**: the command had none here.
  **no key**: it loses the one it had.
- "Everywhere" means in every window.

A command has more than one row if its keys differ between programs.

Counts: 247 commands with a key (a style counts as one each), and 14 more that only
the WordStar and 1-2-3 maps bind. 54 of the 247 change in at least one program: 26
have a new default key, 8 have a key where they had none, and the rest gain
or lose one in some program.

### Files and leaving

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Exit `app.quit` | `Ctrl+Q` | `Alt+X`, `Alt+F4` | `Esc X` | `Alt+X` | **new default**; **added** `Alt+F4` | everywhere |
| New `file.new` | `Ctrl+N` | - | `Ctrl+N` | `Ctrl+N` | same | everywhere but Notes (text), Notes (list), Cards, Cal, Plan |
| New `file.new` | - | - | (palette) | `Ctrl+N` | **no key** | Notes (text), Notes (list), Cards, Cal, Plan |
| Open `file.open` | `Ctrl+O` | `Ctrl+F12` | `Ctrl+O` | `Ctrl+O`, `Ctrl+F12` | same | everywhere |
| Save `file.save` | `Ctrl+S` | `Shift+F12`, `Alt+-` | `Esc -` | `Ctrl+W`, `Shift+F12` | **new default**; **added** `Alt+-`; **gone** `Ctrl+W` | everywhere |
| Save As `file.saveas` | `F12` | - | (palette) / `F12` | `F12` | same | everywhere |
| Print `file.print` | `Ctrl+P` | - | `Ctrl+P` | `Ctrl+P` | same | everywhere |

Save keeps the keys `Shift+F12` and `Alt+-`. On a VT100 `Esc -` was Close; who
types it from habit saves, which does no harm.

### Help, menus and windows

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Menu Bar `app.menu` | `F10` | - | `PF1` | `F10` (VT: `PF1`) | same | everywhere |
| Help `app.help` | `F1` | - | `PF2` | `F1` (VT: `PF2`) | same | everywhere |
| Menu Here `app.context` | `Shift+F10` | - | (palette) | `Shift+F10` | same | everywhere |
| Where Am I `app.where` | `Ctrl+^` | - | `Ctrl+^` | `Ctrl+^` | same | everywhere |
| Command Palette `app.palette` | `Alt+F10` | - | `PF4` | `Alt+F10` (VT: `PF4`) | same | everywhere |
| Redraw Screen `app.redraw` | `Ctrl+L` | - | `Ctrl+L` | `Ctrl+L` | same | everywhere |
| Next Window `window.next` | `Ctrl+F6` | `Ctrl+Tab` | `Esc Tab` | `Ctrl+F6` (VT: `Esc Tab`) | **added** `Ctrl+Tab` | everywhere |
| Previous Window `window.prev` | `Shift+Ctrl+F6` | `Shift+Ctrl+Tab` | (menu) | `Shift+Ctrl+F6` | **added** `Shift+Ctrl+Tab` | everywhere |
| Close Window `window.close` | `Ctrl+W` | `Ctrl+F4` | `Ctrl+W` | `Ctrl+F4` (VT: `Esc -`) | **new default**; **gone** `Alt+-` | everywhere but Viewer, Desk lists, Preview |
| Close Window `window.close` | `q` | `F3`, `Ctrl+W`, `Ctrl+F4` | `q` | `q`, `F3`, `Ctrl+F4` (VT: `Esc -`) | **added** `Ctrl+W`; **gone** `Alt+-` | Viewer |
| Close Window `window.close` | `q` | `Ctrl+W`, `Ctrl+F4` | `q` | `q`, `Ctrl+F4` (VT: `Esc -`) | **added** `Ctrl+W`; **gone** `Alt+-` | Desk lists, Preview |
| Zoom `window.zoom` | `Ctrl+F10` | - | (menu) | `Ctrl+F10` (VT: `Esc =`) | **gone** `Alt+=` | everywhere |
| Move Window `window.move` | `Ctrl+F7` | - | (menu) | `Ctrl+F7` | same | everywhere |
| Size Window `window.size` | `Ctrl+F8` | - | (menu) | `Ctrl+F8` | same | everywhere |
| Window List `window.list` | `Alt+0` | - | `Esc 0` | `Alt+0` | same | everywhere |

### Edit

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Undo `edit.undo` | `Ctrl+Z` | - | `Ctrl+Z` | `Ctrl+Z`, `Alt+Bksp` | **gone** `Alt+Bksp` | Write, Show, Notes (text), Calc, Calc (chart), Cards, Cal, Plan |
| Undo `edit.undo` | `Ctrl+Z` | - | `Ctrl+Z` | `Ctrl+Z` | same | Notes (list) |
| Redo `edit.redo` | `Ctrl+Y` | - | `Ctrl+Y` | `Ctrl+Y` | same | Write, Show, Notes (text), Notes (list), Calc, Calc (chart), Cards, Cal, Plan |
| Cut `edit.cut` | `Ctrl+X` | `Shift+Del` | `Ctrl+X` | `Ctrl+X`, `Shift+Del` | same | Write, Show, Notes (text), Calc |
| Copy `edit.copy` | `Ctrl+C` | `Ctrl+Ins` | `Ctrl+C` | `Ctrl+C`, `Ctrl+Ins` | same | Write, Show, Notes (text), Calc, Cards |
| Paste `edit.paste` | `Ctrl+V` | `Shift+Ins` | `Ctrl+V` | `Ctrl+V`, `Shift+Ins` | same | Write, Show, Notes (text), Calc, Cards |
| Select All `edit.selectall` | `Ctrl+A` | - | `Ctrl+A` | `Ctrl+A` | same | Write, Show, Notes (text), Calc |
| New Paragraph `edit.newline` | `Enter` | - | `Enter` | `Enter` | same | Write, Show, Notes (text) |
| Tab `edit.tab` | `Tab` | - | `Tab` | `Tab` | same | Write, Show, Notes (text) |
| Delete Left `edit.backspace` | `Bksp` | `Shift+Bksp` | `Bksp` | `Bksp`, `Shift+Bksp` | same | Write, Show, Notes (text) |
| Delete Left `edit.backspace` | `Bksp` | - | `Bksp` | `Bksp` | same | Calc |
| Delete `edit.delete` | `Del` | `Ctrl+D` | `Ctrl+D` / `Del` | `Del`, `Ctrl+D` | same | Write, Show, Notes (text) |
| Delete `edit.delete` | `Del` | - | (menu) / `Del` | `Del` | same | Calc |
| Delete Word Left `edit.delwordleft` | `Ctrl+Bksp` | `Alt+Bksp` | `Esc Bksp` | `Ctrl+Bksp`, `Alt+B` | **added** `Alt+Bksp`; **gone** `Alt+B` | Write, Show, Notes (text) |
| Delete Word Right `edit.delwordright` | `Ctrl+Del` | `Alt+D` | `Esc D` | `Ctrl+Del`, `Alt+D` | same | Write, Show, Notes (text) |
| Overtype `edit.overtype` | `Ins` | `Alt+Y` | `Esc Y` / `Ins` | `Ins`, `Alt+Y` | same | Write, Show, Notes (text) |

### Find

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Find `edit.find` | `Ctrl+F` | - | `Ctrl+F` | `Ctrl+F` | same | Write, Show, Notes (text), Calc |
| Find Next `edit.findnext` | `F3` | `Alt+/` | `Esc /` | `F3`, `Alt++` | **added** `Alt+/`; **gone** `Alt++` | Write, Show, Notes (text), Calc |
| Find Previous `edit.findprev` | `Shift+F3` | `Alt+?` | `Esc ?` | `Shift+F3`, `Alt+?` | same | Write, Show, Notes (text), Calc |
| Replace `edit.replace` | `Ctrl+H` | `Ctrl+\` | `Ctrl+\` | `Alt+/` | **new default**; **added** `Ctrl+\`; **gone** `Alt+/` | Write, Show, Notes (text), Calc |
| Go To `edit.goto` | `Ctrl+G` | `F5` | `Ctrl+G` | `F5`, `Alt+:` | **new default**; **gone** `Alt+:` | Write, Notes (text) |
| Go To `edit.goto` | `Ctrl+G` | - | `Ctrl+G` | `F5`, `Alt+:` | **new default**; **gone** `F5`, `Alt+:` | Show |
| Go To `edit.goto` | `Ctrl+G` | `F5`, `Alt+5` | `Ctrl+G` | `F5`, `Alt+5`, `Alt+:` | **new default**; **gone** `Alt+:` | Calc |

### Select

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Extend Selection `edit.extend` | `F8` | - | `PF3` / `F8` | `F8` (VT: `PF3`) | same | Write, Show, Notes (text), Calc |
| Extend Selection `edit.extend` | - | - | `PF3` | (VT: `PF3`) | same | everywhere but Write, Show, Notes (text), Calc |
| Select Left `edit.select.left` | `Shift+Left` | - | `PF3`, then move | `Shift+Left` | same | Write, Show, Notes (text), Calc |
| Select Right `edit.select.right` | `Shift+Right` | - | `PF3`, then move | `Shift+Right` | same | Write, Show, Notes (text), Calc |
| Select Up `edit.select.up` | `Shift+Up` | - | `PF3`, then move | `Shift+Up` | same | Write, Show, Notes (text), Calc |
| Select Down `edit.select.down` | `Shift+Down` | - | `PF3`, then move | `Shift+Down` | same | Write, Show, Notes (text), Calc |
| Select Word Left `edit.select.wordleft` | `Shift+Ctrl+Left` | - | `PF3`, then move | `Shift+Ctrl+Left` | same | Write, Show, Notes (text), Calc |
| Select Word Right `edit.select.wordright` | `Shift+Ctrl+Right` | - | `PF3`, then move | `Shift+Ctrl+Right` | same | Write, Show, Notes (text), Calc |
| Select to Start of Line `edit.select.home` | `Shift+Home` | - | `PF3`, then move | `Shift+Home` | same | Write, Show, Notes (text), Calc |
| Select to End of Line `edit.select.end` | `Shift+End` | - | `PF3`, then move | `Shift+End` | same | Write, Show, Notes (text), Calc |
| Select Page Up `edit.select.pageup` | `Shift+PgUp` | - | `PF3`, then move | `Shift+PgUp` | same | Write, Show, Notes (text), Calc |
| Select Page Down `edit.select.pagedown` | `Shift+PgDn` | - | `PF3`, then move | `Shift+PgDn` | same | Write, Show, Notes (text), Calc |
| Select to Top `edit.select.top` | `Shift+Ctrl+Home` | - | `PF3`, then move | `Shift+Ctrl+Home` | same | Write, Show, Notes (text), Calc |
| Select to Bottom `edit.select.bottom` | `Shift+Ctrl+End` | - | `PF3`, then move | `Shift+Ctrl+End` | same | Write, Show, Notes (text), Calc |
| Select Paragraph Up `edit.select.paraup` | `Shift+Ctrl+Up` | - | `PF3`, then move | `Shift+Ctrl+Up` | same | Write, Show, Notes (text), Calc |
| Select Paragraph Down `edit.select.paradown` | `Shift+Ctrl+Down` | - | `PF3`, then move | `Shift+Ctrl+Down` | same | Write, Show, Notes (text), Calc |

### Move

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Left `edit.left` | `Left` | - | `Left` | `Left` | same | everywhere but Calc (chart), Cards, Found, Showing, Term |
| Right `edit.right` | `Right` | - | `Right` | `Right` | same | everywhere but Calc (chart), Cards, Found, Showing, Term |
| Up `edit.up` | `Up` | - | `Up` | `Up` | same | everywhere but Calc (chart), Showing, Term |
| Down `edit.down` | `Down` | - | `Down` | `Down` | same | everywhere but Calc (chart), Showing, Term |
| Word Left `edit.wordleft` | `Ctrl+Left` | `Alt+Left` | `Esc Left` | `Ctrl+Left` (VT: `Esc Left`) | same | Write, Show, Notes (text), Calc |
| Word Right `edit.wordright` | `Ctrl+Right` | `Alt+Right` | `Esc Right` | `Ctrl+Right` (VT: `Esc Right`) | same | Write, Show, Notes (text), Calc |
| Start of Line `edit.home` | `Home` | `Alt+(` | `Esc (` / `Home` | `Home` (VT: `Esc (`) | same | Write, Show, Notes (text) |
| Start of Line `edit.home` | `Home` | `Alt+(` | `Esc (` / `Home` | `Home` | **added** `Alt+(` | Calc |
| End of Line `edit.end` | `End` | `Alt+)` | `Esc )` / `End` | `End` (VT: `Esc )`) | same | Write, Show, Notes (text) |
| End of Line `edit.end` | `End` | `Alt+)` | `Esc )` / `End` | `End` | **added** `Alt+)` | Calc |
| Page Up `edit.pageup` | `PgUp` | `Alt+Up` | `Esc Up` / `PgUp` | `PgUp` (VT: `Esc Up`) | same | everywhere but Calc (chart), Desk, Viewer, Preview, Showing, Term |
| Page Up `edit.pageup` | `PgUp` | `-`, `Alt+Up` | `-` / `PgUp` | `PgUp`, `-` (VT: `Esc Up`) | same | Viewer |
| Page Up `edit.pageup` | `PgUp` | `-` | `-` / `PgUp` | `PgUp`, `-` | same | Preview |
| Page Down `edit.pagedown` | `PgDn` | `Alt+Down` | `Esc Down` / `PgDn` | `PgDn` (VT: `Esc Down`) | same | Write, Show, Notes (text), Notes (list), Cards, Cal, Plan, Files, Found |
| Page Down `edit.pagedown` | `PgDn` | - | `Esc Down` | `PgDn` (VT: `Esc Down`) | same | Calc |
| Page Down `edit.pagedown` | `PgDn` | `Space`, `Alt+Down` | `Space` / `PgDn` | `PgDn`, `Space` (VT: `Esc Down`) | same | Viewer, Desk lists |
| Page Down `edit.pagedown` | `PgDn` | `Space` | `Space` / `PgDn` | `PgDn`, `Space` | same | Preview |
| Top `edit.top` | `Ctrl+Home` | `Alt+<` | `Esc <` | `Ctrl+Home` (VT: `Esc <`) | same | Write, Show, Notes (text), Calc |
| Top `edit.top` | `Home` | `Alt+<` | `Esc <` / `Home` | `Home` (VT: `Esc <`) | same | Notes (list), Cards, Cal, Plan, Files, Viewer, Desk lists, Found |
| Top `edit.top` | `Home` | `Alt+<` | `Esc <` / `Home` | `Home` | **added** `Alt+<` | Desk |
| Bottom `edit.bottom` | `Ctrl+End` | `Alt+>` | `Esc >` | `Ctrl+End` (VT: `Esc >`) | same | Write, Show, Notes (text), Calc |
| Bottom `edit.bottom` | `End` | `Alt+>` | `Esc >` / `End` | `End` (VT: `Esc >`) | same | Notes (list), Cards, Cal, Plan, Files, Viewer, Desk lists, Found |
| Bottom `edit.bottom` | `End` | `Alt+>` | `Esc >` / `End` | `End` | **added** `Alt+>` | Desk |
| Paragraph Up `edit.paraup` | `Ctrl+Up` | `Alt+{` | `Esc {` | `Ctrl+Up` (VT: `Esc {`) | same | Write, Show, Notes (text), Notes (list) |
| Paragraph Up `edit.paraup` | `Ctrl+Up` | `Alt+{` | `Esc {` | `Ctrl+Up` | **added** `Alt+{` | Calc |
| Paragraph Down `edit.paradown` | `Ctrl+Down` | `Alt+}` | `Esc }` | `Ctrl+Down` (VT: `Esc }`) | same | Write, Show, Notes (text), Notes (list) |
| Paragraph Down `edit.paradown` | `Ctrl+Down` | `Alt+}` | `Esc }` | `Ctrl+Down` | **added** `Alt+}` | Calc |

### Accessories and the other programs

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Accessories `acc.menu` | `Ctrl+_` | - | `Ctrl+_` | `Ctrl+_` | same | everywhere |
| Insert Date `acc.date` | `Alt+F6` | - | (menu) | `Alt+F6` | same | everywhere |
| Calculator `acc.calculator` | `Alt+F7` | - | (menu) | `Alt+F7` | same | everywhere |
| Characters `acc.characters` | `Alt+F8` | - | (menu) | `Alt+F8` | same | everywhere |
| Clipboard History `acc.clipboard` | `Alt+F9` | - | (menu) | `Alt+F9` | same | everywhere |
| Compose `acc.compose` | `Ctrl+]` | - | `Ctrl+]` | - | **new key** | everywhere |
| Home `desk.home` | `Alt+G` | - | `Esc G` | `Alt+G` | same | everywhere |
| File Manager `desk.files` | `Alt+A` | - | `Esc A` | `Alt+A` | same | everywhere but Calc |
| File Manager `desk.files` | `Alt+A` | - | `Esc A` | - | **new key** | Calc |
| Run Command `desk.run` | `Alt+R` | - | `Esc R` | `Alt+R` | same | everywhere but Calc |
| Run Command `desk.run` | `Alt+R` | - | `Esc R` | - | **new key** | Calc |
| My Commands `desk.tools` | `Alt+Z` | - | `Esc Z` | `Alt+Z` | same | everywhere |
| Settings `desk.settings` | `Alt+C` | - | `Esc C` | `Alt+C` | same | everywhere but Calc |
| Settings `desk.settings` | `Alt+C` | - | `Esc C` | - | **new key** | Calc |
| Find in Files `desk.search` | `Alt+\` | - | `Esc \` | `Alt+\` | same | everywhere |
| Quick Note `notes.capture` | `Alt+!` | - | `Esc !` | `Alt+!` | same | everywhere |
| Notes `notes.open` | `Alt+@` | - | `Esc @` | `Alt+@` | same | everywhere |
| Journal Page `notes.journal` | `F11` | `Alt+$` | `Esc $` | `F11` | **added** `Alt+$` | everywhere but Calc |
| Journal Page `notes.journal` | `F11` | `Alt+$` | `Esc $` | - | **new key** | Calc |
| Quick Task `plan.capture` | `Alt++` | - | `Esc +` | - | **new key** | Write, Show, Notes (text), Calc |
| Quick Task `plan.capture` | `Alt++` | - | `Esc +` | `Alt++` | same | everywhere but Write, Show, Notes (text), Calc |

### Format: every text

These work in Write, in the outline of Show and in the text of a note.

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Bold `text.bold` | `Ctrl+B` | - | `Ctrl+B` | `Ctrl+B` | same | Write, Show, Notes (text), Calc |
| Italic `text.italic` | `Ctrl+I` | `Ctrl+T` | `Ctrl+T` | `Ctrl+T` | **new default** | Write, Show, Notes (text) |
| Underline `text.under` | `Ctrl+U` | - | `Ctrl+U` | `Ctrl+U` | same | Write, Show, Notes (text) |
| Typewriter `text.mono` | `Alt+=` | - | `Esc =` | `Ctrl+K` | **new default**; **gone** `Ctrl+K` | Write, Show, Notes (text) |
| Superscript `text.super` | `Alt+^` | - | `Esc ^` | `Alt+^` | same | Write, Show, Notes (text) |
| Subscript `text.sub` | `Alt+_` | - | `Esc _` | `Alt+_` | same | Write, Show, Notes (text) |
| Strike Through `text.strike` | `Alt+~` | - | `Esc ~` | `Alt+~` | same | Write, Show, Notes (text) |
| Plain Characters `text.plain` | `Ctrl+Space` | `Alt+Space` | `Esc Space` | `Alt+Space` | **new default** | Write, Show, Notes (text) |
| Body text `para.style p` | `Alt+P` | - | `Esc P` | `Alt+P` | same | Write, Show, Notes (text) |
| Heading 1 `para.style h1` | `Alt+1` | - | `Esc 1` | `Alt+1` | same | Write, Show, Notes (text) |
| Heading 2 `para.style h2` | `Alt+2` | - | `Esc 2` | `Alt+2` | same | Write, Show, Notes (text) |
| Heading 3 `para.style h3` | `Alt+3` | - | `Esc 3` | `Alt+3` | same | Write, Show, Notes (text) |
| Heading 4 `para.style h4` | `Alt+4` | - | `Esc 4` | `Alt+4` | same | Write, Show, Notes (text) |
| Title `para.style title` | `Alt+5` | - | `Esc 5` | `Alt+5` | same | Write, Notes (text) |
| Title `para.style title` | - | - | (palette) | `Alt+5` | **no key** | Show |
| Caption `para.style caption` | `Alt+6` | - | `Esc 6` | `Alt+6` | same | Write, Show, Notes (text) |
| Bullets `para.style li` | `Alt+B` | - | `Esc B` | `Alt+L` | **new default**; **gone** `Alt+L` | Write, Show, Notes (text) |
| Numbers `para.style ol` | `Alt+.` | - | `Esc .` | `Alt+N` | **new default**; **gone** `Alt+N` | Write, Show, Notes (text) |
| Quotation `para.style quote` | `Alt+Q` | - | `Esc Q` | `Alt+Q` | same | Write, Show, Notes (text) |
| Code `para.style code` | `Alt+K` | - | `Esc K` | `Alt+K` | same | Write, Show, Notes (text) |
| Page Break Before `para.break` | `Ctrl+Enter` | `Alt+Enter` | `Esc Enter` | `Ctrl+Enter`, `Alt+Enter` | same | Write, Show, Notes (text) |
| Keep with Next `para.keep` | `Alt+J` | - | `Esc J` | `Alt+J` | same | Write, Show, Notes (text) |
| Show Marks `view.marks` | `Alt+*` | - | `Esc *` | `Alt+*` | same | Write, Show, Notes (text) |
| Raise Level `para.promote` | `Shift+Tab` | `Shift+Alt+Left`, `Alt+;` | `Esc ;` | `Shift+Tab`, `Shift+Alt+Left`, `Alt+;` | same | Write, Show, Notes (text) |
| Raise Level `para.promote` | `Shift+Alt+Left` | `Alt+;` | `Esc ;` | `Shift+Alt+Left`, `Alt+;` | same | Notes (list) |
| Lower Level `para.demote` | `Shift+Alt+Right` | `Alt+'` | `Esc '` | `Shift+Alt+Right`, `Alt+'` | same | Write, Show, Notes (text), Notes (list) |

### Write

Most rows here work in every text, because Show and Notes use the same editor.

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Align Left `para.left` | `Alt+,` | - | `Esc ,` | `Alt+,` | same | Write, Show, Notes (text) |
| Centre `para.center` | `Ctrl+E` | - | `Ctrl+E` | `Ctrl+E` | same | Write, Show, Notes (text) |
| Align Right `para.right` | `Ctrl+R` | - | `Ctrl+R` | `Ctrl+R` | same | Write, Show, Notes (text) |
| Alignment of the Style `para.align` | `Ctrl+J` | - | `Ctrl+J` | `Alt+.` | **new default**; **gone** `Alt+.` | Write, Show, Notes (text) |
| Suggest Changes `sug.mode` | `Alt+#` | - | `Esc #` | `Alt+#` | same | Write, Show, Notes (text) |
| Accept Suggestion `sug.accept` | `Alt+"` | - | `Esc "` | `Alt+"` | same | Write, Show, Notes (text) |
| Reject Suggestion `sug.reject` | `Alt+:` | - | `Esc :` | `Ctrl+G` | **new default**; **gone** `Ctrl+G` | Write, Show, Notes (text) |
| Spelling `spell.check` | `F7` | `Alt+7` | `Esc 7` / `F7` | `F7`, `Alt+7` | same | Write, Show, Notes (text) |
| Print Preview `file.preview` | `Ctrl+F2` | `Alt+9` | `Esc 9` | `Ctrl+F9`, `Alt+9` | **new default**; **gone** `Ctrl+F9` | Write, Show, Notes (text) |
| Style `para.pick` | `Alt+8` | - | `Esc 8` | `Alt+8` | same | Write, Show, Notes (text) |
| Outline `view.outline` | `Shift+F2` | `Alt+%` | `Esc %` | `Shift+F2` | **added** `Alt+%` | Write |
| Comment `note.add` | `Alt+M` | - | `Esc M` | `Alt+M` | same | Write, Show, Notes (text) |
| Next Comment `note.next` | `Alt+]` | - | `Esc ]` | `Alt+]` | same | Write, Show, Notes (text) |

### Show

"Showing" is the presentation itself.

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| List or Text `notes.other` | `F6` | `Alt+\|` | `Esc \|` / `F6` | `F6`, `Alt+\|` | same | Show, Notes (text) |
| Outline `notes.outline` | `F9` | `Alt+%` | `Esc %` / `F9` | `F9`, `Alt+%` | same | Show, Notes (text), Notes (list) |
| Present `show.present` | `F5` | `Alt+5` | `Esc 5` | `Alt+S`, `Shift+F5` | **new default**; **added** `Alt+5`; **gone** `Alt+S`, `Shift+F5` | Show |
| New Slide `show.new` | `Ctrl+M` | `Alt+I` | `Esc I` | `Alt+I` | **new default** | Show |
| Speaker Notes `show.notes` | `Alt+U` | - | `Esc U` | `Alt+U` | same | Show |
| Present from Here `show.here` | `Shift+F5` | - | (menu) | - | **new key** | Show |
| Next `show.next` | `Space` | `Right`, `Down`, `n` | `Space` | `Space`, `Right`, `Down`, `n` | same | Showing |
| Previous `show.prev` | `Bksp` | `Left`, `Up`, `p` | `Bksp` | `Bksp`, `Left`, `Up`, `p` | same | Showing |
| Next Slide `show.nextslide` | `PgDn` | `+` | `+` / `PgDn` | `PgDn`, `+` | same | Showing |
| Previous Slide `show.prevslide` | `PgUp` | `-` | `-` / `PgUp` | `PgUp`, `-` | same | Showing |
| First Slide `show.first` | `Home` | `<` | `<` / `Home` | `Home`, `<` | same | Showing |
| Last Slide `show.last` | `End` | `>` | `>` / `End` | `End`, `>` | same | Showing |
| Go to Slide `show.goto` | `Enter` | - | `Enter` | `Enter` | same | Showing |
| Blank Screen `show.blank` | `b` | `.` | `b` | `b`, `.` | same | Showing |
| End Presentation `show.end` | `q` | `Esc` | `q` | `q`, `Esc` | same | Showing |

### Notes

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Tick `notes.check` | `Shift+F9` | - | (menu) | `Shift+F9` | same | Notes (text) |
| Rename Note `notes.rename` | `F2` | `Alt+&` | `Esc &` | `F2`, `Alt+&` | same | Notes (text) |
| Rename Note `notes.rename` | `F2` | `Alt+2`, `Alt+&` | `Esc 2` | `F2`, `Alt+&` | **added** `Alt+2` | Notes (list) |
| Tags `notes.tags` | `F4` | `` Alt+` `` | `` Esc ` `` | `` Alt+` `` | **new default** | Notes (text) |
| Tags `notes.tags` | `F4` | `Alt+4`, `` Alt+` `` | `Esc 4` | `` Alt+` `` | **new default**; **added** `Alt+4` | Notes (list) |
| Follow Link `notes.follow` | `Alt+O` | - | `Esc O` | `Alt+O` | same | Notes (text), Notes (list) |
| Linked From `notes.links` | `Alt+I` | - | `Esc I` | `Alt+$` | **new default**; **gone** `Alt+$` | Notes (text), Notes (list) |
| Insert Link `notes.link` | `Ctrl+K` | - | `Ctrl+K` | - | **new key**; none in `classic`, where `Ctrl+K` is Typewriter | Notes (text) |
| New Note `notes.new` | `Ctrl+N` | - | `Ctrl+N` | - | **new key** | Notes (text) |
| New Note `notes.new` | `Ctrl+N` | `Ins`, `F7`, `Alt+7` | `Ctrl+N` | - | **new key** | Notes (list) |
| Edit Note `notes.select` | `Enter` | - | `Enter` | `Enter` | same | Notes (list) |
| List or Text `notes.other` | `Tab` | `F6`, `Alt+\|` | `Tab` | `Tab`, `F6`, `Alt+\|` | same | Notes (list) |
| Delete Note `notes.delete` | `Del` | `F8`, `Alt+8`, `Ctrl+D` | `Esc 8` / `Del` | `Del`, `Ctrl+D` | **added** `F8`, `Alt+8` | Notes (list) |
| Show All `notes.unfilter` | `Ctrl+A` | - | `Ctrl+A` | `Ctrl+U` | **new default**; **gone** `Ctrl+U` | Notes (list) |
| Read Again `notes.refresh` | `Ctrl+R` | - | `Ctrl+R` | `Ctrl+R` | same | Notes (list) |
| Search Notes `notes.search` | `Ctrl+F` | - | `Ctrl+F` | `Ctrl+F` | same | Notes (list) |

Ctrl+K stays free in the other texts, for an Insert Link of theirs (UX-077).

### Calc

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Paste Values `calc.pastevalues` | `Alt+V` | - | `Esc V` | `Alt+V` | same | Calc |
| Edit Cell `calc.edit` | `F2` | `Alt+2` | `Esc 2` | `F2`, `Alt+2` | same | Calc |
| Fixed Reference `calc.abs` | `F4` | `Alt+4` | `Esc 4` | `F4`, `Alt+4` | same | Calc |
| Calculate Now `calc.now` | `F9` | `Alt+9` | `Esc 9` / `F9` | `F9`, `Alt+9` | same | Calc, Calc (chart) |
| Sum `calc.sum` | `Alt+=` | - | `Esc =` | `Alt+A` | **new default**; **gone** `Alt+A` | Calc |
| Fill Down `calc.fill.down` | `Ctrl+D` | - | `Ctrl+D` | `Ctrl+D` | same | Calc |
| Fill Right `calc.fill.right` | `Ctrl+R` | - | `Ctrl+R` | `Ctrl+R` | same | Calc |
| Insert `calc.insert` | `Alt+I` | - | `Esc I` | `Alt+I` | same | Calc |
| Delete `calc.delete` | `Alt+K` | - | `Esc K` | `Alt+K` | same | Calc |
| Select Rows `calc.select.row` | `Alt+O` | - | `Esc O` | `Alt+R` | **new default**; **gone** `Alt+R` | Calc |
| Select Columns `calc.select.col` | `Ctrl+Space` | `Alt+U` | `Esc U` | `Alt+C` | **new default**; **added** `Alt+U`; **gone** `Alt+C` | Calc |
| Number Format `calc.format` | `Alt+1` | - | `Esc 1` | `Alt+1` | same | Calc |
| Next Sheet `calc.sheet.next` | `Ctrl+PgDn` | `Alt+N` | `Esc N` | `Ctrl+PgDn`, `Alt+N` | same | Calc |
| Previous Sheet `calc.sheet.prev` | `Ctrl+PgUp` | `Alt+P` | `Esc P` | `Ctrl+PgUp`, `Alt+P` | same | Calc |
| New Chart `calc.chart.new` | `Alt+F1` | `Alt+B` | `Esc B` | `F11` (VT: `Esc H`) | **new default**; **added** `Alt+B`; **gone** `F11`, `Alt+H` | Calc |
| Note `calc.note` | `Shift+F2` | `Alt+M` | `Esc M` | `Shift+F2`, `Alt+M` | same | Calc |
| Choose from List `calc.choose` | `Alt+Down` | `Alt+J` | `Esc J` | `Alt+Down`, `Alt+J` | same | Calc |
| Next Part `calc.pane` | `F6` | `Alt+6` | `Esc 6` / `F6` | `F6`, `Alt+6` | same | Calc |
| Array Formula `calc.array` | `Alt+Enter` | - | `Esc Enter` | `Alt+Enter` | same | Calc |
| Delete Chart `calc.chart.delete` | `Del` | - | (menu) / `Del` | `Del` | same | Calc (chart) |
| Change Chart `calc.chart.edit` | `F2` | `Alt+2` | `Esc 2` | `F2`, `Alt+2` | same | Calc (chart) |

One key differs by terminal, as it does today: on a VT100 `Esc Down` is Page Down
in Calc, and not Choose from List, which has `Esc J`.

While a formula is typed, Choose from List opens the helper of the entry line at once
(functions, names and sheets, or the arguments); without the key it opens after a pause
of half a second. The key had no other use there: it entered the formula first.

With the list of the helper open, however it came, nothing in it is chosen, and Enter takes
the formula as it was typed (owner, 2027-01-02):

| Key | Nothing chosen | An entry chosen |
| --- | --- | --- |
| `Enter` | enters the formula as typed | puts the entry into the formula |
| `Tab` | puts the first entry into the formula; enters it if the word is whole (TRUE, a name) | puts the entry into the formula |
| `Down` | chooses the first entry | the next entry |
| `Up` | nothing | the entry before; from the first one back to nothing chosen |
| `Esc` | closes the list, the entry stays | the same |
| click, double click | chooses, takes | the same |
| `PgUp`, `PgDn`, `Home`, `End`, `Left`, `Right` and all others | as without the list | the same |

### Cards

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change |
| --- | --- | --- | --- | --- | --- |
| Edit Contact `cards.edit` | `Enter` | - | `Enter` | `Enter` | same |
| New Contact `cards.add` | `Ctrl+N` | `Ins`, `F7`, `Alt+7` | `Ctrl+N` | `Ins`, `F7`, `Alt+7` | **new default** |
| Delete Contact `cards.delete` | `Del` | `F8`, `Alt+8` | `Esc 8` / `Del` | `Del`, `F8`, `Alt+8` | same |
| Duplicate Contact `cards.duplicate` | `F5` | `Alt+5` | `Esc 5` | `F5`, `Alt+5` | same |
| Notes `cards.notes` | `F3` | `Alt+3` | `Esc 3` | `F3`, `Alt+3` | same |
| Dial `cards.dial` | `Ctrl+T` | - | `Ctrl+T` | `Ctrl+T` | same |
| Find `cards.find` | `Ctrl+F` | - | `Ctrl+F` | `Ctrl+F` | same |
| Show Category `cards.category` | `F4` | `Alt+4` | `Esc 4` | `F4`, `Alt+4` | same |
| Show All `cards.all` | `Ctrl+A` | - | `Ctrl+A` | `Ctrl+A` | same |
| History `cards.history` | `F6` | `Alt+6` | `Esc 6` / `F6` | `F6`, `Alt+6` | same |
| Sort `cards.sort` | `F9` | `Alt+9` | `Esc 9` / `F9` | `F9`, `Alt+9` | same |

### Cal

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change |
| --- | --- | --- | --- | --- | --- |
| Open Event `cal.edit` | `Enter` | - | `Enter` | `Enter` | same |
| New Event `cal.new` | `Ctrl+N` | `Ins`, `F7`, `Alt+7` | `Ctrl+N` | `Ins`, `F7`, `Alt+7` | **new default** |
| Delete Event `cal.delete` | `Del` | `F8`, `Alt+8` | `Esc 8` / `Del` | `Del`, `F8`, `Alt+8` | same |
| Duplicate Event `cal.duplicate` | `F5` | `Alt+5` | `Esc 5` | `F5`, `Alt+5` | same |
| Notes `cal.notes` | `F3` | `Alt+3` | `Esc 3` | `F3`, `Alt+3` | same |
| Day `cal.day` | `d` | - | `d` | `d` | same |
| Week `cal.week` | `w` | - | `w` | `w` | same |
| Month `cal.month` | `m` | - | `m` | `m` | same |
| Agenda `cal.agenda` | `a` | - | `a` | `a` | same |
| Today `cal.today` | `t` | - | `t` | `t` | same |
| Go to Date `cal.goto` | `g` | `Ctrl+G` | `g` | `g`, `Ctrl+G` | same |
| Next `cal.next` | `n` | - | `n` | `n` | same |
| Previous `cal.prev` | `p` | - | `p` | `p` | same |
| Find Event `cal.find` | `Ctrl+F` | `/` | `Ctrl+F` | `Ctrl+F`, `/` | same |
| Meeting Notes `cal.meeting` | `F6` | `Alt+6` | `Esc 6` / `F6` | `F6`, `Alt+6` | same |
| Next Free Time `cal.free` | `f` | - | `f` | `f` | same |
| Journal Page `cal.journal` | `j` | - | `j` | `j` | same |
| Calendars `cal.calendars` | `F4` | `Alt+4` | `Esc 4` | `F4`, `Alt+4` | same |

### Plan

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change |
| --- | --- | --- | --- | --- | --- |
| Edit Task `plan.edit` | `Enter` | - | `Enter` | `Enter` | same |
| New Task `plan.new` | `Ctrl+N` | `Ins`, `F7`, `Alt+7` | `Ctrl+N` | `Ins`, `F7`, `Alt+7` | **new default** |
| New Subtask `plan.sub` | `Ctrl+U` | - | `Ctrl+U` | `Ctrl+U` | same |
| Delete Task `plan.delete` | `Del` | `F8`, `Alt+8` | `Esc 8` / `Del` | `Del`, `F8`, `Alt+8` | same |
| Notes `plan.notes` | `F3` | `Alt+3` | `Esc 3` | `F3`, `Alt+3` | same |
| Due Date `plan.due` | `Ctrl+E` | - | `Ctrl+E` | `Ctrl+E` | same |
| Depends On `plan.after` | `Ctrl+D` | - | `Ctrl+D` | `Ctrl+D` | same |
| Start or Stop Clock `plan.clock` | `Ctrl+K` | - | `Ctrl+K` | `Ctrl+K` | same |
| Find `plan.find` | `Ctrl+F` | - | `Ctrl+F` | `Ctrl+F` | same |
| Show List `plan.lists` | `F4` | `Alt+4` | `Esc 4` | `F4`, `Alt+4` | same |
| Show Tag `plan.tags` | `F5` | `Alt+5` | `Esc 5` | `F5`, `Alt+5` | same |
| Show `plan.scope` | `F6` | `Alt+6` | `Esc 6` / `F6` | `F6`, `Alt+6` | same |
| Show All `plan.all` | `Ctrl+A` | - | `Ctrl+A` | `Ctrl+A` | same |
| Sort `plan.sort` | `F9` | `Alt+9` | `Esc 9` / `F9` | `F9`, `Alt+9` | same |
| Group `plan.group` | `Alt+U` | - | `Esc U` | `Ctrl+G` | **new default**; **gone** `Ctrl+G` |
| Go to Today `plan.today` | `Ctrl+T` | `Ctrl+G` | `Ctrl+T` | `Ctrl+T` | **added** `Ctrl+G` |
| Move Left `plan.left` | `Ctrl+Left` | `Alt+;`, `Alt+Left` | `Esc ;` | `Ctrl+Left`, `Alt+;` (VT: `Esc Left`) | same |
| Move Right `plan.right` | `Ctrl+Right` | `Alt+'`, `Alt+Right` | `Esc '` | `Ctrl+Right`, `Alt+'` (VT: `Esc Right`) | same |
| Move Up `plan.up` | `Ctrl+Up` | `Alt+{` | `Esc {` | `Ctrl+Up` (VT: `Esc {`) | same |
| Move Down `plan.down` | `Ctrl+Down` | `Alt+}` | `Esc }` | `Ctrl+Down` (VT: `Esc }`) | same |

These keys of Plan are in the code, not in a map, and stay: `1` to `4` choose
the view, `Space` marks a task done, `+` and `-` change the scale of the chart,
letters filter the list.

### Files

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change |
| --- | --- | --- | --- | --- | --- |
| Open Entry `files.open` | `Enter` | - | `Enter` | `Enter` | same |
| Parent Directory `files.up` | `Bksp` | - | `Bksp` | `Bksp` | same |
| Other Pane `files.other` | `Tab` | - | `Tab` | `Tab` | same |
| Rename File `files.rename` | `F2` | `Shift+F6`, `Alt+2` | `Esc 2` | `F2`, `Shift+F6`, `Alt+2` | same |
| View `files.view` | `F3` | `Alt+3` | `Esc 3` | `F3`, `Alt+3` | same |
| File Properties `files.info` | `F4` | `Alt+4` | `Esc 4` | `F4`, `Alt+4` | same |
| Copy Files `files.copy` | `F5` | `Alt+5` | `Esc 5` | `F5`, `Alt+5` | same |
| Move Files `files.move` | `F6` | `Alt+6` | `Esc 6` / `F6` | `F6`, `Alt+6` | same |
| Make Directory `files.mkdir` | `F7` | `Alt+7` | `Esc 7` / `F7` | `F7`, `Alt+7` | same |
| Delete Files `files.delete` | `F8` | `Del`, `Alt+8` | `Esc 8` / `F8` | `F8`, `Del`, `Alt+8` | same |
| Tree `files.tree` | `F9` | `Alt+9` | `Esc 9` / `F9` | `F9`, `Alt+9` | same |
| Tag `files.tag` | `Space` | `Ins` | `Space` | `Space`, `Ins` | same |
| Tag All `files.tagall` | `*` | `Ctrl+A` | `*` | `*` | **added** `Ctrl+A` |
| Go to Directory `files.goto` | `Ctrl+G` | - | `Ctrl+G` | `Ctrl+G` | same |
| Read Again `files.refresh` | `Ctrl+R` | - | `Ctrl+R` | `Ctrl+R` | same |

### Desk, its lists and the viewer

"Desk lists" are the lists and comparisons the Desk opens; "Found" is the
result of Find in Files.

On the Desk a letter without Alt goes to the entry of the bottom row that is
marked with it, and `Enter` starts it: `w` Write, `c` Calc, `n` Notes, `d` Cards,
`l` Cal, `s` Show, `p` Plan, `t` Term, `f` Files, `e` Settings. These are no
commands of the key map (STR_HOME_MARKS in `src/res/desk.grc`); the programs have
the letters of the View menu. Other letters ring the bell.

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change | Programs |
| --- | --- | --- | --- | --- | --- | --- |
| Open Selection `desk.select` | `Enter` | - | `Enter` | `Enter` | same | Desk, Desk lists |
| Next Section `desk.group` | `Tab` | - | `Tab` | `Tab` | same | Desk |
| Wrap Lines `view.wrap` | `w` | - | `w` | `w` | same | Viewer |
| Hexadecimal `view.hex` | `h` | - | `h` | `h` | same | Viewer |
| Next Difference `list.next` | `n` | - | `n` | `n` | same | Desk lists |
| Previous Difference `list.prev` | `p` | - | `p` | `p` | same | Desk lists |
| Differences Only `list.only` | `d` | - | `d` | `d` | same | Desk lists |
| View Found `found.view` | `F3` | `Alt+3` | `Esc 3` | `F3`, `Alt+3` | same | Desk lists, Found |
| Open Found `found.open` | `Enter` | - | `Enter` | `Enter` | same | Found |
| Stop or Continue `found.stop` | `Space` | - | `Space` | `Space` | same | Found |

### Print preview

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change |
| --- | --- | --- | --- | --- | --- |
| Next Page `preview.next` | `n` | `Ctrl+PgDn` | `n` | `n`, `Ctrl+PgDn` | same |
| Previous Page `preview.prev` | `p` | `Ctrl+PgUp` | `p` | `p`, `Ctrl+PgUp` | same |
| First Page `preview.first` | `Home` | `<` | `<` / `Home` | `Home`, `<` | same |
| Last Page `preview.last` | `End` | `>` | `>` / `End` | `End`, `>` | same |
| Go to Page `preview.goto` | `g` | `Ctrl+G`, `F5` | `g` | `g`, `F5` | **added** `Ctrl+G` |
| Full Width `preview.wide` | `w` | - | `w` | `w` | same |

### Term

| Command | Modern default | Second key | VT100 / VT220 | Key today (becomes `classic`) | Change |
| --- | --- | --- | --- | --- | --- |
| Connect `term.connect` | `Enter` | - | `Enter` | `Enter` | same |

While Term is connected all keys go to the other side, except `F10` (`PF1`).
`Shift+PgUp` looks back. So Ctrl+W, Ctrl+S and Ctrl+Q go to the other side
too, as they must.

### Help window

These keys are in the code (`tui_help.c`).

| What | Modern | Second key | VT100 / VT220 | Today | Change |
| --- | --- | --- | --- | --- | --- |
| Next link, link before | `Tab`, `Shift+Tab` | `Right`, `Left` | `Tab`; `Left` | the same | same |
| Open the link | `Enter` | - | `Enter` | `Enter` | same |
| Back | `Bksp` | `B` | `Bksp` | `Bksp`, `B` | same |
| Contents, Index | `C`, `I` | - | `C`, `I` | `C`, `I` | same |
| Page down, page up | `PgDn`, `PgUp` | `Space`, `-` | `Space`, `-` | the same | same |
| Close | `Esc` | `L`, `Ctrl+W` | `L`, `Ctrl+W`, `Esc Esc` | `L`; `Esc` in the small form only; `Ctrl+F4` | **changed**: Esc also closes the window form |

### Menus

| What | Modern | VT100 / VT220 | Today | Change |
| --- | --- | --- | --- | --- |
| Open the menu bar | `F10`, `Alt`+letter | `PF1`, `Esc` and the letter | the same | same |
| Choose | letter, or arrows and `Enter` | the same | the same | same |
| Close one level | `Left` in a submenu | `Left` | `Left`, `Esc` | **changed**: Esc no longer does this |
| Next menu, menu before | `Right`, `Left` in the first level | the same | the same | same |
| Close the whole menu | `Esc`, `F10` | `Esc`, `PF1` | `F10`; `Esc` after each level | **changed**: one Esc |

### Dialogs

| What | Modern | VT100 / VT220 | Today | Change |
| --- | --- | --- | --- | --- |
| Next field, field before | `Tab`, `Shift+Tab` | `Tab`; before: `PF1`, then `Tab` | `Tab`, `Shift+Tab` | **added** `PF1` and `Tab` |
| Go to a field, press a button | `Alt`+letter | `PF1`, then the letter | `Alt`+letter; the letter alone outside text fields and lists | **added** `F10` (`PF1`) and the letter |
| OK | `Enter` | `Enter` | `Enter` | same |
| Cancel | `Esc` | `Esc` | `Esc` | same |
| Next page, page before | `Ctrl+PgDn`, `Ctrl+PgUp` | `PF1`, then the letter of the page | `Ctrl+PgDn`, `Ctrl+PgUp` | **added** letter |
| Help | `F1` | `PF2` | `F1` | same |
| In a date: day, month, today | arrows, `+` and `-`, `T` | the same | the same | same |

### Commands that only WordStar or 1-2-3 keys reach

These have no key in the default map today and get none. Their own maps do not
change. All are in a menu or in the palette.

| Command | Key in `wordstar` | Key in `lotus` |
| --- | --- | --- |
| Charts `calc.chart.list` | - | `F10` |
| Names `calc.names` | - | `F3` |
| 1-2-3 Menu `calc.slash` | - | `/` |
| Word Count `doc.count` | `Ctrl+K ?` | - |
| Delete Line `edit.delline` | `Ctrl+Y` | - |
| Delete to End of Line `edit.deltoend` | `Ctrl+Q y`, `Alt+Q y` | - |
| Delete to Start of Line `edit.deltostart` | `Ctrl+Q Del`, `Ctrl+Q Bksp`, `Alt+Q Del`, `Alt+Q Bksp` | - |
| Close `file.close` | `Ctrl+K d` | - |
| Export `file.export` | `Ctrl+K w` | - |
| Import `file.import` | `Ctrl+K r` | - |
| Page Setup `file.pagesetup` | `Ctrl+O y` | - |
| Footnote `insert.footnote` | `Ctrl+O n` | - |
| Play Macro `macro.play` | `Ctrl+K m` | `Alt+F3` |
| Record Macro `macro.record` | - | `Alt+F5` |

## d. Esc, menus and "new item"

**Menus.** Left closes one level; in the first level it goes to the menu
before. Esc closes the whole menu at once, from any depth. F10 does the same.

**Terminals with Alt, and DOS.** A lone Esc is never the start of something
else. It leaves the current state: it drops a selection, clears a filter,
closes help, the viewer, the preview. If there is nothing to leave, it does
nothing. Today Esc gives Alt to the next key on every terminal; this ends here.

**Terminals without Alt.** Esc is the prefix.

- There is no time limit. After Esc the last line says "Esc: now a key", until
  the next key.
- Esc, then a key is Alt and that key. Esc Esc is a lone Esc, with the meaning
  above.
- In a menu, a dialog or a running presentation Esc acts at once. Nothing there
  needs a prefix.
- No window may take the first Esc for itself. Today Calc does, if there is a
  selection, and then the next letter goes into the cell.

So a lone Esc is told from a prefix by the terminal type and by what is on the
screen, not by time. Time is used only to tell Esc from a function key, which
begins with the same byte. That wait is 60 ms today.

**The cause of UX-040.** In the VT100 map, `xcalc.grc` binds `Esc Enter` to
Array Formula. The compiler reads this as a sequence of two keys, not as
Alt+Enter. So in Calc on a VT100 Esc waits for Enter and swallows any other
key. The line must go; `Alt+Enter` in the same file is enough. The compiler
should refuse a sequence that starts with Esc.

**The setting.** "Esc key: auto, prefix, cancel". Auto is the rule above. It is
for a terminal whose type promises Alt but which does not send it. One more
risk: on a slow line Esc and its letter can arrive more than 60 ms apart, and
then Alt+F would type an F. With the kitty protocol on there is no such doubt;
without it, the wait should be 200 ms if the terminal is not local.

**New item.** `Ctrl+N` makes a new item in Notes, Cards, Cal and Plan. `Ins`,
`F7` and `Esc 7` do the same in their lists. In Show a new slide is `Ctrl+M`,
as in PowerPoint, and Ctrl+N makes a new file. In Write, Calc and on the Desk
Ctrl+N is a new file. In the four list programs New File stays in the File
menu.

## e. Letters in dialogs

The rule:

1. Every field, list, check box, radio button, button and page has a marked
   letter. No letter stands twice on one page.
2. `Alt` and the letter goes to a field or list, sets a check box or radio
   button, and presses a button.
3. The letter alone does the same while the cursor is not in a text field or
   a list. This is so today.
4. Without Alt: `PF1`, then the letter. `F10` and the letter works everywhere.
   Esc cannot be the prefix, because Esc is Cancel. F10 does nothing in a
   dialog today.
5. OK is `Enter` and Cancel is `Esc`. They need no letter. This is a
   recommendation; see h.3.

Today, counted from the resources: 100 dialogs (4 more are for tests) with 732
controls.

| Without a letter | Count |
| --- | --- |
| Lists | 38 |
| Text fields | 27 |
| Check boxes | 15 |
| Combo boxes | 3 |
| Buttons | 2 |
| Grid | 1 |
| **Together, in 55 dialogs** | **86** |
| OK and Cancel, 170 of 188, in 99 dialogs | 170 |

By file: calc 13 dialogs, cal 7, writex 7, cards 4, write 4, deskx 3, dialogs 3,
acc 2, pack 2, term 2, and one each in admin, edit, plan, rec, show, struc, sync
and xcalc. Those with most missing: DLG_CL_REPEAT 9, DLG_CL_OPTIONS 7,
DLG_WR_SECTION 7, DLG_CL_EVENT 4, DLG_WR_SETUP 4. Three use a letter twice:
DLG_CA_SORT (t), DLG_PL_PRINT (l), DLG_REC_PRINT (l). Message boxes have letters
for Yes and No.

A dialog that is only a list (New, Open Window) takes typed letters to search in
the list. The list still gets a letter, for the way back from a button.

## f. Clashes and hard cases

### 1. Keys that the terminal or the window manager keeps

GUS never sees these, and cannot know. So each has another way.

| Key | Who keeps it (K) | Recommendation |
| --- | --- | --- |
| `Ctrl+F4` | KDE: "switch to desktop 4" | Ctrl+W is the default now. Ctrl+F4 stays as second key. |
| `Alt+F4` | nearly all: close the terminal | Second key only, for DOS. Ctrl+Q is the default. GUS must save its recovery files when the terminal goes away. |
| `F11` | Konsole, GNOME Terminal: full screen | Journal keeps F11 and gets `Alt+$`. |
| `F10` | GNOME Terminal: its menu | Alt+letter opens each menu. |
| `Alt+F10` | GNOME: maximize | PF4 on a VT. Otherwise the menu. See h.9. |
| `Ctrl+Tab`, `Shift+Ctrl+Tab` | terminals with tabs | Second keys only. Ctrl+F6 is the default. |
| `Ctrl+PgUp`, `Ctrl+PgDn` | GNOME Terminal: tabs | In Calc `Alt+P`, `Alt+N`. In a dialog the letter of the page. |
| `Ctrl+F7`, `Ctrl+F8`, `Ctrl+F10` | KDE: overview of windows | The Window menu. |
| `Alt+F6` to `Alt+F9` | GNOME: some of them | `Ctrl+_` opens the accessories. |
| `Alt+1` to `Alt+9` | GNOME Terminal: tabs | Styles: `Alt+8` may be lost too, so the Format menu. In the lists the function key itself. |
| `Alt+Space`, `Alt+Enter` | desktop menu; xterm full screen | `Ctrl+Space`; the menu for Array Formula. |
| `Alt+letter` | terminals with a menu bar | F10, then the letter. |
| `Shift+Ins`, `Shift+PgUp` | xterm: paste, look back | Ctrl+V; F8 and PgUp. |

About OWN-20, Ctrl+F4: Konsole sends `ESC O 5 S`, read from its own key table,
and GUS decodes this correctly as Ctrl+F4; this was run. So the likely cause is
the window manager, KWin, which takes the key first. That is not proven. To
prove it, run `cat -v` in Konsole and press Ctrl+F4: if nothing shows, KWin has
it.

### 2. Keys with another meaning today

| Key | Today | Modern | Recommendation |
| --- | --- | --- | --- |
| `Ctrl+W` | Save, everywhere | Close Window | Close asks if there are changes, so an old habit loses nothing. The first time, the last line should say that Save is Ctrl+S. |
| `Ctrl+K` | Typewriter; clock in Plan | free in texts; clock in Plan | Keep it for Insert Link. Typewriter takes `Alt+=`. |
| `Ctrl+T` | Italic; Dial in Cards; Today in Plan | the same | Stays as second key of Italic. |
| `Ctrl+N` | New File | New item in four programs | See d. |
| `F11` | Journal; chart in Calc | Journal everywhere | A new chart is `Alt+F1`, as in Excel, or `Alt+B`. |
| `Ctrl+B` | Bold | the same | No clash. |
| `Ctrl+U` | Underline; Show All in Notes; subtask in Plan | Underline; subtask in Plan | Show All is `Ctrl+A`, as in Cards and Plan. |
| `Ctrl+G` | Reject Suggestion; Group in Plan; Go To in Cal and Files | Go To everywhere | In Plan it goes to today. Reject is `Alt+:`, Group is `Alt+U`. |
| `Ctrl+H` | Backspace | Replace | Only where it can be told apart. Else `Ctrl+\`, as in nano. |
| `F5` | Go To; duplicate in Cards and Cal | the same; Present in Show | Show follows PowerPoint; Go To is Ctrl+G there. |
| `Alt++` | Find Next in texts and Calc; Quick Task elsewhere | Quick Task everywhere | Find Next is F3 or `Alt+/`. |
| `Alt+A`, `Alt+R`, `Alt+C` | In Calc: Sum, rows, columns | File Manager, Run, Settings everywhere | Sum is `Alt+=`, as in Excel. |
| `Alt+Bksp` | Undo | Delete Word Left | Undo is Ctrl+Z everywhere. Shells use it this way too. |
| `Ctrl+L` | Redraw | the same | Not Align Left as in Word. A serial terminal needs a redraw. |
| `Ctrl+S`, `Ctrl+Q` | never used | Save, Exit | See b. |

### 3. Alt letters that hide a menu today

`Alt+L` (Bullets) hides Tools in Write and Show. `Alt+N` (Numbers) hides Note in
Notes. `Alt+S` (Present) hides Slides in Show. `Esc H` (New Chart) hides Help in
Calc on a VT100. All four move in the table. The compiler checks only keys that
work everywhere, which is why nobody saw it; it must check the keys of each
program.

### 4. Styles on Alt+1 to Alt+6

On a VT100 `Esc 5` is F5 in every list and in Calc, but Title in a text. The
styles of Word are Alt+Ctrl+1, which no terminal sends. Recommendation: keep the
styles. In a text F2, F3, F4 and F5 all have another key for what they do.

### 5. Keys that go away

- Emacs: Ctrl+G for "reject", Alt+B for Delete Word Left. Alt+D, Ctrl+D and
  Ctrl+T stay, because nothing needs their place.
- CUA of 1987: Alt+Bksp for Undo.
- `Esc -` for Close and `Esc =` for Zoom on a VT100.
- WordStar and 1-2-3 keys are only in their own maps, and stay there.

### 6. Commands that lose a key

- Zoom on a VT100: `Esc =` is now Typewriter and Sum. Use `Esc W`, then Z. The
  key `Ctrl+F10` stays elsewhere.
- Title in Show: `Alt+5` is now Present there, because it is F5. A slide has its
  title from the outline; the style is still in the list of styles, `Alt+8`.
- New File in Notes, Cards, Cal and Plan: use the File menu.

### 7. Ctrl+H and the erase character

Byte 8 could be read as Ctrl+H if the terminal says that its erase key is byte
127. Rejected: Konsole and xterm send byte 8 for Ctrl+Backspace, and a user who
deletes a word would get the Replace dialog.

## g. What changes in code and tests

### Code

| File | Change |
| --- | --- |
| `src/res/core.grc`, `edit.grc`, `write.grc`, `notes.grc`, `show.grc`, `calc.grc`, `xcalc.grc`, `cards.grc`, `cal.grc`, `plan.grc`, `desk*.grc` and the others with a `keymap` | New maps `modern` and `modernvt`; rename `cua` and `vt100` |
| all `.grc` with a `dialog` | 86 letters, 3 double letters |
| `cal.grc`, `deskx.grc`, `man.grc`, `core.grc` | Texts that name a key (`F4`, `F3`, `Q`, flow control) must take it from the map |
| `tools/grc.py` | Ctrl+H, I, M and Space allowed if there is a second key; a context with a parent; checks for menu letters per program, letters in dialogs, hidden common keys, a sequence that starts with Esc |
| `src/tui/tui_keys.c` | Look in the parent context; which keys this terminal can type |
| `src/tui/tui_loop.c` | Esc as prefix only without Alt; choice of the map |
| `src/tui/tui_menu.c`, `tui_dlg.c`, `tui_help.c` | Esc closes the menu; F10 and a letter; Esc closes help |
| `src/tui/scr_key.c` | Let bytes 0, 17 and 19 through where allowed; read `CSI 27;m;n~` and `CSI n;m u`; Linux Shift+Tab; VT220 F11 as Esc |
| `src/tui/scr_tty.c` | Ask for the long key codes, and take it back at the end, at suspend and after a crash |
| `src/tui/scr_pc.c` | Ctrl+I, H, M and Space by scan code |
| `src/os/os_unix.c`, `gusos.h` | `os_tty_open` is told whether flow control is wanted; it is always on today |
| `src/app/appmain.c`, `src/app/appkeys.c`, `src/desk/dkset.c` | Names of maps, old names, new settings |
| `src/calc/cawin.c` | Do not take the first Esc without Alt |
| `ntwin.c`, Show's window | Contexts `KC_NOTE` and `KC_SHOW`, with the parent `KC_EDIT` |
| `show.here` | One new command: Present from Here |
| `docs/spec.md` rule 10, `docs/formats/grc.md`, help files | Rule 10 says that Ctrl+S and Ctrl+Q are never bound and that a VT100 can send every key. It needs a decision record. |

Why contexts with a parent: all texts share one context today. So a key of Show
or Notes takes the key away from Write, where it does nothing. Ctrl+N in a note
and F5 in Show need their own context, and copying 100 bindings is the other
way.

### DOS memory

Estimate, not measured. 4,430 bytes are free in the resident part.

| Part | Resident bytes |
| --- | --- |
| Two more maps (14 each) | 28 |
| One new command | 4 |
| Table of parents, and the look-up | 55 to 65 |
| Which keys can be typed | 60 to 100 |
| Rule for Esc in the main loop | 40 to 60 |
| Ctrl+I, H, M and Space in `scr_pc.c` | 40 to 60 |
| **Together** | **about 230 to 320** |

The maps themselves are in the overlay: 17,220 bytes today, about 24 KB with two
more. One object may have 32 KB. Most of this can be saved: DOS needs neither of
the VT twins as such, nor the test map `testseq`. `wordstar` and `lotus` build on
`classicvt`, so for DOS the compiler would fold it into them.

### Scripts and tests

Gate scripts in `tests/gate` that type a key that changes, 9 of them:
`g2days.py` (most), `g2power.py`, `g2users.py`, `g2viga.py`, `g2vigb.py`,
`g2vigc.py`, `g2vigd.py`, `g2vige.py`, `g2week.py`. Two more send the bytes
themselves or hold the table of keys: `g1.py`, `g2rig.py`. That makes 11.
The smoke script, `tools/rig/smoke.py`, also changes (Save is byte 0x17 in it,
and the key for a chart). There is no directory `tests/smoke`.

The quickest safe way: let the scripts ask for a command ("save") and keep one
table in `g2rig.py` of what to type on each terminal. On a VT100 Save is then
`ESC -`.

Warning: an old script still runs if it types Ctrl+W to save, but it closes the
window instead. Search for both forms, `Ctrl+W` and `\x17`.

Unit tests that name keys: about 24 files in `tests/unit`, above all
`t_tui_keys.c`, `t_ed_ws.c`, `t_cal.c`, `t_tui_menu.c`, `t_tui_dlg.c` and
`t_tui_help.c`, and for the decoder `t_scr_key.c`. At least 5 golden screens show
a key that changes; the menus of the others should be drawn again and compared.

New tests: for each terminal kind, every key that a menu shows is sent through
the decoder and must reach its command. This is the test that would have found
UX-040.

## h. Open points for the owner

1. **Names** `modern` and `classic`. Recommendation: these.
2. **Styles on `Esc 1` to `Esc 6` in a text**, although Esc and a digit is a
   function key elsewhere. Recommendation: keep the styles.
3. **OK and Cancel without a letter.** You said "every button".
   Recommendation: leave these two out; Enter and Esc are their keys, and O and
   C are needed for fields. Otherwise 170 more letters.
4. **Second key of Save: `Esc -`.** Recommendation: yes. It is the old Close, so
   a mistake does no harm. `Shift+F12` is also there on a PC.
5. **Zoom without a key on a VT100.** Recommendation: accept; the menu has it.
6. **Ctrl+L stays Redraw**, and is not Align Left. Recommendation: yes.
7. **Ctrl+A is Show All in the lists** of Notes, Cards and Plan, but Select All
   in texts, and Tag All in Files. Recommendation: yes; these lists have no
   selection of many.
8. **Ctrl+N makes a new item, not a new file, in the four list programs.**
   Recommendation: yes.
9. **The palette has only Alt+F10 on a PC**, which GNOME keeps (K).
   Recommendation: leave it for now; a second key would be a new wish.
10. **Two settings more**: "Flow control" and "Esc key", both with auto.
    Recommendation: yes, they are for terminals that say the wrong type.
11. **Spec rule 10** must change by a decision record. Recommendation: "No
    feature needs a key a VT100 cannot send. A modern key that it cannot send
    has a second key, or the menu."
12. **DOS without the VT twins and the test map.** Recommendation: yes, it saves
    most of the new disk space.

## Owner's answers (2027-01-01)

The owner answered the points put to him; the others stand as recommended unless he says otherwise.

- **Point 3, OK and Cancel.** No marked letter is required on them. Where the terminal has Alt and no field of the dialog needs the letter, Alt+O is OK and Alt+C is Cancel, in every dialog alike. `grc` keeps O and C free for this in a dialog where it can, and says where it cannot.
- **Point 4, the second key of Save** is `Esc -`, unless a more usual key is found while building.
- **Point 8, Ctrl+N makes a new item** in Notes, Cards, Cal and Plan. It must be the same in all four, with Ins as well.
- **Point 11, rule 10 of the specification** is changed by a decision record, as recommended.

# Clips (`.gcb`, version 1)

What a user cut or copied (DK-8), one file a clip, in `<config>/clip/`: on
Unix `~/.gus/clip/00000042.gcb`, on DOS `GUSCFG/CLIP`. Only the user can read
them (mode 600). The interface is `src/app/appclip.h`.

The name is a number of eight digits. A new clip gets the largest number there
is plus one. It is written as `NNNNNNNN.tmp`, created exclusively, so that two
sessions never take the same number, and renamed when it is complete. A `.tmp`
older than a day was left by a crash and is removed.

At most nine files are kept: a session that adds one removes the oldest it
knows. Order is by the time in the header, then by number. A clip taken from
the history becomes the newest: its file gets a new number and time.

Integers are big-endian. The header has 118 bytes:

| At | Bytes | |
|---|---|---|
| 0 | 4 | `GUSC`; the first byte is 0 while the file is being written |
| 4 | 1 | version, 1 |
| 5 | 1 | forms: 1 text, 2 rich text, 4 cells, 8 records |
| 6 | 2 | length of the header, 118 |
| 8 | 4 | time of the clip, seconds since 1970, UTC |
| 12 | 4 x 8 | for each form: where it begins behind the header, its length |
| 44 | 8 | the module it is from, filled up with zeros |
| 52 | 60 | the beginning of its text in one line, for lists |
| 112 | 4 | bytes behind the header |
| 116 | 2 | CRC-16 of the 116 bytes before |

A file that is shorter than its header says, or whose CRC is wrong, is ignored.
Bytes that belong to no form are ignored too.

The forms: text has lines ended by LF; rich text is a `.gw` file (gw.md);
records are vCard or iCalendar; cells are lines of fields parted by tabs:

```
cells	1	2	3	B7
0	0	t	Bolt		
0	1	n	1.5		0.00\tbold
1	2	n	3	=C7*2	
```

The first line has the version, the number of rows and columns and the address
the first cell had. The others have row and column from 0, the kind of the
value (`n` number, `t` text, `b` truth value, `e` error, `-` none), the value,
the formula as it was typed, and the format: the format code of a `%look` line
(gc.md) and, after the two characters `\t`, its style words. In a field `\t`,
`\n` and `\\` stand for a tab, a line end and a backslash.

Large clips, and older ones when memory is short, are in their file only. On
Unix every clip is written some moments after it was made, when the user pauses,
so that his other sessions can paste it; they look at the time of the directory
before each paste. On DOS clips are written when memory is short and at the end
of the session.

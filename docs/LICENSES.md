# Licences

GUS is free software under the GNU General Public License, version 3. The
text is in the file `COPYING`.

Version 3 only (`GPL-3.0-only`), by the owner's decision of 2026-12-30: not
"or any later version".

What follows lists the parts of the release that come from others, what their
own files say, and where that leaves a question. It is not legal advice.

## What is in which archive

| Part | dos | cmmc68-netbsd | host | src |
|---|---|---|---|---|
| GUS itself | yes | yes | yes | yes |
| The word list, as `english.gsd` | yes | yes | yes | as `src/res/dict/` |
| Templates of Write | yes | yes | yes | as `src/res/tmpl/` |
| Thesaurus and phrases of the style checker | - | yes | yes | as `src/res/thes/` |
| Widths of the printer fonts, in the program | yes | yes | yes | as `src/print/pr_metrics.c` |
| Kerning pairs, in the program | yes | yes | yes | as `src/print/pr_kerns.h` |
| Hyphenation patterns, in the program | yes | yes | yes | as `src/res/hyph/` and `src/print/pr_hytab.c` |
| Open Watcom's runtime library; its overlay manager in GUS.EXE only | in GUS.EXE and INSTALL.EXE | - | - | - |
| NetBSD's C library and start-up code | - | in `bin/gus` | - | - |
| libgcc of GCC | - | in `bin/gus` | perhaps a few routines | - |
| The programming interface of the FPU library (`fp882`) | - | in `bin/gus` | - | - |

The program for the host uses the C library of the system it runs on; that is
not in the archive. Where the notices are: in the DOS archive `COPYING.TXT`,
`WATCOM.TXT` and `SCOWL.TXT`; in the Unix archives `COPYING` and
`share/doc/gus/licenses/`.

## The parts

**Word list.** `english.gsd` is made from the word list en_US-large of SCOWL
(with its hunspell affix file). `src/res/dict/COPYRIGHT` has the notices: permission
to use, copy, change, distribute and sell if the notices go along, and a BSD
licence for the affix file. They have to go with every copy of the
dictionary, and do. They ask for nothing that version 3 of the GPL does not
allow to be asked. `src/res/dict/README` tells where `common.txt` comes from.

**Thesaurus, phrases, templates.** `src/res/thes/english.txt`, `src/res/thes/english.phr` and the files in
`src/res/tmpl/` were written for GUS and are under its licence, GPL-3.0-only. Nothing in them was
taken from another thesaurus or from GNU diction.

**Font widths.** `src/print/pr_metrics.c` holds numbers taken by `tools/afm2c.py`
from the metrics of the URW base-35 fonts: ASCII, Latin-1 and the further
characters of Windows code page 1252, without the names of the glyphs. For all
characters that GUS uses they are the same numbers as in Adobe's metrics of the PDF core fonts, whose
permission is below (`tools/kern2c.py --check` compares them), so the
question under which licence the URW copy was given out need not be settled. The
fonts themselves are not in GUS.

**Kerning pairs.** `src/print/pr_kerns.h` is made by `tools/kern2c.py` from the
AFM files of the PDF core fonts (Times and Helvetica): Copyright (c) 1985, 1987,
1989, 1990, 1991, 1992, 1993, 1997 Adobe Systems Incorporated. All Rights
Reserved. It has been modified: only the pairs of ASCII characters, packed. The
AFM files came from the package python-matplotlib 3.11.2 and are not in GUS.
Their permission:

> This file and the 14 PostScript(R) AFM files it accompanies may be used, copied,
> and distributed for any purpose and without charge, with or without modification,
> provided that all copyright notices are retained; that the AFM files are not
> distributed without this file; that all modifications to this file or any of
> the AFM files are prominently noted in the modified file(s); and that this
> paragraph is not modified. Adobe Systems has no responsibility or obligation
> to support the use of the AFM files.

**Hyphenation.** `src/print/pr_hytab.c` is made by `tools/mkhyph.py` from the two
files in `src/res/hyph/`, taken unchanged from GNU roff 1.24.2. The patterns for
American English (hyph-utf8, version 2005-05-30): Copyright (C) 1990, 2004, 2005
Gerard D.C. Kuiken. "Copying and distribution of this file, with or without
modification, are permitted in any medium without royalty provided the
copyright notice and this notice are preserved." The words of the exception log of
TUGboat: "Copyright 2008 TeX Users Group. You may freely use, modify and/or
distribute this file."

**NetBSD.** The program for the CMMC-68 is linked statically. `make dist` reads
from the linker's map which parts of the C library are in it, and collects
the notices of their sources into `licenses/netbsd.txt`. Nearly all are BSD
licences of two or three clauses, the compiler's helper routines are under the
MIT and University of Illinois licences, and the time zone code is in the
public domain. These ask that the notice goes along with the binary, which it does.

*Question:* some of the sources still have the older BSD licence, whose third
clause wants all advertising that mentions features of the software to name
the NetBSD Project: the start-up code (`crt0.S`, `crt0-common.c`,
`sysident.S`) and `getprogname.c`. The Free Software Foundation regards that
clause as incompatible with the GPL. The GPL has an exception for "System
Libraries" (section 1), but how far it covers a library that is shipped inside
of the program is for the owner to have checked. Linking dynamically, where
the port allows it, would avoid the question.

**libgcc.** Version 3 or later of the GPL with the GCC Runtime Library
Exception, version 3.1, as the sources of the routines say.

**fp882.** Headers from the repository of the NetBSD port, used by the code for
the FPU card. They carry no notice and no licence. They are thought to be the
owner's own work; he should state a licence there. *Not determined.*

**Open Watcom.** GUS.EXE contains the C runtime library, the mathematics
emulation it brings and the overlay manager of Open Watcom, under the Sybase Open Watcom Public
License, version 1.0 (`WATCOM.TXT`). What it says that matters here:

- Section 2.2(c): whoever deploys changed versions of the covered code must make
  the source of the changes public. GUS changes nothing in it. The build
  links GUS.EXE with a changed copy of the linker (six bytes: `tools/wlinkfix.py`, which
  is public with this repository and says what they do). The copy is made on the
  builder's machine and is in no archive; what the linker puts into GUS.EXE is unchanged.
- Section 2.2(d): who gives out covered code only as object code must put a
  prominent notice, in the code and in the documentation, that says that and
  where its source is to be had.
- Section 2.2(e): object code may be given out under another licence if that
  does not take away from the rights in this one.
- Section 4: covered code may be part of a larger work under other terms, if the
  requirements of the licence are met for the covered code.
- Section 12.1(c): the rights end for whoever starts a patent suit.
- Sections 13.6 and 13.7: courts and law of California.

*Source (section 2.2(d)).* The copy of Open Watcom in `.tools/` came from the
official releases of the Open Watcom v2 project on GitHub
(`github.com/open-watcom/open-watcom-v2`, Releases), by the owner's
statement of 2026-12-30; its source is to be had there. GUS.EXE contains
those parts unchanged and as object code only. This notice goes into the
DOS archive's third-party notices.

*Owner's position (2026-12-30):* the runtime library that comes with the
compiler does not affect GUS's licence, which is GPL-3.0-only; the release
ships GUS's own work, not Open Watcom or the test emulators. The question of
whether the clauses above sit with GPL 3's sections 5, 7 and 10 (the "System
Libraries" of section 1 may cover a compiler's runtime; an additional
permission under section 7 would settle it either way) is recorded here as
considered and not pursued.

## Not in any archive

Open Watcom (compiler, linker, also the changed copy of the linker) is a tool for building; only
the parts of its runtime library named above go out, inside GUS.EXE and INSTALL.EXE. emu2 (its
`LICENSE` is version 2 of the GPL), the CMMC-68 emulator, Ghostscript, qpdf and
poppler are used for tests only. The tests, tools and pictures in the archive of the
sources are GUS's own.

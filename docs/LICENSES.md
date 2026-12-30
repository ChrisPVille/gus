# Licences

GUS is free software under the GNU General Public License, version 3. The
text is in the file `COPYING`.

**Open, for the owner:** version 3 only (`GPL-3.0-only`, which this file and
the packages assume) or "version 3 or any later version"?

What follows lists the parts of the release that come from others, what their
own files say, and where that leaves a question. It is not legal advice.

## What is in which archive

| Part | dos | cmmc68-netbsd | host | src |
|---|---|---|---|---|
| GUS itself | yes | yes | yes | yes |
| The word list, as `english.gsd` | yes | yes | yes | as `res/dict/` |
| Widths of the printer fonts, in the program | yes | yes | yes | as `src/print/pr_metrics.c` |
| Open Watcom's runtime library and overlay manager | in GUS.EXE | - | - | - |
| NetBSD's C library and start-up code | - | in `bin/gus` | - | - |
| libgcc of GCC | - | in `bin/gus` | perhaps a few routines | - |
| The programming interface of the FPU library (`fp882`) | - | in `bin/gus` | - | - |

The program for the host uses the C library of the system it runs on; that is
not in the archive. Where the notices are: in the DOS archive `COPYING.TXT`,
`WATCOM.TXT` and `SCOWL.TXT`; in the Unix archives `COPYING` and
`share/doc/gus/licenses/`.

## The parts

**Word list.** `english.gsd` is made from the word list en_US-large of SCOWL
(with its hunspell affix file). `res/dict/COPYRIGHT` has the notices: permission
to use, copy, change, distribute and sell if the notices go along, and a BSD
licence for the affix file. They have to go with every copy of the
dictionary, and do. They ask for nothing that version 3 of the GPL does not
allow to be asked. `res/dict/README` tells where `common.txt` comes from.

**Font widths.** `src/print/pr_metrics.c` holds numbers taken by `tools/afm2c.py`
from the metrics of the URW base-35 fonts. The metrics name (URW)++ as holder
of the copyright; under which licence the copy used was given out is not
recorded in this tree: *not determined*. The fonts themselves are not in GUS.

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
  the source of the changes public. GUS changes nothing in it.
- Section 2.2(d): who gives out covered code only as object code must put a
  prominent notice, in the code and in the documentation, that says that and
  where its source is to be had.
- Section 2.2(e): object code may be given out under another licence if that
  does not take away from the rights in this one.
- Section 4: covered code may be part of a larger work under other terms, if the
  requirements of the licence are met for the covered code.
- Section 12.1(c): the rights end for whoever starts a patent suit.
- Sections 13.6 and 13.7: courts and law of California.

*Questions for the owner:* (1) GPL 3 wants the whole program under its terms
and allows no further restrictions (sections 5, 7 and 10). Do the clauses
above count as such, for a library that comes with the compiler? The "System
Libraries" of section 1 may cover it; this file does not decide that. An
additional permission for linking with Open Watcom's runtime library, given
by the holder of GUS's copyright, is one way out (section 7). (2) The notice of 2.2(d) needs the place
where the source can be had. This tree does not record where the copy of Open
Watcom in `.tools/` came from: *not determined*. The place has to be added here
before a DOS archive is given out.

## Not in any archive

emu2 (its `LICENSE` is version 2 of the GPL), the CMMC-68 emulator, Ghostscript, qpdf and
poppler are used for tests only.

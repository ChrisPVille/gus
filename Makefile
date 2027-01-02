# GUS build: one source tree, three targets.
#
#   make host        libraries, tools and the gus program for the build host
#   make test        unit tests on the host (ASan + UBSan), and test-link
#   make test-link   the workgroup server gusd and its clients; also test-link-cmmc
#   make smoke-link  two sessions of GUS and gusd; also smoke-link-cmmc
#   make cmmc        static NetBSD/cmmc68 build (m68010)
#   make test-cmmc   unit tests inside NetBSD on the CMMC-68 emulator
#   make test-cmmc-nofpu  those that calculate, on one without the FPU card
#   make dos         16-bit DOS build (Open Watcom, large model, 8086)
#   make test-dos    unit tests under the DOS emulator
#   make check       all of the above
#   make fuzz        random sessions of several people on one document: FUZZ=30m
#                    for half an hour, SEED=, TYPES=, LONG=1 for a night
#   make xf-hand, xf-record  recorded sessions for the conformance suite t_xfconf
#   make smoke       runs the real program on a terminal and uses it; also
#                    smoke-cmmc and smoke-dos, which also runs
#   make room-dos    the memory budget of GUS-Lite
#   make gate-g1     the checks of gate G1 on all targets
#   make gate-g2     the checks of gate G2: a week of work on all targets
#   make sizes       text/data sizes per library for cmmc and dos
#
# Everything a build or a test writes goes into $(B), release files into
# $(DIST)/<version> (docs/BUILD.md, "Where things go").
#
# Sources: every src/<dir>/*.c belongs to the library, except src/main (the
# programs); src/res has the resources. Files named *_unix.c build for host and cmmc only, *_dos.c for
# DOS only. Every tests/unit/t_*.c is one test program.

TOP := $(abspath .)
B := build
DIST ?= dist

# ---- tool locations (override in the environment or local.mk) ----
-include local.mk
NBTOOLS ?= $(abspath ../cmmc-68-netbsd/tools/bin)
NBDEST ?= $(abspath ../cmmc-68-netbsd/obj/destdir.cmmc68)
NBIMAGE ?= $(abspath ../cmmc-68-netbsd/obj/image/cmmc68-mram.bin)
SIM ?= $(abspath ../cmmc-68/emu/cmmc-68/build/sim)
WATCOM ?= $(TOP)/.tools/ow
EMU2 ?= $(TOP)/.tools/emu2/emu2
# The MC68881/68882 library of the NetBSD port: src/os/os_fpu_m68k.S uses its
# register definitions and macros.
FP882 ?= $(abspath ../cmmc-68-netbsd/src/sys/arch/cmmc68/fp882)
export WATCOM
export SIM NBIMAGE NBTOOLS
# Python would keep compiled modules beside the sources.
export PYTHONDONTWRITEBYTECODE := 1
# Compilers, Ghostscript and the gates have their temporary files here, too.
$(shell mkdir -p $(B)/tmp)
export TMPDIR := $(abspath $(B))/tmp

LIBDIRS := $(filter-out src/main src/gusd src/include src/res,$(wildcard src/*))
INCS := -Isrc/include $(addprefix -I,$(LIBDIRS)) -Itests/unit -I$(B)/gen
ALLSRC := $(wildcard $(addsuffix /*.c,$(LIBDIRS)))
GENSRC :=
-include tools/mk/gen.mk
-include tools/mk/dict.mk
SRC_COMMON := $(filter-out %_unix.c %_dos.c,$(ALLSRC))
SRC_UNIX := $(SRC_COMMON) $(filter %_unix.c,$(ALLSRC))
include tools/mk/full.mk
SRC_DOS := $(filter-out $(FULLSRC),$(SRC_COMMON) $(filter %_dos.c,$(ALLSRC)))
MAINSRC := $(wildcard src/main/*.c)
TESTSRC := $(wildcard tests/unit/t_*.c)
TESTS := $(patsubst tests/unit/%.c,%,$(TESTSRC))
# The tests of the kit have resources of their own (tools/mk/gen.mk): their objects
# come before the library.
KITTESTS := $(filter t_tui_%,$(TESTS))
HDRS := $(wildcard src/*/*.h) $(wildcard tests/unit/*.h) $(GENHDR) $(B)/kit/gusres.h

.PHONY: all host test cmmc test-cmmc test-cmmc-nofpu dos test-dos check sizes clean
all: host
check: test test-dos test-cmmc test-cmmc-nofpu

# ------------------------------------------------------------------ host
HCC ?= gcc
HWARN := -Wall -Wextra -Wshadow -Wstrict-prototypes -Wmissing-prototypes \
	-Wdeclaration-after-statement -Wpointer-arith -Wcast-qual \
	-Wno-unused-parameter -Werror
HSAN ?= -fsanitize=address,undefined -fno-sanitize-recover=undefined
HCFLAGS := -g -O1 $(HSAN) $(HWARN) $(INCS) -DGUS_UNIX=1 -DGUS_HOST=1
HSTD := -std=c89 -pedantic
HOBJ := $(patsubst %.c,$(B)/host/obj/%.o,$(SRC_UNIX) $(GENSRC))

$(B)/host/obj/%_unix.o: %_unix.c $(HDRS)
	@mkdir -p $(dir $@)
	$(HCC) -std=gnu99 $(HCFLAGS) -D_DEFAULT_SOURCE -c -o $@ $<
$(B)/host/obj/%.o: %.c $(HDRS)
	@mkdir -p $(dir $@)
	$(HCC) $(HSTD) $(HCFLAGS) -c -o $@ $<
$(B)/host/libgus.a: $(HOBJ)
	@mkdir -p $(dir $@); rm -f $@
	ar rcs $@ $(HOBJ)
KITH := $(patsubst %.c,$(B)/host/obj/%.o,$(KITSRC))
$(KITTESTS:%=$(B)/host/tests/%): $(B)/host/tests/%: tests/unit/%.c $(KITH) $(B)/host/libgus.a
	@mkdir -p $(dir $@)
	$(HCC) $(HSTD) -I$(B)/kit $(HCFLAGS) -Wno-missing-prototypes -o $@ $< $(KITH) $(B)/host/libgus.a
$(B)/host/tests/%: tests/unit/%.c $(B)/host/libgus.a
	@mkdir -p $(dir $@)
	$(HCC) $(HSTD) $(HCFLAGS) -Wno-missing-prototypes -o $@ $< $(B)/host/libgus.a
$(B)/host/bin/gus: $(MAINSRC) $(B)/host/libgus.a
	@mkdir -p $(dir $@)
	$(HCC) $(HSTD) $(HCFLAGS) -o $@ $(MAINSRC) $(B)/host/libgus.a
# What everybody runs: keeps the program out of the real home directory.
$(B)/host/gus: tools/rig/gus.sh $(B)/host/bin/gus
	@rm -f $@; cp $< $@; chmod +x $@

# The workgroup server (docs/phase3/server.md): a program of its own, not for DOS.
GUSDSRC := $(wildcard src/gusd/*.c)
$(B)/host/gusd: $(GUSDSRC) $(HDRS) $(B)/host/libgus.a
	@mkdir -p $(dir $@)
	$(HCC) $(HSTD) $(HCFLAGS) -Isrc/gusd -o $@ $(GUSDSRC) $(B)/host/libgus.a

HOSTBINS := $(if $(MAINSRC),$(B)/host/gus) $(B)/host/gusd
host: $(B)/host/libgus.a $(HOSTBINS)
test: $(addprefix $(B)/host/tests/,$(TESTS)) $(HOSTBINS) $(B)/host/linkbot
	@tools/rig/hostrun.sh $(B)/host $(TESTS)
	@python3 tests/link/link.py host $(B)

# ------------------------------------------------------------------ cmmc
MCC := $(NBTOOLS)/m68010--netbsdelf-gcc
MAR := $(NBTOOLS)/m68010--netbsdelf-ar
MSIZE := $(NBTOOLS)/m68010--netbsdelf-size
MCFLAGS := --sysroot=$(NBDEST) -m68010 -Os -fno-pic -ffunction-sections \
	-fdata-sections -Wall -Wextra -Wno-unused-parameter $(INCS) -DGUS_UNIX=1
MLDFLAGS := -static -Wl,--gc-sections
MOBJ := $(patsubst %.c,$(B)/cmmc/obj/%.o,$(SRC_UNIX) $(GENSRC)) \
	$(B)/cmmc/obj/src/os/os_fpu_m68k.o
FP882_H := $(FP882)/fp882asm.h $(FP882)/fp882reg.h

# What start-up needs lies together in the program (tools/mk/cmmc.hot).
MORDER := $(B)/cmmc/order.ld
$(MORDER): tools/mk/cmmc.hot tools/mk/order.py
	@mkdir -p $(dir $@)
	@python3 tools/mk/order.py $< > $@

$(FP882_H):
	@echo "$@ is missing: set FP882 to the fp882 directory of" \
	    "cmmc-68-netbsd (src/sys/arch/cmmc68/fp882)" >&2; exit 1
$(B)/cmmc/obj/src/os/os_fpu_m68k.o: src/os/os_fpu_m68k.S $(FP882_H)
	@mkdir -p $(dir $@)
	$(MCC) -m68010 -I$(FP882) -c -o $@ $<
$(B)/cmmc/obj/src/os/os_fpu_unix.o: MCFLAGS += -I$(FP882)
$(B)/cmmc/obj/src/os/os_fpu_unix.o: $(FP882_H)
$(B)/cmmc/obj/%_unix.o: %_unix.c $(HDRS)
	@mkdir -p $(dir $@)
	$(MCC) -std=gnu99 $(MCFLAGS) -c -o $@ $<
$(B)/cmmc/obj/%.o: %.c $(HDRS)
	@mkdir -p $(dir $@)
	$(MCC) -std=c89 $(MCFLAGS) -c -o $@ $<
$(B)/cmmc/libgus.a: $(MOBJ)
	@mkdir -p $(dir $@); rm -f $@
	$(MAR) rcs $@ $(MOBJ)
KITM := $(patsubst %.c,$(B)/cmmc/obj/%.o,$(KITSRC))
$(KITTESTS:%=$(B)/cmmc/tests/%): $(B)/cmmc/tests/%: tests/unit/%.c $(KITM) $(B)/cmmc/libgus.a
	@mkdir -p $(dir $@)
	$(MCC) -std=c89 -I$(B)/kit $(MCFLAGS) $(MLDFLAGS) -o $@ $< $(KITM) $(B)/cmmc/libgus.a
$(B)/cmmc/tests/%: tests/unit/%.c $(B)/cmmc/libgus.a
	@mkdir -p $(dir $@)
	$(MCC) -std=c89 $(MCFLAGS) $(MLDFLAGS) -o $@ $< $(B)/cmmc/libgus.a
# This test has code for DOS in it.
$(B)/host/tests/t_lfn $(B)/cmmc/tests/t_lfn: src/os/os_lfn_dos.c
# The recorded sessions as tables (docs/phase3/transform.md, 7), for t_xfconf.
XFSESS := $(sort $(wildcard tests/data/xf/*.gxs))
$(B)/gen/xfsess.h: tools/xfsess.py $(XFSESS) tests/data/xf
	@mkdir -p $(dir $@)
	@python3 tools/xfsess.py table -o $@ $(XFSESS)
$(B)/host/tests/t_xfconf $(B)/cmmc/tests/t_xfconf $(B)/dos/tests/t_xfconf.exe: \
	$(B)/gen/xfsess.h tests/unit/t_xfses.h tests/unit/t_xf.h
# Benchmarks: make build/cmmc/bench/b_x, run with tools/rig/simrun.py.
$(B)/cmmc/bench/%: tests/bench/%.c $(B)/cmmc/libgus.a
	@mkdir -p $(dir $@)
	$(MCC) -std=c89 $(MCFLAGS) $(MLDFLAGS) -o $@ $< $(B)/cmmc/libgus.a
$(B)/cmmc/gus: $(MAINSRC) $(B)/cmmc/libgus.a $(MORDER)
	$(MCC) -std=c89 $(MCFLAGS) $(MLDFLAGS) -Wl,--section-ordering-file=$(MORDER) -o $@ $(MAINSRC) $(B)/cmmc/libgus.a

$(B)/cmmc/gusd: $(GUSDSRC) $(HDRS) $(B)/cmmc/libgus.a
	$(MCC) -std=c89 $(MCFLAGS) -Isrc/gusd $(MLDFLAGS) -o $@ $(GUSDSRC) $(B)/cmmc/libgus.a

CMMCBINS := $(if $(MAINSRC),$(B)/cmmc/gus) $(B)/cmmc/gusd
cmmc: $(B)/cmmc/libgus.a $(CMMCBINS)
test-cmmc: $(addprefix $(B)/cmmc/tests/,$(TESTS)) $(CMMCBINS)
	@tools/rig/cmmcrun.sh $(B)/cmmc $(TESTS)
# The FPU card is an option: what calculates has to work without it, too.
TESTS_FPU := $(filter t_fpu t_form% t_app t_chart%,$(TESTS))
test-cmmc-nofpu: $(addprefix $(B)/cmmc/tests/,$(TESTS_FPU))
	@CMMC_FPU=none tools/rig/cmmcrun.sh $(B)/cmmc $(TESTS_FPU)

# ------------------------------------------------------------------- dos
WBIN := $(WATCOM)/binl64
WCC := $(WBIN)/wcc
WENV := WATCOM=$(WATCOM) INCLUDE=$(WATCOM)/h PATH=$(WBIN):$$PATH
# GUS.EXE needs a linker without a needless limit: a corrected copy of the
# official one, which stays as it is (DR-20, docs/BUILD.md).
WLINKFIX := $(TOP)/.tools/ow-gus/wlink
WLINK ?= $(WLINKFIX)
$(WLINKFIX): $(WBIN)/wlink tools/wlinkfix.py
	@python3 tools/wlinkfix.py $< $@
# -ml large model, -0 8086 only, -os size, -zc constants in code segment,
# -zt64 data items over 64 bytes into far segments, -fpi emulated/8087 maths
WCFLAGS := -q -ml -0 -os -zc -zt64 -bt=dos -wx -we -wcd=303 -fpi \
	$(subst -I,-i=,$(INCS)) -dGUS_DOS=1
# As much as GUS.EXE has (tools/mk/dos.lnk); here the compiler checks it.
WSTACK ?= 6144
# What the compiler makes: the object, and beside it a file with its messages
# if there are any. Without -fr that one goes into the current directory.
WOUT = -fo=$1.obj -fr=$1.err
DOBJ = $(patsubst %.c,$(B)/dos/obj/%.obj,$(SRC_DOS) $(GENSRC_DOS))

# The driver for the 8087 has the chip's own instructions: it is asked for only
# if there is one. Its test compiles it for Open Watcom's emulator (-fpi).
$(B)/dos/obj/src/os/os_fpu_dos.obj: WCFLAGS += -fpi87
$(B)/dos/gobj/src/os/os_fpu_dos.obj: GFLAGS += -fpi87
$(B)/dos/obj/%.obj: %.c $(HDRS)
	@mkdir -p $(dir $@)
	@$(WENV) $(WCC) $(WCFLAGS) $(call WOUT,$(basename $@)) $<
$(B)/dos/gus.lib: $(DOBJ)
	@mkdir -p $(dir $@); rm -f $@ $(B)/dos/gus.lbc
	@for o in $(DOBJ); do echo "+$$o"; done > $(B)/dos/gus.lbc
	@$(WENV) wlib -q -n -b $@ @$(B)/dos/gus.lbc
KITD := $(patsubst %.c,$(B)/dos/obj/%.obj,$(KITSRC))
$(KITTESTS:%=$(B)/dos/tests/%.exe): $(B)/dos/tests/%.exe: tests/unit/%.c $(KITD) $(B)/dos/gus.lib
	@mkdir -p $(dir $@) $(B)/dos/obj/tests
	@$(WENV) $(WCC) -i=$(B)/kit $(filter-out -we,$(WCFLAGS)) -wcd=201 \
		$(call WOUT,$(B)/dos/obj/tests/$*) $<
	@$(WENV) wlink option quiet system dos option stack=$(WSTACK) \
		option map=$(B)/dos/tests/$*.map name $@ \
		file $(B)/dos/obj/tests/$*.obj $(addprefix file ,$(KITD)) library $(B)/dos/gus.lib
# With its strings in the code it is over 64 KB.
$(B)/dos/tests/t_docrem.exe: WCFLAGS := $(filter-out -zc,$(WCFLAGS))
$(B)/dos/tests/%.exe: tests/unit/%.c $(B)/dos/gus.lib
	@mkdir -p $(dir $@) $(B)/dos/obj/tests
	@$(WENV) $(WCC) $(filter-out -we,$(WCFLAGS)) -wcd=201 $(call WOUT,$(B)/dos/obj/tests/$*) $<
	@$(WENV) wlink option quiet system dos option stack=$(WSTACK) \
		option map=$(B)/dos/tests/$*.map name $@ \
		file $(B)/dos/obj/tests/$*.obj library $(B)/dos/gus.lib
# GUS.EXE has objects of its own: no stack checks (the tests keep them), the
# stack frames the overlay manager needs (-of), and constants in data segments
# (no -zc): a pointer to a constant must stay good when a section is thrown
# out, and all files must agree on where an extern constant lies. GUS_PC_ONLY:
# the keyboard is that of a PC; the tests try the terminals on DOS, too.
include tools/mk/ovl.mk
GFLAGS := $(filter-out -zc,$(WCFLAGS)) -s -of -dGUS_PC_ONLY=1
GOBJ := $(patsubst %.c,$(B)/dos/gobj/%.obj,$(MAINSRC) $(SRC_DOS) $(GENSRC_DOS))
GOVL := $(filter $(addprefix %/,$(addsuffix .obj,$(OVLMODS))),$(GOBJ))
GROOT := $(filter-out $(GOVL) $(B)/dos/gobj/src/main/%,$(GOBJ))
$(GOBJ): $(B)/dos/gobj/%.obj: %.c $(HDRS) tools/mk/ovl.py tools/mk/ovl.hot
	@mkdir -p $(dir $@)
	@$(WENV) python3 tools/mk/ovl.py build $@ $< $(B)/dos/hot/$(notdir $<) $(WCC) $(GFLAGS)
$(B)/dos/root.lib: $(GROOT)
	@rm -f $@; printf '+%s\n' $(GROOT) > $(B)/dos/root.lbc
	@$(WENV) wlib -q -n -b $@ @$(B)/dos/root.lbc
$(B)/dos/gus.exe: $(GOBJ) $(B)/dos/root.lib tools/mk/dos.lnk tools/mk/ovl.mk tools/mk/ovl.py $(WLINK)
	@$(WENV) python3 tools/mk/ovl.py link $(B)/dos/gus.lnk "$(OVL)" "$(RESIDENT)" "$(OVL_OPTIONS)" $(GOBJ)
	@$(WENV) $(WLINK) option quiet @tools/mk/dos.lnk option map=$(B)/dos/gus.map \
		name $@ $(patsubst src/main/%.c,file $(B)/dos/gobj/src/main/%.obj,$(MAINSRC)) \
		@$(B)/dos/gus.lnk library $(B)/dos/root.lib
	@python3 tools/mk/ovl.py check $@ $(B)/dos/gus.map $(GOBJ) && \
		python3 tools/ovlcheck.py $@ $(B)/dos/gus.map || { rm -f $@; exit 1; }

DOSBINS := $(if $(MAINSRC),$(B)/dos/gus.exe)
dos: $(B)/dos/gus.lib $(DOSBINS) $(GENDOS)/gus.hlp
test-dos: $(addsuffix .exe,$(addprefix $(B)/dos/tests/,$(DOSTESTS))) $(DOSBINS) $(GENDOS)/gus.hlp
	@$(WENV) WLINK=$(WLINK) EMU2=$(EMU2) tests/overlay/run.sh $(B)/dos $(WCC) $(GFLAGS)
	@EMU2=$(EMU2) tools/rig/dosrun.sh $(B)/dos $(DOSTESTS)

# ------------------------------------------------------------------ fuzz
# Random sessions of several people (docs/phase3/transform.md, 6.5). A number of
# sessions, or 30m for half an hour, for each type; the first seed is the day.
.PHONY: fuzz fuzz-run
FUZZ ?= $(if $(LONG),5000000,200000)
SEED ?= $(shell date +%y%m%d)
TYPES ?= write records calc
fuzz:
	@$(MAKE) --no-print-directory $(if $(LONG),B=$(B)/long HSAN=) SEED=$(SEED) FUZZ=$(FUZZ) fuzz-run
fuzz-run: $(B)/host/tests/t_xffuzz
	@tools/rig/fuzz.sh $(B)/host $(FUZZ) $(SEED) $(TYPES)

# The recorder of sessions. xf-hand makes those of tests/unit/xfhand.h anew, or only
# NAMES="tie stale"; xf-record writes the session RUN="write 8812 3 60" of t_xffuzz to
# tests/data/xf/NAME.gxs, with FOR="what it is for".
.PHONY: xf-hand xf-record
$(B)/host/xfrec: tests/unit/xfrec.c tests/unit/xfhand.h tests/unit/t_xffuzz.c \
	tests/unit/t_xf.h tests/unit/t_xfses.h $(B)/host/libgus.a
	$(HCC) $(HSTD) $(HCFLAGS) -Wno-missing-prototypes $(addprefix -Wl$(comma)--wrap=, \
		doc_link_did doc_cancel tx_cmt_new_id ca_grant_take) -o $@ $< $(B)/host/libgus.a
xf-hand: $(B)/host/xfrec
	@python3 tools/xfsess.py hand -x $< tests/data/xf $(NAMES)
xf-record: $(B)/host/xfrec
	@python3 tools/xfsess.py record -x $< $(RUN) tests/data/xf/$(NAME).gxs "$(FOR)"

# ------------------------------------------------------------------ link
# The workgroup server and clients without a screen (docs/phase3/server.md, 8.2).
# ARGS="fuzz" for a part of it, ARGS="-v" for what gusd logs. test-link-cmmc: one
# session of each type inside NetBSD on the CMMC-68 emulator.
# smoke-link: real sessions at terminals, tests/link/pairs.py.
.PHONY: test-link test-link-cmmc smoke-link smoke-link-cmmc
BOTSRC := tests/link/linkbot.c
BOTDEP := $(BOTSRC) $(HDRS) tests/unit/t_xffuzz.c
$(B)/host/linkbot: $(BOTDEP) $(B)/host/libgus.a
	$(HCC) $(HSTD) $(HCFLAGS) -Wno-missing-prototypes -o $@ $(BOTSRC) $(B)/host/libgus.a
$(B)/cmmc/linkbot: $(BOTDEP) $(B)/cmmc/libgus.a
	$(MCC) -std=c89 $(MCFLAGS) $(MLDFLAGS) -o $@ $(BOTSRC) $(B)/cmmc/libgus.a
test-link: $(B)/host/gusd $(B)/host/linkbot $(B)/host/gus
	@python3 tests/link/link.py host $(B) $(ARGS)
smoke-link: $(B)/host/gusd $(B)/host/linkbot $(B)/host/gus
	@python3 tests/link/pairs.py $(B) $(ARGS)
smoke-link-cmmc: $(B)/cmmc/gusd $(B)/cmmc/linkbot $(B)/cmmc/gus $(B)/host/gus
	@python3 tests/link/pairs.py $(B) cmmc $(ARGS)
test-link-cmmc: $(B)/cmmc/gusd $(B)/cmmc/linkbot $(B)/host/linkbot
	@python3 tests/link/link.py cmmc $(B) $(ARGS)

# ----------------------------------------------------------------- smoke
.PHONY: smoke smoke-cmmc smoke-dos room-dos
# The two do not meet: each has a home, and a machine, of its own.
BOTH = python3 tools/rig/term.py $1 $(B) & t=$$!; python3 tools/rig/smoke.py $1 $(B); s=$$?; \
	wait $$t && exit $$s
smoke: $(B)/host/gus
	@$(call BOTH,host)
smoke-cmmc: $(B)/cmmc/gus
	@$(call BOTH,cmmc)
smoke-dos: room-dos $(B)/dos/gus.exe $(GENDOS)/gus.hlp
	@EMU2=$(EMU2) python3 tools/rig/smoke.py dos $(B)
# The memory budget of GUS-Lite, and all programs open on a PC with little memory.
room-dos: $(B)/dos/gus.exe $(GENDOS)/gus.hlp
	@EMU2=$(EMU2) python3 tools/rig/smoke.py room $(B)

# ------------------------------------------------------------------ gate
# Gate G1: Write from the editor to paper on all targets (tests/gate/g1.py).
.PHONY: gate-g1
gate-g1: $(B)/host/gus $(B)/cmmc/gus $(B)/cmmc/bench/b_write $(B)/dos/gus.exe $(DICTS)
	@EMU2=$(EMU2) tests/gate/g1.sh $(B)

# Gate G2: a week of work on all targets, vignettes, four users on one CMMC-68,
# power cuts (tests/gate/g2.py; ARGS="--target cmmc --day 3" or
# ARGS="--vignette 4 --target host" for a part of it). G2_JOBS legs at a time.
.PHONY: gate-g2
gate-g2: $(B)/host/gus $(B)/cmmc/gus $(B)/dos/gus.exe $(DICTS)
	@EMU2=$(EMU2) NBDEST=$(NBDEST) tests/gate/g2.sh $(B) $(ARGS)

# Only the four users, with the 32 runs that the budget for typing asks for (gate-g2
# has 16).
.PHONY: gate-users
gate-users: $(B)/host/gus $(B)/cmmc/gus $(DICTS)
	@NBDEST=$(NBDEST) tests/gate/g2.sh $(B) --target users --no-vignettes --runs 32 $(ARGS)
# Is typing slower than in the build directory BEFORE? 10 minutes.
.PHONY: cmp-users
cmp-users: $(B)/host/gus $(B)/cmmc/gus $(DICTS)
	@NBDEST=$(NBDEST) python3 tests/gate/g2cmp.py $(BEFORE) $(B) $(ARGS)

# ----------------------------------------------------------------- print
# Checks PostScript and PDF output with gs, qpdf and poppler (host only).
.PHONY: test-print
$(B)/host/print_sample: tests/print/sample.c $(B)/host/libgus.a
	$(HCC) $(HSTD) $(HCFLAGS) -o $@ $< $(B)/host/libgus.a
$(B)/host/print_parts: tests/print/parts.c $(B)/host/libgus.a
	$(HCC) $(HSTD) $(HCFLAGS) -o $@ $< $(B)/host/libgus.a
test-print: $(B)/host/print_sample $(B)/host/print_parts $(B)/host/gus
	@tests/print/check.sh $(B)/host/print_sample $(B)/print-check
	@tests/print/parts.sh $(B)/host/print_parts $(B)/print-parts
	@tests/print/show.sh $(B)/host/gus $(B)/print-show
	@tests/print/latin.sh $(B)/host/gus $(B)/print-latin
	@tests/print/write.sh $(B)/host/gus $(B)/print-write
	@tests/print/spool.sh $(B)/host/gus $(B)/print-spool

# ----------------------------------------------------------------- bench
# The benchmarks for the other two targets (cmmc: see above):
# make build/host/bench/b_x, build/dos/bench/b_x.exe.
$(B)/host/bench/%: tests/bench/%.c $(B)/host/libgus.a
	@mkdir -p $(dir $@)
	$(HCC) $(HSTD) $(HCFLAGS) -Wno-missing-prototypes -o $@ $< $(B)/host/libgus.a
$(B)/dos/bench/%.exe: tests/bench/%.c $(B)/dos/gus.lib
	@mkdir -p $(dir $@) $(B)/dos/obj/bench
	@$(WENV) $(WCC) $(filter-out -we,$(WCFLAGS)) -wcd=201 $(call WOUT,$(B)/dos/obj/bench/$*) $<
	@$(WENV) wlink option quiet system dos option stack=$(WSTACK) name $@ \
		file $(B)/dos/obj/bench/$*.obj library $(B)/dos/gus.lib

# --------------------------------------------------------------- release
include tools/mk/dist.mk

# ----------------------------------------------------------------- sizes
sizes: cmmc dos
	@tools/rig/sizes.sh $(B) $(MSIZE)

clean:
	rm -rf $(B)

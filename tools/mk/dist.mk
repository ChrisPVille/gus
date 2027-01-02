# dist.mk -- the release: packages, samples and screenshots (docs/RELEASE.md).
#
#   make release-host  the program for this host as a user runs it: optimized,
#                      without sanitizers and without the checks of GUS_HOST
#   make dist          the archives in $(DIST)/<version>, with their
#                      checksums; the directory of this version is emptied first
#   make dist-check    unpacks each one elsewhere and uses what is in it
#   make release       both, from a tree without uncommitted changes
#   make samples       makes samples/ anew by using the program
#   make shots         makes docs/images/screens and docs/SCREENS.md anew
#
# The number of the version is in the file VERSION and nowhere else in here;
# dist-check compares it with what `gus --version` says.

VERSION := $(strip $(shell cat VERSION))
HARCH := $(shell uname -s | tr A-Z a-z)-$(shell uname -m)

RCFLAGS := -O2 -Wall -Wextra -Wno-unused-parameter $(INCS) -DGUS_UNIX=1
ROBJ := $(patsubst %.c,$(B)/release/obj/%.o,$(MAINSRC) $(SRC_UNIX) $(GENSRC))
$(B)/release/obj/%_unix.o: %_unix.c $(HDRS)
	@mkdir -p $(dir $@)
	$(HCC) -std=gnu99 $(RCFLAGS) -D_DEFAULT_SOURCE -c -o $@ $<
$(B)/release/obj/%.o: %.c $(HDRS)
	@mkdir -p $(dir $@)
	$(HCC) $(HSTD) $(RCFLAGS) -c -o $@ $<
$(B)/release/gus: $(ROBJ)
	$(HCC) -s -o $@ $(ROBJ)
$(B)/release/relshim.so: tools/release/relshim.c
	@mkdir -p $(dir $@)
	$(HCC) -O2 -shared -fPIC -o $@ $< -ldl

.PHONY: release-host samples shots dist dist-check release
release-host: $(B)/release/gus $(DICTS) $(GENDIR)/gus.hlp

samples: release-host $(B)/release/relshim.so
	@tools/release/samples.sh $(B) samples
shots: release-host $(B)/release/relshim.so
	@python3 tools/release/shots.py $(B)

# The same program as $(B)/cmmc/gus, linked again for the linker's map: it says
# which parts of the C library are in it, and so whose notices go along.
$(B)/pkg/cmmc/gus: $(MAINSRC) $(B)/cmmc/libgus.a
	@mkdir -p $(dir $@)
	$(MCC) -std=c89 $(MCFLAGS) $(MLDFLAGS) -Wl,-Map=$@.map -o $@ $(MAINSRC) $(B)/cmmc/libgus.a

# GUS.EXE for DOS once more, from the same objects, with the modules in files of
# their own (LT-7), and the installer.
SPLIT := $(B)/pkg/dos
$(SPLIT)/GUS.EXE: $(B)/dos/gus.exe
	@rm -rf $(SPLIT); mkdir -p $(SPLIT)
	@$(WENV) $(WCC) $(GFLAGS) -dGUS_SPLIT $(call WOUT,$(SPLIT)/main) src/main/main.c
	@python3 tools/mk/ovl.py split $(B)/dos/gus.lnk $(GOBJ) > $(SPLIT)/gus.lnk
	@cd $(SPLIT) && WATCOM=$(abspath $(WATCOM)) PATH=$(abspath $(WATCOM))/binl64:$$PATH \
		$(abspath $(WLINK)) option quiet @$(abspath tools/mk/dos.lnk) option map=gus.map name GUS.EXE \
		file main.obj @gus.lnk library $(abspath $(B)/dos/root.lib) && \
		{ python3 $(abspath tools/ovlcheck.py) GUS.EXE gus.map || { rm -f GUS.EXE; exit 1; }; }
	@chmod 644 $(SPLIT)/*.EXE $(SPLIT)/*.OVL
$(SPLIT)/INSTALL.EXE: tools/release/install/install.c tools/release/install/unlz.h $(SPLIT)/GUS.EXE
	@$(WENV) $(WCC) -bt=dos -ml -0 -os -s -zq -za99 -wx $(call WOUT,$(SPLIT)/install) $<
	@cd $(SPLIT) && WATCOM=$(abspath $(WATCOM)) PATH=$(abspath $(WATCOM))/binl64:$$PATH \
		wlink option quiet system dos option stack=4096 name INSTALL.EXE file install.obj
	@chmod 644 $@

dist: release-host $(B)/dos/gus.exe $(SPLIT)/INSTALL.EXE $(B)/pkg/cmmc/gus
	@python3 tools/release/dist.py --version $(VERSION) --arch $(HARCH) \
		--strip $(NBTOOLS)/m68010--netbsdelf-strip --watcom $(WATCOM) \
		--netbsd $(abspath $(NBDEST)/../..) --out $(DIST)/$(VERSION) $(B)

# make install [PREFIX=/usr/local] [DESTDIR=ROOT] [TARGET=cmmc], make uninstall:
# the files of the archive, by the script in it (AD-1). TARGET=cmmc is for the
# root of a disk for the CMMC-68, where PREFIX is /usr.
TARGET := host
PREFIX := $(if $(filter cmmc,$(TARGET)),/usr,/usr/local)
DESTDIR :=
.PHONY: install uninstall
install: $(if $(filter cmmc,$(TARGET)),$(B)/pkg/cmmc/gus,$(B)/release/gus) $(DICTS) $(GENDIR)/gus.hlp
	@rm -rf $(B)/pkg/tree
	@python3 tools/release/dist.py --version $(VERSION) --arch $(HARCH) \
		--strip $(NBTOOLS)/m68010--netbsdelf-strip --watcom $(WATCOM) \
		--netbsd $(abspath $(NBDEST)/../..) --only $(TARGET) \
		--tree $(B)/pkg/tree $(B)
	@sh $(B)/pkg/tree/install.sh -p "$(PREFIX)" -d "$(DESTDIR)"
uninstall:
	@sh tools/release/data/install.sh -u -p "$(PREFIX)" -d "$(DESTDIR)"

# The dead links of the documents are only shown for now: to have them fail, take away
# the "-". They do not depend on the packages, so this comes first.
dist-check:
	-@python3 tools/doccheck.py
	@EMU2=$(EMU2) python3 tools/release/distcheck.py --version $(VERSION) --dist $(DIST)/$(VERSION) $(B)

release:
	@test -z "`git status --porcelain`" || { git status --short; \
		echo "release: the tree has uncommitted changes" >&2; exit 1; }
	$(MAKE) dist
	$(MAKE) dist-check

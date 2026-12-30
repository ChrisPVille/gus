# dist.mk -- the release: packages, samples and screenshots (docs/RELEASE.md).
#
#   make release-host  the program for this host as a user runs it: optimized,
#                      without sanitizers and without the checks of GUS_HOST
#   make dist          the archives in $(B)/dist, with their checksums
#   make dist-check    unpacks each one elsewhere and uses what is in it
#   make release       both, from a tree without uncommitted changes
#   make samples       makes samples/ anew by using the program
#   make shots         makes images/screens and docs/SCREENS.md anew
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
$(B)/release/cmmc/gus: $(MAINSRC) $(B)/cmmc/libgus.a
	@mkdir -p $(dir $@)
	$(MCC) -std=c89 $(MCFLAGS) $(MLDFLAGS) -Wl,-Map=$@.map -o $@ $(MAINSRC) $(B)/cmmc/libgus.a

dist: release-host $(B)/dos/gus.exe $(B)/release/cmmc/gus
	@python3 tools/release/dist.py --version $(VERSION) --arch $(HARCH) \
		--strip $(NBTOOLS)/m68010--netbsdelf-strip --watcom $(WATCOM) \
		--netbsd $(abspath $(NBDEST)/../..) $(B)
dist-check:
	@EMU2=$(EMU2) python3 tools/release/distcheck.py --version $(VERSION) $(B)

release:
	@test -z "`git status --porcelain`" || { git status --short; \
		echo "release: the tree has uncommitted changes" >&2; exit 1; }
	$(MAKE) dist
	$(MAKE) dist-check

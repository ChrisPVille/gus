# gen.mk -- compiles the TUI resources: res/*.grc and res/help/*.txt into
# $(B)/gen/gusres.h, gusres.c, a gr_*.c for each .grc and gus.hlp
# (docs/formats/grc.md). res/test.grc is for the tests of the kit, which are
# linked with $(B)/kit: that and the kit's own files, nothing of the modules.
# grc.py leaves unchanged outputs alone, so the stamp decides when to run it
# and the outputs' own times decide what is rebuilt.

.DEFAULT_GOAL := all

GENDIR := $(B)/gen
GRCS := $(filter-out res/test.grc,$(wildcard res/*.grc))
GENSRC := $(GENDIR)/gusres.c $(GENDIR)/gr_maps.c $(patsubst res/%.grc,$(GENDIR)/gr_%.c,$(GRCS)) \
	$(patsubst res/%.grc,$(GENDIR)/gr_%_m.c,$(GRCS))
GENHDR := $(GENDIR)/gusres.h
GRC := $(sort $(GRCS) $(wildcard res/help/*.txt))

# The directories catch files that were removed.
$(GENDIR)/stamp: tools/grc.py $(GRC) res res/help
	@mkdir -p $(GENDIR)
	python3 tools/grc.py -o $(GENDIR) $(GRC)
	@touch $@
$(GENSRC) $(GENHDR) $(GENDIR)/gus.hlp: $(GENDIR)/stamp
	@test -f $@ || python3 tools/grc.py -o $(GENDIR) $(GRC)

# The DOS edition: the same without what res/full.lst names. gusres.h is the
# same file for all.
GENDOS := $(B)/gendos
GENSRC_DOS := $(patsubst $(GENDIR)/%,$(GENDOS)/%,$(GENSRC))
$(GENDOS)/stamp: $(GENDIR)/stamp res/full.lst
	@mkdir -p $(GENDOS)
	python3 tools/grc.py --leave-out res/full.lst -o $(GENDOS) $(GRC)
	@cmp $(GENDIR)/gusres.h $(GENDOS)/gusres.h
	@touch $@
$(GENSRC_DOS) $(GENDOS)/gus.hlp: $(GENDOS)/stamp
	@test -f $@ || python3 tools/grc.py --leave-out res/full.lst -o $(GENDOS) $(GRC)

KITDIR := $(B)/kit
KITGRC := res/core.grc res/dialogs.grc res/test.grc
KITSRC := $(patsubst %,$(KITDIR)/%.c,gusres gr_maps gr_core gr_core_m \
	gr_dialogs gr_dialogs_m gr_test gr_test_m)
$(KITDIR)/stamp: tools/grc.py $(KITGRC)
	@mkdir -p $(KITDIR)
	python3 tools/grc.py -o $(KITDIR) $(KITGRC)
	@touch $@
$(KITSRC) $(KITDIR)/gusres.h: $(KITDIR)/stamp
	@test -f $@ || python3 tools/grc.py -o $(KITDIR) $(KITGRC)

test: test-grc
.PHONY: test-grc
test-grc: $(GENHDR)
	@python3 tests/unit/grc_test.py $(B)/grc-test

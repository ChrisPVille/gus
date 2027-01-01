# gen.mk -- compiles the TUI resources: src/res/*.grc and src/res/help/*.txt into
# $(B)/gen/gusres.h, gusres.c, a gr_*.c for each .grc and gus.hlp
# (docs/formats/grc.md). src/res/test.grc is for the tests of the kit, which are
# linked with $(B)/kit: that and the kit's own files, nothing of the modules.
# grc.py leaves unchanged outputs alone, so the stamp decides when to run it
# and the outputs' own times decide what is rebuilt.

.DEFAULT_GOAL := all

GENDIR := $(B)/gen
GRCS := $(filter-out src/res/test.grc,$(wildcard src/res/*.grc))
GENSRC := $(GENDIR)/gusres.c $(GENDIR)/gr_maps.c $(patsubst src/res/%.grc,$(GENDIR)/gr_%.c,$(GRCS)) \
	$(patsubst src/res/%.grc,$(GENDIR)/gr_%_m.c,$(GRCS))
GENHDR := $(GENDIR)/gusres.h
GRC := $(sort $(GRCS) $(wildcard src/res/help/*.txt))

# The directories catch files that were removed.
$(GENDIR)/stamp: tools/grc.py $(GRC) src/res src/res/help
	@mkdir -p $(GENDIR)
	python3 tools/grc.py -o $(GENDIR) $(GRC)
	@touch $@
$(GENSRC) $(GENHDR) $(GENDIR)/gus.hlp: $(GENDIR)/stamp
	@test -f $@ || python3 tools/grc.py -o $(GENDIR) $(GRC)

# The DOS edition: the same without what src/res/full.lst names. gusres.h is the
# same file for all.
GENDOS := $(B)/gendos
GENSRC_DOS := $(patsubst $(GENDIR)/%,$(GENDOS)/%,$(GENSRC))
$(GENDOS)/stamp: $(GENDIR)/stamp src/res/full.lst
	@mkdir -p $(GENDOS)
	python3 tools/grc.py --leave-out src/res/full.lst -o $(GENDOS) $(GRC)
	@cmp $(GENDIR)/gusres.h $(GENDOS)/gusres.h
	@touch $@
$(GENSRC_DOS) $(GENDOS)/gus.hlp: $(GENDOS)/stamp
	@test -f $@ || python3 tools/grc.py --leave-out src/res/full.lst -o $(GENDOS) $(GRC)

KITDIR := $(B)/kit
KITGRC := src/res/core.grc src/res/dialogs.grc src/res/export.grc src/res/test.grc
KITSRC := $(patsubst %,$(KITDIR)/%.c,gusres gr_maps gr_core gr_core_m \
	gr_dialogs gr_dialogs_m gr_export gr_export_m gr_test gr_test_m)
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
	@python3 tools/keycheck.py docs/phase2a/keys.md src/res/*.grc

# The commands of menus and the dialogs for which F1 has no place in the help.
.PHONY: help-check
help-check:
	@python3 tools/grc.py --anchors $(GRC)

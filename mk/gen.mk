# gen.mk -- compiles the TUI resources: res/*.grc and res/help/*.txt into
# $(B)/gen/gusres.h, gusres.c and gus.hlp (docs/formats/grc.md).
# grc.py leaves unchanged outputs alone, so the stamp decides when to run it
# and the outputs' own times decide what is rebuilt.

.DEFAULT_GOAL := all

GENDIR := $(B)/gen
GENSRC := $(GENDIR)/gusres.c
GENHDR := $(GENDIR)/gusres.h
GRC := $(sort $(wildcard res/*.grc res/help/*.txt))

# The directories catch files that were removed.
$(GENDIR)/stamp: tools/grc.py $(GRC) res res/help
	@mkdir -p $(GENDIR)
	python3 tools/grc.py -o $(GENDIR) $(GRC)
	@touch $@
$(GENSRC) $(GENHDR) $(GENDIR)/gus.hlp: $(GENDIR)/stamp
	@test -f $@ || python3 tools/grc.py -o $(GENDIR) $(GRC)

test: test-grc
.PHONY: test-grc
test-grc: $(GENHDR)
	@python3 tests/unit/grc_test.py $(B)/grc-test

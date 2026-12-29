# dict.mk -- builds the spelling dictionaries (docs/formats/gsd.md):
# english.gsd from the lists in res/dict, and spelltst.gsd for the unit
# tests with the words that are in it.

DICTLIST := res/dict/en_US-large.dic
DICTS := $(addprefix $(GENDIR)/,english.gsd spelltst.gsd spelltst.txt)

$(GENDIR)/english.gsd: tools/mkdict.py $(DICTLIST) $(DICTLIST:.dic=.aff)
	@mkdir -p $(GENDIR)
	python3 tools/mkdict.py -o $@ $(DICTLIST)
$(GENDIR)/spelltst.gsd: tools/mkdict.py res/dict/test.txt
	@mkdir -p $(GENDIR)
	python3 tools/mkdict.py -o $@ res/dict/test.txt
$(GENDIR)/spelltst.txt: tools/mkdict.py res/dict/test.txt
	@mkdir -p $(GENDIR)
	python3 tools/mkdict.py --words res/dict/test.txt > $@

host cmmc dos test test-cmmc test-dos: $(DICTS)

test: test-dict
.PHONY: test-dict
test-dict: $(DICTS)
	@python3 tests/unit/dict_test.py $(GENDIR) $(B)/dict-test

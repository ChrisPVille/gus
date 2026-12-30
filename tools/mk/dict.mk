# dict.mk -- builds the files that Write reads: its templates, thesaurus and
# phrases, and the spelling dictionaries (docs/formats/gsd.md):
# english.gsd from the lists in src/res/dict, and spelltst.gsd for the unit
# tests with the words that are in it.

DICTLIST := src/res/dict/en_US-large.dic
DICTS := $(addprefix $(GENDIR)/,english.gsd spelltst.gsd spelltst.txt)
# Templates, the thesaurus and the phrases of the style checker, for Write.
TMPLS := $(patsubst src/res/%,$(GENDIR)/%,$(wildcard src/res/tmpl/*.gw))
DICTS += $(TMPLS) $(GENDIR)/english.gth $(GENDIR)/english.phr
$(TMPLS): $(GENDIR)/tmpl/%: src/res/tmpl/%
	@mkdir -p $(dir $@)
	cp $< $@
$(GENDIR)/english.gth: tools/mkthes.py src/res/thes/english.txt
	@mkdir -p $(GENDIR)
	python3 tools/mkthes.py -o $@ src/res/thes/english.txt
$(GENDIR)/english.phr: src/res/thes/english.phr
	@mkdir -p $(GENDIR)
	cp $< $@

$(GENDIR)/english.gsd: tools/mkdict.py $(DICTLIST) $(DICTLIST:.dic=.aff)
	@mkdir -p $(GENDIR)
	python3 tools/mkdict.py -o $@ $(DICTLIST)
$(GENDIR)/spelltst.gsd: tools/mkdict.py src/res/dict/test.txt
	@mkdir -p $(GENDIR)
	python3 tools/mkdict.py -o $@ src/res/dict/test.txt
$(GENDIR)/spelltst.txt: tools/mkdict.py src/res/dict/test.txt
	@mkdir -p $(GENDIR)
	python3 tools/mkdict.py --words src/res/dict/test.txt > $@

host cmmc dos test test-cmmc test-dos: $(DICTS)

test: test-dict
.PHONY: test-dict
test-dict: $(DICTS)
	@python3 tests/unit/dict_test.py $(GENDIR) $(B)/dict-test

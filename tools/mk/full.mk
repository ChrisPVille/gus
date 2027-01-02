# full.mk -- source files that are not in the DOS edition: what the catalogue
# (docs/phase0/catalogue.md) marks "Full" and nothing else needs. Commands, menu
# items and help topics are in src/res/full.lst; code in files that DOS needs, too, is
# within #ifdef GUS_FULL (gus.h). tools/mk/ovl.py stops the build if code for DOS uses
# something of these files. The rows are in docs/phase0/dosfit.md.
FULLONLY := \
	dkcmp dkact dkindex fnbuild fnindex \
	wrmdata wrmerge wrmprint wrmui wrlink wrlinkc wrlinku spthes wrthes wrstyle wrstyleu \
	wrbook wrrtf wrrtfo wrtex wrtroff \
	cahist cavers caxtab caxtabui cagoal cagoalui calink cafunc \
	caimp caimpwk caexpwk caimpsy caexpsy caimpdb caimpsc \
	ffmore ffmany ffarr ffpair ffday \
	shchart shtable shnotes \
	clprint clzdlg cllink clwith cddup cdhist plical plprint plstate \
	nttmpl ntcheck ntpub applink \
	mtmigr admain adstat \
	docserv
FULLSRC := $(filter $(addprefix %/,$(addsuffix .c,$(FULLONLY))),$(ALLSRC))
# Tests that are only about them do not run on DOS. In the others what needs them is
# within #ifdef GUS_FULL.
FULLTESTS := t_findix t_wr_merge t_wr_link t_wr_book t_wr_thes t_wr_style t_calc_imp \
	t_gus_links t_desk_pack t_admin t_gusd
# All modules in one program without overlays do not fit into the memory of DOS.
FULLTESTS += t_tell
DOSTESTS = $(filter-out $(FULLTESTS),$(TESTS))

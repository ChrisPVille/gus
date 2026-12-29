# ovl.mk -- which modules of GUS.EXE are overlaid (docs/phase0/dosfit.md).
#
# Each word is one section of the overlay area; the modules of a section are
# joined with '+' and are loaded together. A module (a C file without its
# directory) that is not named here lies in the resident part. The compiled
# resources (gr_*.c) are sections, too: src/tui/tui_grc.h.

OVL := \
	os_dos \
	appmain+appset+appfile+apprec+appmod \
	tui_win+tui_keys+tui_menu tui_macro \
	tui_dlg+tui_ctl+tui_std tui_file tui_help+tui_hlp tui_pal \
	gusdoc+docjrnl+doclock+doclock_dos+gusio dochist txdoc+txdir \
	gssload+gsssrc+gsssheet txgw txmd txtxt+txbuild txfind+txregex \
	txcmt txjoin+txdiff \
	gusspell+spdict+splist spsugg \
	wrwin+wrmain+wrdoc wrspell wrpage wrfind+edclip wrconv+wrbatch \
	wrprint wrprev wrsetup wrnote+wrhist \
	pr_job+pr_page+pr_out pr_para+pr_cells+pr_metrics+pr_font \
	pr_ps pr_pdf pr_pcl pr_text \
	dkmain+dkhome dkfiles+dkpane dkops dkset dkview \
	fnfind+fnwalk+fnscan+dksearch \
	ntmain+ntwin+ntindex+ntscan+ntnote ntcmd+ntlink ntfile ntout ntexp \
	ntbatch \
	recfile+rechead recset+recval+recview recop recform+reccsv recprint \
	reclist+recbook cdmain cdtext+cdpick cdconv+cdvcard \
	cawin caline cacmd cadlg casort camain+cadoc caprint cabatch \
	cafile cacsv caedit caop cabook castore cacalc \
	fmcomp fmcode+fmtext fmx fmfunc fmfmt fmdate fmdec fmdep fmcard \
	fmeval+fmnum+fmcalc+fmunit fflook ffmath ffdate fftext ffstat ffmoney \
	rechead_h+recset_h+recval_h+recview_h+reclist_h+cdtext_h+cdmain_h \
	cawin_h+cacmd_h+cadlg_h+caline_h+cabook_h+castore_h \
	fmdec_h+fmfmt_h+fmnum_h+fmx_h+fmtext_h \
	cacalc_h+fmcalc_h+fmcode_h+fmdep_h+fmeval_h+fmfunc_h+ffstat_h \
	caedit_h+caop_h+fmcomp_h+fmdate_h \
	scr_tty gr_maps gr_dialogs+gr_dialogs_m \
	$(patsubst res/%.grc,gr_%,$(filter-out res/dialogs.grc,$(GRCS))) \
	$(patsubst res/%.grc,gr_%_m,$(filter-out res/dialogs.grc,$(GRCS)))
OVLMODS := $(subst +, ,$(OVL))

# Tests of all of Desk, Write and Notes together do not fit into 640 KB. They
# are linked with the objects of GUS.EXE, overlays and all.
OVLTESTS := t_notes_index t_notes t_notes_tty t_notes_batch t_find_desk t_wr t_wr_page \
	t_calc_ui t_calc_print
$(addprefix $(B)/dos/tests/,$(addsuffix .exe,$(OVLTESTS))): \
    $(B)/dos/tests/%.exe: tests/unit/%.c $(B)/dos/gus.exe
	@mkdir -p $(dir $@) $(B)/dos/obj/tests
	@$(WENV) $(WCC) $(filter-out -we,$(GFLAGS)) -wcd=201 -fo=$(B)/dos/obj/tests/$*.obj $<
	@$(WENV) wlink option quiet @mk/dos.lnk option map=$(B)/dos/tests/$*.map \
		name $@ file $(B)/dos/obj/tests/$*.obj @$(B)/dos/gus.lnk \
		library $(B)/dos/root.lib

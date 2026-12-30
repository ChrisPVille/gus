# ovl.mk -- which modules of GUS.EXE are overlaid (docs/phase0/dosfit.md).
#
# Each word is one section of the overlay area; the modules of a section are
# joined with '+' and are loaded together. A module (a C file without its
# directory) that is not named here lies in the resident part. The compiled
# resources (gr_*.c) are sections, too: src/tui/tui_grc.h.
#
# MODULE_h is the half of a module that mk/ovl.hot lists under that name. The
# other half goes where MODULE is named here, or lies in the resident part.

OVL := \
	os_dos \
	appmain+appset+appfile+apprec+appremind+appmod+scr_core_h+scr_pc_h+tui_loop_h+tui_cmd_h+gusmem_h \
	edview_h+edcmd_h+edtext_h+edpaint_h+edmove_h+edrows_h txop_h+txstore_h \
	tui_win+tui_keys+tui_menu tui_keys_h tui_macro \
	tui_dlg+tui_ctl+tui_std+gr_dialogs+gr_dialogs_m tui_file tui_help+tui_hlp tui_pal tui_date \
	gusdoc+docjrnl+doclock+doclock_dos gusio docsave dochist txdoc+txdir \
	gssload gsssrc+gsssheet txgw txmd txtxt+txbuild txfind+txregex \
	txcmt txjoin+txdiff txsug+txsugv+edsug+edrev+wrsug \
	gusspell+spdict+splist spsugg \
	wrwin+wrmain+wrdoc wrspell wrpage wrfind+edclip wrconv+wrbatch \
	wrprint wrprev wrsetup+wrtool wrnote+wrhist \
	pr_job+pr_page+pr_out pr_para+pr_cells+pr_metrics+pr_font \
	pr_ps pr_pdf pr_pcl pr_text \
	chdesc+chaxis+chdraw+chcells chprint cachart cachwin cashow \
	dkmain+dkhome dkfiles+dkpane dkops dkset dkview \
	fnfind+fnwalk+fnscan+dksearch \
	ntmain+ntwin+ntindex+ntscan+ntnote+ntkeep ntcmd+ntlink ntfile ntout ntexp \
	ntbatch \
	recfile+recload+recidx rechead rectext+recset+recval+recview recop recform+reccsv recprint \
	reclist+recbook cdmain cdtext+cdpick cdconv+cdvcard \
	plmain+plshow+plkeys plcmd pltree+pldone plquick pldate pltext+plchart \
	plsched plical plprint plconv plwatch \
	clwin+clpaint clgather+clindex+cltext+cldates gusrep clmain clcmd cldlg clfind \
	clical cliout clprint clbatch clwatch cllink \
	shwin+shdeck shedit shchart shcell+shbig+shpres shmain shconv \
	shpage+shprint shnotes shbatch \
	cawin caline cacmd cadlg casort camain+cadoc caprint cabatch \
	cafile casave cacsv caedit caop cabook castore cacalc \
	fmcomp fmcode+fmtext fmx fmfunc fmfmt fmdate fmdec fmdep fmcard \
	fmeval+fmnum+fmcalc+fmunit fflook ffmath ffdate fftext ffstat ffmoney \
	rechead_h+recload_h+recidx_h+rectext_h+recset_h+recval_h+recview_h reclist_h+cdtext_h+cdmain_h \
	plmain_h+plkeys_h+pltext_h+plchart_h \
	shwin_h+shdeck_h+shedit_h+shtheme \
	cawin_h+cacmd_h+cadlg_h+caline_h+cabook_h+castore_h+caedit_h \
	fmdec_h+fmfmt_h+fmnum_h+fmx_h+fmtext_h \
	cacalc_h+fmcalc_h+fmcode_h+fmdep_h+fmeval_h+fmfunc_h+ffstat_h \
	caop_h+fmcomp_h+fmdate_h cakeep \
	scr_tty+scr_key+scr_move tui_slice gr_maps \
	$(patsubst res/%.grc,gr_%,$(filter-out res/dialogs.grc,$(GRCS))) \
	$(patsubst res/%.grc,gr_%_m,$(filter-out res/dialogs.grc,$(GRCS)))
# What stays resident as a whole, on purpose: the paths of a key, a repaint and
# an idle slice. A module that is in neither list stops the build.
RESIDENT := guscore guscrc gusdate gussort gusmem gusres os_path os_fpu_dos \
	edcmd eddoc edmove edpaint edrows edtext edview txop txstore txwrap \
	scr_core scr_mem scr_pc tui_cmd tui_loop tui_paint tui_res tui_stat \
	tui_theme vterm
OVLMODS := $(subst +, ,$(OVL))

# Tests of all of Desk, Write and Notes together do not fit into 640 KB. They
# are linked with the objects of GUS.EXE, overlays and all.
OVLTESTS := t_recform t_notes_index t_notes t_notes_save t_notes_tty t_notes_batch t_find_desk t_wr t_wr_page \
	t_wr_note t_wr_find t_spellwr t_wr_sug t_wr_batch t_wr_tty \
	t_cards t_cards_io t_cards_tty t_calc_ui t_calc_print t_calc_chart t_calc_file t_calc_ops t_calcpow \
	t_cal t_cal_tty t_cal_io t_links \
	t_plan t_plan_ui t_plan_tty t_plan_io \
	t_show t_show_tty t_show_print t_show_chart
$(addprefix $(B)/dos/tests/,$(addsuffix .exe,$(OVLTESTS))): \
    $(B)/dos/tests/%.exe: tests/unit/%.c $(B)/dos/gus.exe
	@mkdir -p $(dir $@) $(B)/dos/obj/tests
	@$(WENV) $(WCC) $(filter-out -we,$(GFLAGS)) -wcd=201 -fo=$(B)/dos/obj/tests/$*.obj $<
	@$(WENV) wlink option quiet @mk/dos.lnk option map=$(B)/dos/tests/$*.map \
		name $@ file $(B)/dos/obj/tests/$*.obj @$(B)/dos/gus.lnk \
		library $(B)/dos/root.lib

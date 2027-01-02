# ovl.mk -- which modules of GUS.EXE are overlaid (docs/phase0/dosfit.md).
#
# Each word is one section of the overlay area; the modules of a section are
# joined with '+' and are loaded together. A module (a C file without its
# directory) that is not named here lies in the resident part. The compiled
# resources (gr_*.c) are sections, too: src/tui/tui_grc.h.
#
# MODULE_h and MODULE_w are the parts of a module that tools/mk/ovl.hot lists under
# these names: _h what every key needs, _w what only some do, _r what is rare. The rest goes where
# MODULE is named here, or lies in the resident part.

#
# What a loop needs has to fit into the 81 KB of the area together (tools/mk/dos.lnk). Big sections
# of which a loop needs a part are split for that (the store of record files:
# 44 KB in two sections took a third of the loads); small ones that are always
# called together are joined, and modules everybody calls (gusio) are resident.
# Typing and moving in Calc takes 66 KB: cawin_h, cacalc_h, fmdec_h, fmcomp_h, caop_h and
# cakind_h with what is beside them. A pause in a formula brings cafhelp (6 KB), an attached document
# doclink_h and cabare_h (6 KB): 78 KB, all there at once, and t_linkovl fails if it is not.
# Functions, decimals and cells with formats need the three sections with _w, too, and the
# texts of the helper (gr_func, 19 KB, after a pause): these load when they take turns. On a machine with
# an 8087 os_fpu_dos comes to that.
# Files of FULLONLY (tools/mk/full.mk) may stand here, too: they are passed over.
# The palette reads the commands of all resources each time it opens: the small ones
# in one piece.
empty :=
GRMODS := $(patsubst src/res/%.grc,gr_%,$(GRCS))
GRSMALL := gr_acc_m gr_man_m gr_xcalc_m gr_find_m gr_export_m gr_link_m gr_pack_m gr_keymaps_m \
	gr_func_m gr_deskx_m gr_writex_m gr_sync_m
# Small functions of many files, in one section: what runs once when a session begins (beside
# appmain), and what frees something when a window, a document or the session is closed.
AT_START := +pr_chars_h+tui_file_h+dkkeep_h+appclip_h+appdoc_h+appremote_w+docrem_w+gusdoc_w+dochist_h+wrfind_h
AT_END := +docsave_h+dochist_w+txdoc_h+gsssheet_h+wroutl_h+wrspell_w+wrpage_h+gusspell_h+spdict_h+splist_h$(\
	)+dkfiles_h+dkpane_h+dkhome_h+appprint_h+tui_macro_h
OVL := \
	os_dos+os_ser_dos+os_net_dos os_prn_dos os_lfn_dos \
	appmain+appset+appfile+apprec+appremind+appmod+appaccmd+dkmain+scr_core_h+scr_pc_h+tui_loop_h+tui_cmd_h+gusmem_h$(AT_START) \
	edview_h+edcmd_h+edtext_h+edpaint_h+edmove_h+edrows_h+edtag+txwrap_h txop_h+txstore_h \
	tui_win+tui_keys+tui_menu tui_stat_h+appstate+edstat+tui_win_w+tui_menu_h+appmain_h tui_macro \
	tui_dlg+tui_ctl+tui_std+tui_ahead+gr_dialogs+gr_dialogs_m tui_file+tui_exp tui_help+tui_hlp tui_pal tui_date tui_grid tui_hmenu \
	tui_lin+tui_lindl+scr_lin appacc+appaccal appaccch appaccli appman+appmanb appabout appkeys \
	memswap+os_xmem_dos \
	apptell+appremind_r+tui_stat_r+tui_win_r+edmove_r \
	gusdoc+docjrnl+doclock+doclock_dos docsave docxf doclink doclink_h+docxf_h+gusdoc_h+docjrnl_h+docsync_h docpres_h doclink_w+docxf_w+docsync_w$(AT_END) docsync docmerge docmend+appdoc docstray+apptitdo appunsav appshare appprint apptake dochist txdoc+txdir \
	tui_edge+apppeers_h+edpeer_h capeer_h capeer_w+capeer+caplace recpeer_h+recpeer+recplace \
	lkmsg docrem_h+lkclient_h+appremote_h+lkframe+docpres+apppeers+edpeer+txplace docrem+lkclient+appremote+apppeople \
	lkser \
	lkauth+os_rnd_dos lkuser \
	gssload+gsssrc+gsssheet txgw txmd txtxt+txbuild txfind+txregex \
	txcmt txxf txjoin+txdiff txsug txsugv+txblame+txmap edsug+edrev+wrsug+wrnote_h \
	gusspell+spdict+splist+wrspell_h spsugg \
	wrwin+wrmain+wrdoc wrspell wrpage wrfind+edclip wrconv+wrbatch \
	wrprint wrprev wrsetup+wrtool wrnote+wrhist \
	edtable+txtable edcell wrlay wrstruc+wrsect wrfield wrform wrtable wroutl wrmove \
	wrbuild+wrchars+wrxcmd wrrtf+wrrtfo+wrtex+wrtroff \
	wrmdata wrmerge+wrmprint wrmui wrtmpl wrbook spthes+wrthes wrstyle wrstyleu wrchart wrlink+wrlinkc wrlinku \
	pr_job+pr_fill+pr_page+pr_out+pr_chars pr_para pr_metrics+pr_font pr_kern+pr_hyph \
	pr_sect+pr_mark pr_table pr_eps pr_hytab \
	pr_ps pr_pdf+pr_zip pr_pdfx pr_pcl pr_grid+pr_text+pr_escp pr_cells \
	chdesc+chaxis+chdraw chcells chprint pr_bits+pr_pic chsay cachart cachwin cashow \
	dkhome dkfiles+dkpane dkops dkset dkview dkpack \
	dkqueue dkcmp dkact dkkeep+dklist dkindex appclip+appclipf+appcells caclip systate+symain+syout syrec+syin \
	fnfind+fnwalk+fnscan+dksearch fnindex fnbuild \
	ntmain+ntwin+ntindex+ntscan+ntnote+ntkeep ntcmd+ntlink+nttext ntfile ntout ntexp \
	ntbatch nttmpl ntcheck ntpub applink \
	recfile recload recidx rechead rectext recset recval+tui_dread recview recop+recset_w+recidx_w+recview_w recxf recform+reccsv recprint \
	reclist+recbook recsay cdsay cdmain cdtext+cdpick cdconv+cdvcard \
	cdgroup cdfield cddup cdhist \
	plmain+plshow+plkeys plcmd pltree+pldone plquick pldate pltext+plchart plsay \
	plsched plical plprint plconv plwatch plstate \
	clwin+clpaint+clpeer clsay clgather+clindex+cltext cldates gusrep clmain clcmd cldlg clfind \
	clical cliout clprint clbatch clwatch cllink \
	clwith clzone clzdlg clpeople clfree \
	shwin+shdeck shedit+shobj shchart+shtable shcell+shbig+shpres+shsay shmain shconv \
	shpage+shprint+shpic shnotes shbatch \
	cawin casay+caline cacmd cadlg casort camain+cadoc caprint cabatch \
	caarr castat camore catool+calink caxtab+caxtabui cagoal cagoalui ca123 \
	caimp+caimpwk+caexpwk+caimpsy+caexpsy+caimpdb+caimpsc \
	carule+cahide catest+cafunc cahist canote cafilt cavers \
	cafile casave cacsv caedit caop+cabook caxf+cabare castore cacalc cakind \
	fmcomp fmcode+fmtext fmx fmfunc fmfmt fmdate fmdec fmdep \
	fmeval+fmnum+fmcalc+fmunit fflook ffmath ffdate fftext ffstat ffmoney \
	ffsub fmarr ffarr+ffpair ffmany ffmore ffday \
	rechead_h+recload_h+recidx_h+rectext_h+recset_h recval_h recview_h+reclist_h+cdtext_h cdmain_h+cdgroup_h \
	plmain_h+plkeys_h+pltext_h+plchart_h+pldone_h \
	shwin_h+shprint_h shdeck_h+shedit_h+shtheme \
	cawin_h+caline_h+cabook_h+castore_h+caedit_h+carule_h+cahide_h+camore_h+caarr_h+castat_h cacmd_h+cadlg_h+canote_h+cafilt_h \
	fmdec_h+fmfmt_h+fmnum_h+fmx_h+fmtext_h os_fpu_dos \
	cacalc_h+fmcalc_h+fmcode_h+fmdep_h+fmeval_h fmeval_w+fmfunc_w+ffstat_w+fmcard_w+fmcomp_w \
	fmdec_w+fmnum_w+fmtext_w \
	cabook_w+caop_w+castore_w+cawin_w+caedit_w+caarr_w+castat_w+caline_w+fmcard \
	cafhelp+fmmore+tui_win_h \
	caop_h+fmdate_h cabare_h cakind_h+fmkind fmcomp_h cakeep \
	mtmain+mtjrnl adcheck adstat+admain os_disk_dos mtdump mtmigr apptitle appparts \
	tmwin+teemu tmconn tmtext+tmdial+tmback tmxfer+tmxfui \
	scr_tty+scr_key+scr_move tui_slice gr_maps \
	guschar+scr_chars+tui_chars+gusioch \
	$(filter-out gr_dialogs gr_core gr_edit,$(GRMODS)) gr_core+gr_edit \
	$(filter-out gr_dialogs_m gr_edit_m gr_struc_m $(GRSMALL),$(GRMODS:%=%_m)) $(subst $(empty) ,+,$(strip $(GRSMALL))) gr_edit_m+gr_struc_m
# What stays resident as a whole, on purpose: the paths of a key, a repaint and
# an idle slice. A module that is in neither list stops the build.
RESIDENT := main gusio guscore guscrc gusdate gussort gusmem gusres os_path os_irq_dos \
	edcmd eddoc edmove edpaint edrows edtext edview txop txstore txwrap \
	scr_core scr_mem scr_pc tui_cmd tui_loop tui_paint tui_res tui_stat \
	tui_theme vterm
OVLMODS := $(subst +, ,$(OVL))

# The build joins cold sections of one directory up to OVL_CAP kilobytes where
# that saves vectors (10 resident bytes each); 0 joins none. A section with a
# MODULE_h or MODULE_w is hot and stays as it is listed, as do those of the modules in OVL_KEEP;
# OVL_JOIN names hot modules whose sections may be joined. The result
# is in $(B)/dos/gus.lay. More than 8 costs more loads than it saves memory (measured:
# docs/phase0/dosfit.md).
OVL_CAP := 8
OVL_KEEP :=
OVL_JOIN :=
# 1: sections have one vector for all functions that only other sections call
# (gates); 0: one for each.
OVL_GATE := 1
comma := ,
listed = $(subst $(empty) ,$(comma),$(strip $1))
OVL_OPTIONS = cap=$(OVL_CAP) gate=$(OVL_GATE) keep=$(call listed,$(OVL_KEEP)) join=$(call listed,$(OVL_JOIN)) \
	without=$(call listed,$(FULLSRC))

# Tests of all of Desk, Write and Notes together do not fit into 640 KB. They
# are linked with the objects of GUS.EXE, overlays and all. t_recload needs blocks
# of more than 16 KB, which it had only just without that.
OVLTESTS := t_acc t_app t_fpu t_man t_lin_ed t_lin_calc t_lin_cal t_lin_plan t_lin_cards t_lin_show t_lin_desk t_lin_notes t_lin_term t_ed_edit t_ed_rand t_ed_sug t_ed_table t_ed_tty t_ed_ws t_recform t_notes_index t_notes t_notes_save t_notes_tty t_notes_batch t_find_desk t_wr t_wr_page t_wr_count \
	t_recload t_wr_note t_wr_find t_spellwr t_wr_sug t_wr_batch t_wr_tty \
	t_wr_rtf t_wr_merge t_wr_tmpl t_wr_book t_wr_thes t_wr_style t_wr_link t_wr_struc \
	t_cards t_cards_io t_cards_tty t_calc_ui t_calc_print t_calc_chart t_calc_file t_calc_ops t_caxf t_calcpow t_doclink t_docsync t_docrem t_remlost t_linkpow t_linkovl t_peers t_xffuzz t_xfgo t_xfaway t_xfapart t_xfsrv t_xfconf t_told \
	t_calc_rules t_calc_hist t_calc_rui t_calc_more t_calc_fhelp t_calc_kind t_calc_lite t_calc_123 \
	t_cal t_cal_tty t_cal_io t_cal_zone t_cards_more t_links t_gus_links t_clip_use \
	t_appdoc t_desk_files t_desk_home t_desk_row t_desk_pack t_desk_more t_desk_pane t_desk_tty t_desk_view \
	t_plan t_plan_ui t_plan_tty t_plan_io \
	t_term t_sync t_admin t_maint t_appprint t_title \
	t_show t_show_tty t_show_print t_show_chart
# For those without a table of modules: main.c has that of the program.
$(B)/dos/nomods.lib: tests/unit/nomods.c $(HDRS)
	@mkdir -p $(dir $@) $(B)/dos/obj/tests; rm -f $@
	@$(WENV) $(WCC) $(GFLAGS) $(call WOUT,$(B)/dos/obj/tests/nomods) $<
	@$(WENV) wlib -q -n -b $@ +$(B)/dos/obj/tests/nomods.obj
$(addprefix $(B)/dos/tests/,$(addsuffix .exe,$(OVLTESTS))): \
    $(B)/dos/tests/%.exe: tests/unit/%.c $(B)/dos/gus.exe $(B)/dos/nomods.lib
	@mkdir -p $(dir $@) $(B)/dos/obj/tests
	@$(WENV) $(WCC) $(filter-out -we,$(GFLAGS)) -wcd=201 $(call WOUT,$(B)/dos/obj/tests/$*) $<
	@$(WENV) $(WLINK) option quiet @tools/mk/dos.lnk option map=$(B)/dos/tests/$*.map \
		name $@ file $(B)/dos/obj/tests/$*.obj @$(B)/dos/gus.lnk \
		library $(B)/dos/root.lib library $(B)/dos/nomods.lib
# A benchmark with all types of documents does not fit without overlays either.
$(B)/dos/bench/b_xf.exe: tests/bench/b_xf.c tests/unit/t_xfses.h tests/unit/t_xf.h \
    $(B)/dos/gus.exe $(B)/dos/nomods.lib
	@mkdir -p $(dir $@) $(B)/dos/obj/bench
	@$(WENV) $(WCC) $(filter-out -we,$(GFLAGS)) -wcd=201 $(call WOUT,$(B)/dos/obj/bench/b_xf) $<
	@$(WENV) $(WLINK) option quiet @tools/mk/dos.lnk option map=$(B)/dos/bench/b_xf.map \
		name $@ file $(B)/dos/obj/bench/b_xf.obj @$(B)/dos/gus.lnk \
		library $(B)/dos/root.lib library $(B)/dos/nomods.lib

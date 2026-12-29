# ovl.mk -- which modules of GUS.EXE are overlaid (docs/phase0/dosfit.md).
#
# Each word is one section of the overlay area; the modules of a section are
# joined with '+' and are loaded together. A module (a C file without its
# directory) that is not named here lies in the resident part.

OVL := \
	os_dos \
	appmain+appset+appfile+apprec+appmod \
	tui_win+tui_keys tui_menu tui_macro \
	tui_dlg+tui_ctl+tui_std tui_file tui_help+tui_hlp tui_pal \
	gusdoc+docjrnl+doclock+doclock_dos+gusio txdoc+txdir \
	gssload+gsssrc+gsssheet txgw txmd txtxt+txbuild txfind+txregex \
	gusspell+spdict+splist spsugg \
	wrwin+wrmain+wrdoc wrspell wrpage wrfind+edclip wrconv+wrbatch \
	wrprint wrprev wrsetup \
	pr_job+pr_page+pr_out pr_para+pr_cells+pr_metrics+pr_font \
	pr_ps pr_pdf pr_text \
	dkmain+dkhome dkfiles+dkpane dkops dkset dkview \
	scr_tty
OVLMODS := $(subst +, ,$(OVL))

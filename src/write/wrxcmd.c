/* wrxcmd.c -- the commands of the tools that wrext.h lists. */
#include "wr_int.h"
#include "gusres.h"

int wr_ext_command(WrWin *w, u16 cmd, const TuiArg *arg)
{
    if (w->d->kind != &wr_kind)     /* not in the decks of Show */
        return GE_UNSUPPORTED;
    switch (cmd) {
    case CMD_FILE_SAVETEMPLATE:
        return wr_template_save(w, arg->str);
#ifdef GUS_FULL
    case CMD_DOC_MERGE:
        return wr_merge_dialog(w);
    case CMD_SPELL_THESAURUS:
        return wr_thesaurus(w);
    case CMD_DOC_STYLE:
        return wr_style_dialog(w);
    case CMD_INSERT_LINK:
        return wr_link_dialog(w);
    case CMD_LINKS_REFRESH:
        return wr_links_refresh(w);
    case CMD_DOC_BOOK:
        return wr_book_dialog(w);
    case CMD_DOC_WHOLEBOOK:
        return wr_book_show(w);
    case CMD_INSERT_MERGE:
        return wr_merge_field(w, arg->str);
#endif
    }
    return GE_UNSUPPORTED;
}

u8 wr_ext_state(WrWin *w, u16 cmd)
{
    int on = 1;

    if (w->d->kind != &wr_kind)
        return TUI_CS_UNKNOWN;
    switch (cmd) {
    case CMD_FILE_SAVETEMPLATE:
        break;
#ifdef GUS_FULL
    case CMD_SPELL_THESAURUS:
    case CMD_DOC_STYLE:
    case CMD_DOC_MERGE:
    case CMD_DOC_BOOK:
    case CMD_DOC_WHOLEBOOK:
        break;
    case CMD_INSERT_LINK:
    case CMD_LINKS_REFRESH:
    case CMD_INSERT_MERGE:
        on = !doc_read_only(w->d->doc);
        break;
#endif
    default:
        return TUI_CS_UNKNOWN;
    }
    return (u8)(on ? TUI_CS_ENABLED : 0);
}

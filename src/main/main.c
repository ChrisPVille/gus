/* main.c -- the gus program and its table of modules. */
#include "gus.h"
#include "gusos.h"
#include "gusapp.h"
#include "guscal.h"
#include "guscards.h"
#include "gusdesk.h"
#include "guscalc.h"
#include "guswrite.h"
#include "gusnotes.h"
#include "gusplan.h"
#include "gusshow.h"
#include "gusterm.h"
#include "gussync.h"
#include "gusmaint.h"
#include "gusadmin.h"
#include "appparts.h"
#include "appman.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};

/* A new module is one more line here. Desk comes first; the view module
 * takes every file no other one wants. */
const GusModule *const gus_modules[] = {
    &desk_module,
    &write_module,
    &calc_module,
    &notes_module,
    &cards_module,
    &cal_module,
    &show_module,
    &plan_module,
    &term_module,
#ifdef GUS_FULL
    &archive_module,
#endif
    &sync_module,
    &view_module,
    &dump_module,
#ifdef GUS_FULL
    &journal_module,
    &migrate_module,
    &admin_module,
    &index_module,
#endif
    &help_module,
    &keys_module,
    &last_module
};

int main(int argc, char **argv)
{
    if (os_init(argc, argv) != GE_OK)
        return 1;
#ifdef GUS_SPLIT                /* tools/mk/dist.mk */
    app_parts_look();
#endif
    os_exit(app_main(argc, argv));
    return 0;
}

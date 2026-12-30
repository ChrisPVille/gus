/* nomods.c -- an empty table of modules, for the tests on DOS that are linked
 * with the objects of GUS.EXE and have none (OVLTESTS in tools/mk/ovl.mk). */
#include "gus.h"
#include "gusapp.h"

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &last_module };

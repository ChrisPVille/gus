/* appparts.h -- GUS for DOS with some of its modules left out (LT-7).
 *
 * In the release the overlays of a module are in a file of their own beside
 * GUS.EXE, and INSTALL copies those that the user wants:
 *
 *   CALC NOTES CARDS CAL PLAN SHOW TERM .OVL   the modules
 *   MATH.OVL      formulas and charts, for Calc and Show
 *   RECORDS.OVL   record files, for Cards, Cal and Plan
 *   TOOLS.OVL     packets, and gus dump, journal and migrate
 *   MORE.OVL      PDF files, and hyphenation
 *
 * GUS.EXE alone has Desk and Write. A call into a file that is not there ends
 * the program, so what is missing is found out at the start: its modules are not
 * in the list then, nor its commands. tools/mk/ovl.py has the same names. */
#ifndef APPPARTS_H
#define APPPARTS_H

#include "gusapp.h"

/* Looks for the files; only the GUS.EXE of a release does (src/main/main.c). */
void app_parts_look(void);
/* Whether a module is there. */
int app_module_there(const GusModule *m);

#endif

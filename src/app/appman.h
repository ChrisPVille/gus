/* appman.h -- the manual (TK-10): all topics of the help file as a book, made
 * for the print core. */
#ifndef APPMAN_H
#define APPMAN_H

#include "gusapp.h"
#include "gusprint.h"

/* gus help and gus keys. */
extern const GusModule help_module, keys_module;

typedef struct Manual Manual;

/* Reads the names and links of all topics and brings them into order. fixed:
 * for a printer with characters of one width. GE_NOTFOUND: no help file. */
int app_man_new(Manual **m, int fixed);
void app_man_free(Manual *m);
/* What pr_job_begin() wants; the flags are PR_JOB_TWO_PASS. */
void app_man_job(Manual *m, PrSource *src, const PrPage **page);

/* The commands help.print and help.export (appmanb.c). */
int app_man_command(u16 cmd, const TuiArg *arg);

/* The command app.about (appabout.c). Tests have another text filled in. */
int app_about(void);
void app_about_text(char *buf, u16 size);
extern void (*app_about_fill)(char *buf, u16 size);

#endif

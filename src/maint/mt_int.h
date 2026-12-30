/* mt_int.h -- inside src/maint. */
#ifndef MT_INT_H
#define MT_INT_H

#include "gusmaint.h"
#include "gusmem.h"
#include "tui_dlg.h"
#include "gusdoc.h"

/* A line on standard error: what and why (a status). Returns 1. */
int mt_complain(u16 fmt, const char *what, int status);
/* Ends a line as the system does. */
void mt_nl(IoWr *w);
/* The first name for a copy beside path that no file has: one of `letters` as
 * the third of its extension. GE_EXISTS if all are taken. */
int mt_beside(char *buf, u16 size, const char *path, const char *letters);
int mt_copy(const char *from, const char *to);

int mt_dump_index(const char *path, IoWr *w);
int mt_dump_dict(const char *path, IoWr *w);
int mt_dump_help(const char *path, IoWr *w);

#endif

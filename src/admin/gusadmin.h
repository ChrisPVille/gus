/* gusadmin.h -- gus admin: health checks (AD-7) and usage statistics (AD-8). */
#ifndef GUSADMIN_H
#define GUSADMIN_H

#include "gusapp.h"
#include "gusio.h"

extern const GusModule admin_module;

/* ---- checks ---- */
typedef struct AdCheck {
    IoWr *w;                    /* gets a line for each thing found */
    u8 repair;
    u16 percent;                /* room that a disk should have; 0: any */
    u32 min_kb;                 /* the same in KB */
    u16 files;                  /* looked at */
    u16 found, fixed;
    u16 failed;                 /* files that could not be looked at */
    char trash[GUS_PATH_MAX];   /* left out; set by ad_check() */
} AdCheck;
/* Checks the documents at path, a file or a directory with all below it. */
int ad_check(AdCheck *k, const char *path);
/* 1: the journal of this document has changes that its file lacks and that were
 * never saved; 0: no; or an error. */
int ad_unsaved(const char *path);

/* ---- statistics ----
 * Counted unless the setting "stats" is off, in memory and in
 * <config>/stats.txt, and nowhere else. No name, path or contents of a document
 * is ever noted. */
int ad_stats_on(void);
/* Turns them on or off, and sets the setting. */
int ad_stats_set(int on);
/* Counts from now on; GE_NOMEM. */
int ad_stats_start(void);
/* Forgets what was counted since it was last added to the file, and stops. */
void ad_stats_drop(void);
/* Adds what was counted to the file. */
int ad_stats_save(void);
/* Idle work: does that now and then, if something was counted. */
int ad_stats_idle(void *ctx);
extern u16 ad_stats_pause;
extern u32 ad_stats_every;      /* ms from one save to the next */
/* The report, as shown by the command stats.show and gus admin stats. */
int ad_stats_print(IoWr *w);
int ad_stats_reset(void);

#endif

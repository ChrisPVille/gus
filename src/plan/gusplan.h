/* gusplan.h -- Plan, the tasks of one person (PL-1 to PL-9, PL-11 to PL-13),
 * for the rest of the session. A plan is a record file (gusrec.h) with the
 * schema "plan"; the user's own is ~/gus/plan.grf. The lists of a plan (Home,
 * Office ...) are names in it, so one file has all tasks of a person. */
#ifndef GUSPLAN_H
#define GUSPLAN_H

#include "gusapp.h"

/* For the module table. open(NULL) shows the user's own plan. From its first
 * use in a session on Plan fills the tasks in Desk's home window. Reminders
 * are handed to the session (app_remind_set): they come without Plan. */
extern const GusModule plan_module;

#define PLAN_NO_DATE (-0x7FFFFFFFL)
#define PLAN_NORMAL 0
#define PLAN_HIGH 1
#define PLAN_LOW 2

typedef struct PlanTask {
    const char *title;          /* one line */
    const char *list, *tags;    /* tags separated by commas */
    const char *note;           /* may have several lines */
    const char *source;         /* what the task is about: the path of a
                                 * document or a link to a place in one
                                 * (gusapp.h), which "Go to Source" opens, or
                                 * any text */
    i32 due;                    /* days since 1970, or PLAN_NO_DATE */
    u8 prio;                    /* PLAN_NORMAL ... */
} PlanTask;

/* Adds a task to the user's own plan without showing anything: for other
 * modules (a mail to be answered, a line of a note). Texts may be NULL. If the
 * plan is open in a window the task appears there, and is saved with it;
 * otherwise the file is read and saved, which takes a second or two on the
 * CMMC-68 if it is long. id may be NULL. GE_LOCKED: another session has it. */
int plan_add(const PlanTask *t, u32 *id);

/* Calls fn for each task that is not done and due from day `from` to day `to`,
 * in no particular order. Reads the file if no window has it open, then some
 * 3,000 cycles a task: keep what it gives. No file is no error. */
typedef void (*PlanDueFn)(void *ctx, u32 id, const char *title, i32 due);
int plan_each_due(i32 from, i32 to, PlanDueFn fn, void *ctx);

/* Whether tasks of the user's own plan are done: state[i] for id[i]. */
#define PLAN_GONE 0             /* there is no such task */
#define PLAN_TODO 1
#define PLAN_DONE 2
int plan_states(const u32 *id, u8 *state, u16 n);
/* Marks one as done, as the user would do it, or as to be done again. Returns
 * its state now: a repeating one is to be done again at once. Else GE_, as
 * plan_add() has it. */
int plan_set_done(u32 id, int done);

/* Shows the user's own plan with this task highlighted; 0: any. */
int plan_show(u32 id);

#endif

/* appprint.h -- printing as background work (PR-14): the print queue of the
 * session.
 *
 * A module gives a job a source of its own -- a copy of the document, made with
 * tx_doc_copy(), or of its pages, with app_print_copy() -- and may let the user go on at once. From
 * then on the copy belongs to the queue: release(ctx) is called exactly once,
 * when the job has ended in whatever way, also if app_print_start() fails. It
 * must not depend on the document or its window, which may be closed by then.
 *
 * The queue prints one job after another, a line in each idle slice, shows the
 * page on the status line and gives the result to app_notify(): no box opens
 * and no key is taken. The command file.cancelprint ends the job at hand;
 * app.quit asks whether the rest shall be finished. */
#ifndef APPPRINT_H
#define APPPRINT_H

#include "gusapp.h"
#include "gusprint.h"

typedef struct AppPrint {
    const char *name;           /* of the document, for the messages */
    const char *path;           /* file to write, NULL: to the spooler; it is
                                 * removed if the job does not end well */
    const char *printer;        /* queue or device, NULL: the usual one */
    const PrDriver *drv;
    u16 from, to;               /* pages wanted, to = 0: all */
    u16 guess;                  /* pages, for the bar while the user waits; 0:
                                 * not known */
    u8 now;                     /* print at once with a progress box, ahead of
                                 * the queue: for a source that is no copy */
    /* What is printed: a source with its page, as for pr_job_begin() ... */
    PrSource src;
    const PrPage *page;
    void *user;                 /* for PrOut.user */
    int flags;                  /* PR_JOB_* */
    /* ... or, if step is not NULL, a job with its own way of making pages. They
     * work as pr_job_begin(), pr_job_step() and pr_job_pages(). */
    int (*begin)(void *ctx, const PrDriver *drv, IoWr *w);
    int (*step)(void *ctx, u16 units);
    u16 (*pages)(const void *ctx);

    void (*release)(void *ctx);
    void *ctx;
} AppPrint;

/* The structure, its strings and the page are copied. GE_OK: it is in the
 * queue (with `now`: printed). An error of a later step is told to the user by
 * the queue, one returned here is only told if `now` is set. */
int app_print_start(const AppPrint *p);
/* For a source that reads what the user goes on changing: takes all it gives
 * into a temporary file, drawings too, and has that printed (apptake.c); p is
 * as above, with src and page. release(ctx) is called before this returns, but
 * if there is no room for the file: then it prints at once, as with `now`. Not
 * for sections and pictures (PR_PARA_SECTION, _EPS). The user is told of every
 * error, also of one returned here. GE_CANCEL: he stopped it. */
int app_print_copy(const AppPrint *p);
/* Number of jobs that are not finished. */
int app_printing(void);
/* The name of job i, 0 being the one that is printed; "" if there is none. And
 * ending it, whichever it is (Desk's list of the queue). */
const char *app_print_name(int i);
void app_print_cancel_at(int i);
/* Ends the one that is being printed. What the spooler has got by then may
 * come out. */
void app_print_cancel(void);
/* Finishes all with a progress box. GE_CANCEL: the user stopped that, and the
 * jobs go on in the background. Else the first error, or GE_OK. */
int app_print_wait(void);

/* For the session: the start, and the end without a question. */
void app_print_init(void);
void app_print_drop(void);

#endif

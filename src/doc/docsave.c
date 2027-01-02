/* docsave.c -- writing documents: at once, or in two stages (DR-18): a save
 * point in the journal, and the file in slices of the idle time. Recovery
 * snapshots are written by the same slices. Formats: docs/formats/gj.md.
 *
 * What is written in slices is the state at one place of the journal. The
 * operations applied since then are kept in d->take, undone before a slice
 * and applied again after it. */
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

#define FAST_BYTES 8192U    /* formatted between two calls for progress */
#define SAVES_MAX 3         /* in a row without the file being complete: the
                             * next one completes it in the foreground */
#define AT_ONCE 8192U       /* a file of so many bytes may be written between
                             * two keys */
#define SIDE_AGAIN 250      /* operations until a recovery snapshot that was
                             * given up is tried again */

/* ---- what was applied since ---- */

/* The operations from number i on cannot be applied again: memory that was
 * free a moment ago is not. They become undone for good, as if the user had
 * done that, so that the model, the journal and the windows agree. A server must not do
 * that: others were told that they are there, and so they are, in the journal. It gives
 * the document up instead (doc_srv_lost()). */
static void take_lost(Doc *d, int i, int in)
{
    DocTake *t = d->take;
    int k, rc = GE_OK;
    u16 len = 0;
    u8 *buf = NULL;

    if (d->served) {
        d->read_only = 1;
        return;
    }
    for (k = t->n - 1; k >= i; k--) {
        if (rc == GE_OK)
            rc = doc_invert(d, t->data + t->at[k], t->len[k], in, &buf, &len);
        if (rc == GE_OK)
            rc = jr_append(&d->j, JR_OP, JRF_UNDO, d->rev + 1, d->clock,
                           d->author, buf, len);
        if (rc == GE_OK) {
            d->rev++;
            d->ops_since++;
            doc_notify(d, buf, len, DOC_FROM_UNDO);
        }
    }
    doc_undo_clear(d);
    if (rc != GE_OK)
        d->read_only = 1;           /* the journal still has it all */
}

/* Applies those from number i on, which were undone for a slice, again.
 * Without memory for that the job gives up its own. Returns 0 if some are
 * lost; then there is no d->take any more. */
static int take_again(Doc *d, int i, int in)
{
    DocTake *t = d->take;
    int rc;

    for (; t != NULL && i < t->n; i++) {
        rc = d->type->apply(d->model, t->data + t->at[i], t->len[i]);
        if (rc != GE_OK) {
            doc_job_drop(d);
            rc = d->type->apply(d->model, t->data + t->at[i], t->len[i]);
        }
        if (rc != GE_OK) {
            take_lost(d, i, in);
            mem_pfree(d->take);
            d->take = NULL;
            return 0;
        }
    }
    return 1;
}

/* Undoes the operations that were applied since the state being written. On
 * an error all that can be are applied again. */
static int take_back(Doc *d, int in)
{
    DocTake *t = d->take;
    u8 *buf;
    u16 len;
    int i, rc = GE_OK;

    if (t == NULL)
        return GE_OK;
    for (i = t->n; i > 0; i--) {
        len = 0;
        rc = doc_invert(d, t->data + t->at[i - 1], t->len[i - 1], in, &buf,
                        &len);
        if (rc == GE_OK)
            rc = d->type->apply(d->model, buf, len);
        if (rc != GE_OK) {
            (void)take_again(d, i, in);
            break;
        }
    }
    return rc;
}

void doc_take_add(Doc *d, const u8 *op, u16 n)
{
    DocTake *t = d->take;
    u16 at;

    if (t == NULL)
        return;
    if (t->n > 0 && d->type->join != NULL) {
        at = t->at[t->n - 1];
        if (d->type->join(t->data + at, &t->len[t->n - 1],
                          (u16)(TAKE_BYTES - at), op, n)) {
            t->used = (u16)((at + t->len[t->n - 1] + 1U) & ~1U);
            return;
        }
    }
    t->at[t->n] = t->used;
    t->len[t->n++] = n;
    memcpy(t->data + t->used, op, n);
    t->used = (u16)((t->used + n + 1U) & ~1U);
}

static int take_fits(const DocTake *t, u16 n)
{
    return t->n < TAKE_OPS && n <= TAKE_BYTES - t->used;
}

/* Starts collecting. GE_OK or GE_NOMEM. */
static int take_start(Doc *d)
{
    if (d->take == NULL)
        d->take = (DocTake *)mem_palloc(sizeof *d->take);
    if (d->take == NULL)
        return GE_NOMEM;
    d->take->n = 0;
    d->take->used = 0;
    return GE_OK;
}

static void take_free(Doc *d)
{
    mem_pfree(d->take);
    d->take = NULL;
}

/* Collects from the journal what came after the save point. GE_TOOBIG: it is
 * too much, or cannot be undone with the names as they are now. */
static int take_read(Doc *d)
{
    JrReader jr;
    JrEntry e;
    int rc = take_start(d);

    if (rc == GE_OK)
        rc = jr_write(&d->j);
    if (rc == GE_OK)
        rc = jr_rd_open(&jr, d->j.f, d->point, d->j.size);
    while (rc == GE_OK && (rc = jr_next(&jr, &e)) == GE_OK) {
        if (e.kind == JR_OP && take_fits(d->take, e.n))
            doc_take_add(d, e.data, e.n);
        else if (e.kind == JR_OP ||
                 (e.kind == JR_WORD && e.n > 0 && e.data[0] == 0 &&
                  d->take->n > 0))
            rc = GE_TOOBIG;
    }
    if (rc == GE_EOF)
        return GE_OK;
    /* What fits into d->take is read without more memory. */
    if (rc == GE_NOMEM && d->take != NULL)
        rc = GE_TOOBIG;
    take_free(d);
    return rc;
}

/* ---- files ---- */

int doc_side_path(const Doc *d, char *buf, u16 size)
{
    OsStat st;
    int rc = jr_alt_path(buf, size, d->jpath, 's');

    if (rc == GE_OK && os_names_83() &&
        (gus_stricmp(buf, d->path) == 0 ||
         (!d->side && os_stat(buf, &st) != GE_NOTFOUND)))
        rc = GE_EXISTS;
    return rc;
}

void doc_drop_side(Doc *d)
{
    char path[GUS_PATH_MAX];

    if (d->side && doc_side_path(d, path, sizeof path) == GE_OK)
        os_remove(path);
    d->side = 0;
}

/* The first letter of set whose name beside the document is not in use, or 0.
 * That of the document itself is, even if it has no file yet: the temporary
 * file of NOTES.TXT must not be NOTES.TXT. */
static char free_letter(const char *path, const char *jpath, const char *set)
{
    char buf[GUS_PATH_MAX];
    OsStat st;

    for (; *set; set++)
        if (jr_alt_path(buf, sizeof buf, jpath, *set) == GE_OK &&
            gus_stricmp(buf, path) != 0 &&
            os_stat(buf, &st) == GE_NOTFOUND)
            return *set;
    return 0;
}

int doc_letters(const char *path, const char *jpath, char *temp, char *back)
{
    *temp = 't';
    *back = 0;
    if (os_names_83()) {
        *temp = free_letter(path, jpath, DOC_TEMPS);
        *back = free_letter(path, jpath, DOC_BACKS);
    }
    return *temp ? GE_OK : GE_EXISTS;
}

int doc_temp_path(Doc *d, char *buf, u16 size)
{
    int rc = GE_OK;

    if (d->temp == 0)
        rc = doc_letters(d->path, d->jpath, &d->temp, &d->back);
    return rc == GE_OK ? jr_alt_path(buf, size, d->jpath, d->temp) : rc;
}

/* The file gets the permissions before its first byte: the document may be
 * private. A file system without permissions is no reason not to save. */
static OsFile open_out(const char *path, const char *like, int mode)
{
    OsFile f = os_open(path, OS_RDWR | OS_CREATE | mode);

    if (f >= 0)
        (void)os_copy_mode(like, path);
    return f;
}

static void set_rev(Doc *d, void *model, u32 rev)
{
    if (d->type->set_rev != NULL)
        d->type->set_rev(model, rev);
}

static void sum_get(IoWr *w, FileId *id)
{
    id->size = io_wr_tell(w);
    id->a = w->sum.a;
    id->b = w->sum.b;
}

/* Writes a model to an open file, all at once; describes what was written. */
static int write_model(Doc *d, OsFile f, FileId *id)
{
    IoWr w;
    int rc, rc2;

    io_wr_file(&w, f, doc_iobuf, sizeof doc_iobuf);
    io_wr_sum(&w, 1);
    rc = d->type->save(d->model, &w, os_names_83());
    io_wr_sum(&w, 0);
    rc2 = io_flush(&w);
    if (rc == GE_OK)
        rc = rc2;
    sum_get(&w, id);
    return rc;
}

/* Writes the model to the temporary file tmp, and to the disk. */
static int write_temp(Doc *d, const char *tmp, const char *like, FileId *id)
{
    OsFile f;
    int rc, rc2;

    set_rev(d, d->model, d->rev);
    f = open_out(tmp, like, OS_TRUNC);
    if (f < 0)
        return f;
    rc = write_model(d, f, id);
    if (rc == GE_OK)
        rc = os_sync(f);
    rc2 = os_close(f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK)
        os_remove(tmp);
    return rc;
}

void (*doc_power)(int place);

/* DOS: the same with the old file kept under another name until the new one
 * has its own. */
static int swap_files(const char *tmp, const char *path, const char *old)
{
    int rc = os_rename(path, old);

    if (rc != GE_OK)
        return rc;
    if (doc_power != NULL)
        doc_power(1);
    rc = os_rename(tmp, path);
    if (rc != GE_OK) {
        (void)os_rename(old, path);
        return rc;
    }
    if (doc_power != NULL)
        doc_power(2);
    (void)os_remove(old);           /* else the next opening does it */
    return GE_OK;
}

int doc_replace(const char *tmp, const char *path, const char *jpath,
                char back)
{
    char old[GUS_PATH_MAX];
    OsStat st;
    int rc;

    if (back != 0 && jr_alt_path(old, sizeof old, jpath, back) == GE_OK &&
        os_stat(path, &st) == GE_OK && os_stat(old, &st) == GE_NOTFOUND)
        rc = swap_files(tmp, path, old);
    else
        rc = os_rename(tmp, path);
    /* If the old file is gone the temporary one is the only copy. */
    if (rc != GE_OK && os_stat(path, &st) != GE_NOTFOUND)
        os_remove(tmp);
    /* DOS: someone reads the file just now. That is not another owner. */
    return rc == GE_LOCKED ? GE_PERM : rc;
}

/* ---- jobs ---- */

void doc_job_drop(Doc *d)
{
    char path[GUS_PATH_MAX];
    DocJob *job = d->job;
    int rc;

    if (job == NULL)
        return;
    if (job->begun && d->type->steps->end != NULL)
        d->type->steps->end(job->model, job->state, 0);
    if (job->f >= 0)
        os_close(job->f);
    if (job->kind == JOB_SIDE) {
        doc_drop_side(d);
    } else if (job->step > JS_OPEN) {
        rc = doc_temp_path(d, path, sizeof path);
        if (rc == GE_OK)
            os_remove(path);
    }
    d->job = NULL;
    mem_pfree(job);
}

void doc_stop_slices(Doc *d)
{
    doc_job_drop(d);
    take_free(d);
    doc_shrink_drop(d);
}

void doc_job_free(Doc *d)
{
    if (d->job != NULL && d->job->f >= 0)
        os_close(d->job->f);
    mem_pfree(d->job);
    d->job = NULL;
    take_free(d);
}

/* A job of a kind for the state at offset `at`, ops_since there, with the
 * revision rev. GE_NOMEM. */
static int job_start(Doc *d, int kind, u32 at, u32 ops, u32 rev)
{
    DocJob *job = (DocJob *)mem_palloc(sizeof *job);

    if (job == NULL)
        return GE_NOMEM;
    memset(job->state, 0, sizeof job->state);
    job->model = d->model;
    job->f = -1;
    job->at = at;
    job->ops = ops;
    job->rev = rev;
    job->kind = (u8)kind;
    job->step = JS_OPEN;
    job->begun = 0;
    d->job = job;
    return GE_OK;
}

static int job_open(Doc *d, DocJob *job)
{
    char path[GUS_PATH_MAX];
    int rc = job->kind == JOB_SIDE
                 ? doc_side_path(d, path, sizeof path)
                 : doc_temp_path(d, path, sizeof path);

    if (rc != GE_OK)
        return rc;
    /* The recovery snapshot is written over the last one, which spares the
     * disk the work of finding blocks. */
    job->f = open_out(path, d->stray ? d->jpath : d->path, job->kind == JOB_SIDE ? 0 : OS_TRUNC);
    if (job->f < 0)
        return job->f;
    if (job->kind == JOB_SIDE)
        d->side = 1;
    io_wr_file(&job->w, job->f, job->io, sizeof job->io);
    io_wr_sum(&job->w, 1);
    job->step = JS_STEP;
    return GE_BUSY;
}

/* Writes about `bytes` bytes of the state; with `all` until it is complete or
 * the user stops it. */
static int job_step(Doc *d, DocJob *job, u16 bytes, int all, int in)
{
    const DocSteps *st = d->type->steps;
    const int own = job->model == d->model;
    int rc = own ? take_back(d, in) : GE_OK;

    if (rc != GE_OK)
        return rc;                  /* and perhaps there is no job */
    if (!job->begun) {
        set_rev(d, job->model, job->rev);
        st->begin(job->model, job->state, os_names_83());
    }
    job->begun = 1;
    do {
        rc = st->step(job->model, job->state, &job->w, bytes);
        if (rc == GE_BUSY && io_wr_err(&job->w) != GE_OK)
            rc = io_wr_err(&job->w);
        if (rc == GE_BUSY && all &&
            doc_say(DOC_P_SAVE, io_wr_tell(&job->w),
                    d->file.size + d->file.size / 8))
            rc = GE_CANCEL;
    } while (all && rc == GE_BUSY);
    if (rc == GE_OK) {
        if (st->end != NULL)
            st->end(job->model, job->state, 1);
        job->begun = 0;
        io_wr_sum(&job->w, 0);
        rc = io_flush(&job->w);
        sum_get(&job->w, &job->id);
        job->step = JS_SYNC;
        if (rc == GE_OK)
            rc = GE_BUSY;
    }
    if (own && !take_again(d, 0, in))
        return GE_NOMEM;
    /* All is written: the model is not needed any more, and changes in many
     * places need not wait for the disk. */
    if (d->job != NULL && job->step == JS_SYNC)
        take_free(d);
    return d->job == NULL ? GE_NOMEM : rc;
}

/* The recovery snapshot is not forced to disk: if a crash leaves it
 * incomplete its checksum tells, and the operations are all in the journal. But
 * that of a document with Doc.made is the only copy of what it began with. */
static int side_done(Doc *d, DocJob *job, int rc)
{
    if (rc == GE_OK)
        rc = doc_put_state(d, JR_RECOVER, &job->id, job->at,
                           d->ops_since - job->ops);
    if (rc == GE_OK) {
        d->side_ops = job->ops;
        (void)jr_write(&d->j);
    }
    return rc;
}

static int job_sync(Doc *d, DocJob *job)
{
    int rc = job->kind == JOB_SIDE ? os_truncate(job->f, job->id.size)
                                   : GE_OK, rc2;

    if (rc == GE_OK && (job->kind != JOB_SIDE || d->made))
        rc = os_sync(job->f);
    rc2 = os_close(job->f);
    job->f = -1;
    if (rc == GE_OK)
        rc = rc2;
    if (job->kind == JOB_SIDE)
        return side_done(d, job, rc);
    job->step = JS_MARK;
    return rc == GE_OK ? GE_BUSY : rc;
}

/* The journal describes the new file before that takes the place of the old
 * one, which the journal still describes, too. */
static int job_mark(Doc *d, DocJob *job)
{
    u32 ops = d->ops_since - job->ops;
    u8 fresh = d->j.fresh;
    int rc;

    if (!lk_held(d, d->path, d->jpath))
        return GE_LOCKED;           /* it has another owner now */
    rc = doc_put_state(d, JR_SNAPSHOT, &job->id, job->at, ops);
    d->j.fresh = fresh;             /* this was not the user */
    if (rc == GE_OK)
        rc = jr_sync(&d->j);
    job->apart = ops > 0;
    job->mark = ops > 0 ? job->at : doc_journal_end(d);
    job->mark_ops = job->ops;
    job->step = JS_RENAME;
    return rc == GE_OK ? GE_BUSY : rc;
}

/* The file is that of the state at offset `at`, `ops` after the state of the
 * file before. */
static void now_on_disk(Doc *d, const FileId *id, u32 at, u32 ops, int apart)
{
    d->file = *id;
    d->snap_end = at;
    d->snap_apart = (u8)apart;
    d->ops_since -= ops;
    d->side_ops = 0;
    d->point = 0;
    d->again = d->overdue = d->stuck = d->point_timed = 0;
    d->save_err = GE_OK;
    d->nofile = 0;
    d->temp = d->back = 0;          /* the names are free again */
    doc_drop_side(d);
}

static int job_rename(Doc *d, DocJob *job)
{
    char tmp[GUS_PATH_MAX];
    int rc = doc_temp_path(d, tmp, sizeof tmp);

    if (rc == GE_OK)
        rc = doc_replace(tmp, d->path, d->jpath, d->back);
    /* There is no temporary file any more, or it has to stay. */
    job->step = JS_OPEN;
    if (rc != GE_OK)
        return rc;
    now_on_disk(d, &job->id, job->mark, job->mark_ops, job->apart);
    return GE_OK;
}

/* The next slice of the job. GE_BUSY: there is more. After anything else
 * there is no job; after GE_OK it is done. */
static int job_slice(Doc *d, int all, int in)
{
    DocJob *job = d->job;
    int rc;

    switch (job->step) {
    case JS_OPEN:
        rc = job_open(d, job);
        break;
    case JS_STEP:
        rc = job_step(d, job, (u16)(all ? FAST_BYTES : STEP_BYTES), all, in);
        break;
    case JS_SYNC:
        rc = job_sync(d, job);
        break;
    case JS_MARK:
        rc = job_mark(d, job);
        break;
    default:
        rc = job_rename(d, job);
        break;
    }
    if (rc == GE_BUSY)
        return rc;
    if (rc == GE_OK) {
        mem_pfree(d->job);
        d->job = NULL;
        take_free(d);
    } else {
        doc_job_drop(d);
    }
    return rc;
}

/* ---- the file of a save point ---- */

/* The rest of the job in the foreground. */
static int job_run(Doc *d, int in)
{
    int rc;

    do
        rc = job_slice(d, 1, in);
    while (rc == GE_BUSY);
    doc_say_end();
    return rc;
}

/* Notes how writing the file ended. */
static int file_done(Doc *d, int rc)
{
    if (rc == GE_OK || rc == GE_CANCEL || rc == GE_BUSY)
        return rc;
    d->save_err = rc;
    d->err_at = 0;
    doc_tell(d, DOC_T_FILE, rc);
    if (rc == GE_LOCKED) {
        /* The file is no longer ours to write. */
        d->point = 0;
        d->work = 0;
        take_free(d);
        doc_lose_saved(d);
    }
    return rc;
}

/* A job for the file as it was at the save point. GE_TOOBIG: what came later
 * is too much for d->take. */
static int file_start(Doc *d)
{
    int rc;

    if (!doc_modified(d)) {
        /* The model is what was saved, whatever happened between. */
        rc = take_start(d);
        return rc != GE_OK ? rc
                           : job_start(d, JOB_FILE, doc_journal_end(d),
                                       d->ops_since, d->rev);
    }
    if (d->take == NULL) {
        rc = take_read(d);
        if (rc != GE_OK)
            return rc;
    }
    return job_start(d, JOB_FILE, d->point, d->point_ops, d->point_rev);
}

/* Completes the file from a copy of the document, made as another session
 * would: from the old file and the journal. */
static int finish_copy(Doc *d)
{
    Doc *v = doc_alloc(d->type);
    u32 done = 0, stop;
    int rc;

    if (v == NULL)
        return GE_NOMEM;
    rc = jr_write(&d->j);
    if (rc == GE_OK)
        rc = doc_load_model(v, d->path, NULL);
    if (rc == GE_OK)
        rc = doc_replay(v, d->j.f, d->snap_end, d->point, d->point_ops,
                        DOC_P_SAVE, &done, &stop);
    if (rc == GE_OK)
        rc = job_start(d, JOB_FILE, d->point, d->point_ops, d->point_rev);
    if (rc == GE_OK) {
        d->job->model = v->model;
        rc = job_run(d, IN_FULL);
    }
    doc_say_end();
    doc_abandon(v);
    return rc;
}

int doc_finish(Doc *d)
{
    int rc = GE_OK;

    if (doc_busy)
        return GE_BUSY;
    if (d->point == 0)
        return GE_OK;
    if (d->read_only)                   /* take_lost(): the model is not what the journal */
        return GE_PERM;                 /* says; the next opening completes the file */
    if (d->job != NULL && d->job->kind == JOB_SIDE)
        doc_stop_slices(d);
    if (d->job == NULL)
        rc = file_start(d);
    if (rc == GE_NOMEM && !doc_modified(d))
        return doc_save(d);         /* which needs none */
    if (rc == GE_TOOBIG)
        rc = finish_copy(d);
    else if (rc == GE_OK)
        rc = job_run(d, IN_FULL);
    doc_op_shrink();
    return file_done(d, rc);
}

int doc_finish_all(void)
{
    Doc *d;
    int rc, first = GE_OK;

    for (d = doc_list; d != NULL; d = d->next) {
        rc = doc_finish(d);
        if (first == GE_OK)
            first = rc;
    }
    return first;
}

void doc_take_room(Doc *d, u16 n, int in)
{
    if (d->take == NULL || take_fits(d->take, n))
        return;
    if (d->job != NULL && d->job->kind == JOB_FILE && !d->leisure) {
        (void)file_done(d, job_run(d, in));
    } else if (d->job != NULL && d->job->kind == JOB_FILE) {
        doc_job_drop(d);        /* nobody asked for it: nobody waits for it */
    } else if (d->job != NULL) {
        doc_job_drop(d);
        d->side_ops = d->ops_since + (d->made ? 0 : SIDE_AGAIN) -
                      doc_side_ops;
    }
    /* If that failed the file is completed when the document is unmodified
     * again, saved or closed. */
    take_free(d);
}

int doc_saving(const Doc *d)
{
    return d->point != 0;
}

int doc_save_error(const Doc *d)
{
    return d->save_err;
}

/* ---- idle work ---- */

void doc_side_begin(Doc *d)
{
    char path[GUS_PATH_MAX];
    FileId id;
    OsFile f;
    int rc, rc2;

    d->side_ops = d->ops_since;         /* on an error: not at every tick */
    /* Never written over: see side_done. */
    if (d->made && d->side)
        return;
    if (d->type->steps != NULL && take_start(d) == GE_OK) {
        if (job_start(d, JOB_SIDE, doc_journal_end(d), d->ops_since,
                      d->rev) == GE_OK) {
            d->work = 1;
            return;
        }
        take_free(d);
    }
    if (doc_side_path(d, path, sizeof path) != GE_OK)
        return;
    set_rev(d, d->model, d->rev);
    f = open_out(path, d->stray ? d->jpath : d->path, 0);
    if (f < 0)
        return;
    d->side = 1;
    rc = write_model(d, f, &id);
    if (rc == GE_OK)
        rc = os_truncate(f, id.size);
    if (rc == GE_OK && d->made)
        rc = os_sync(f);
    rc2 = os_close(f);
    if (rc != GE_OK || rc2 != GE_OK)
        doc_drop_side(d);
    else if (doc_put_state(d, JR_RECOVER, &id, 0, 0) == GE_OK)
        (void)jr_write(&d->j);
}

/* One slice of the smaller journal, if it is time for that. */
static int shrink_slice(Doc *d)
{
    int rc;

    if (doc_modified(d) || (d->shrink == NULL && !doc_shrink_due(d)))
        return 0;
    rc = doc_shrink_slice(d, 0);
    if (rc != GE_BUSY)
        d->shrunk = 1;
    return rc == GE_BUSY;
}

/* Whether the user types in none of the documents. */
static int all_paused(const Doc *d)
{
    const Doc *x;

    if (d->served)
        return 1;                       /* the server knows when to call */
    if (!d->paused)
        return 0;
    for (x = doc_list; x != NULL; x = x->next)
        if (x->j.f >= 0 && (x->j.fresh || (x->ticking && !x->paused)))
            return 0;
    return 1;
}

int doc_slice(Doc *d)
{
    int paused = all_paused(d), rc;

    if (doc_busy || d->lists || d->read_only)
        return 0;
    /* What cannot be split (creating, forcing to disk, renaming) takes up to
     * a quarter of a second: not between two keys, unless it is overdue. */
    if (!paused && !d->overdue && d->job != NULL && d->job->step != JS_STEP)
        return 0;
    /* The user has to leave some time in the end, and if he goes on in many
     * places it gets worse with every one. */
    if (!paused && (d->point == 0 || (!d->overdue &&
                    (d->take == NULL || d->take->n <= TAKE_OPS / 2))))
        return 0;
    if (d->point != 0 && d->job == NULL) {
        if (d->save_err != GE_OK || (d->stuck && doc_modified(d)))
            return 0;
        rc = file_start(d);
        d->stuck = rc == GE_TOOBIG;
        if (rc != GE_OK && rc != GE_TOOBIG)
            (void)file_done(d, rc);
        return rc == GE_OK;
    }
    if (d->job != NULL) {
        rc = d->job->kind == JOB_FILE ? file_done(d, job_slice(d, 0,
                                                               IN_FULL))
                                      : job_slice(d, 0, IN_FULL);
        if (rc != GE_BUSY && d->job == NULL && d->point == 0)
            take_free(d);
        return rc == GE_BUSY || (rc == GE_OK && !d->shrunk);
    }
    rc = shrink_slice(d);
    d->work = (u8)rc;
    return rc;
}

/* ---- saving at once ---- */

static void mark_saved(Doc *d)
{
    d->save_pos = d->undo_pos;
    d->brk = 1;
}

/* Takes the lock of path, where the document is to be written. */
static int lock_for_save(Doc *d, const char *path, const char *jpath,
                         LkGot *got)
{
    OsStat st;
    int rc = os_stat(path, &st);

    if (rc == GE_OK && (st.is_dir || st.read_only))
        return GE_PERM;
    return lk_take(path, jpath, d->type->name, rc == GE_OK ? &st : NULL, got);
}

/* Fills the empty journal d->j: author, this session's entries
 * from the old journal (so that undo goes on working) and a SNAPSHOT.
 * *moved is the new offset of the first copied entry. */
static int fill_new_journal(Doc *d, OsFile old, u32 old_size,
                            const FileId *id, u32 *moved)
{
    int rc = doc_put_author(d, d->author != 0 ? d->author : 1);

    if (rc == GE_OK)
        rc = jr_write(&d->j);
    *moved = d->j.size;
    if (rc == GE_OK && old >= 0) {
        rc = jr_copy(old, d->sess_start, old_size, d->j.f);
        d->j.size += old_size - d->sess_start;
    }
    if (rc == GE_OK)
        rc = doc_put_snapshot(d, id);
    if (rc == GE_OK)
        rc = jr_sync(&d->j);
    return rc;
}

/* What the fields of a Doc say about the file on disk. */
typedef struct Disk {
    u32 snap_end, ops_since, side_ops, point, point_ops;
    u8 apart;
} Disk;

static void disk_get(const Doc *d, Disk *k)
{
    k->snap_end = d->snap_end;
    k->ops_since = d->ops_since;
    k->side_ops = d->side_ops;
    k->point = d->point;
    k->point_ops = d->point_ops;
    k->apart = d->snap_apart;
}

static void disk_set(Doc *d, const Disk *k)
{
    d->snap_end = k->snap_end;
    d->ops_since = k->ops_since;
    d->side_ops = k->side_ops;
    d->point = k->point;
    d->point_ops = k->point_ops;
    d->snap_apart = k->apart;
}

/* Starts the journal jpath, which came with the lock got, for a document just
 * written to its new path, and finishes the old one. On an error the old one
 * stays in use; got is still to be undone. */
static int move_journal(Doc *d, const char *jpath, LkGot *got,
                        const FileId *id)
{
    OsFile old, fresh;
    u32 old_size, moved;
    Disk was, now;
    int rc = doc_undo_init(d);

    if (rc == GE_OK)
        rc = jr_write(&d->j);
    if (rc != GE_OK)
        return rc;
    disk_get(d, &was);
    old = d->j.f;
    old_size = d->j.size;
    if (got->f < 0) {
        rc = jr_create(&d->j, jpath, d->type->name, OS_TRUNC);
    } else {
        d->j.f = got->f;
        got->f = -1;
        rc = jr_restart(&d->j, d->type->name, &got->info);
    }
    if (rc == GE_OK)
        rc = fill_new_journal(d, old, old_size, id, &moved);
    fresh = d->j.f;
    if (rc != GE_OK) {
        if (fresh != old)
            jr_drop(&d->j, jpath);
        d->j.f = old;
        d->j.size = old_size;
        disk_set(d, &was);
        return rc;
    }
    d->point = 0;
    if (old >= 0) {
        u32 new_size = d->j.size;

        disk_get(d, &now);
        doc_undo_shift(d, d->sess_start, moved);
        /* The old file stays as last saved: its journal loses the work that
         * now lives in the new document. */
        d->j.f = old;
        d->j.size = old_size;
        disk_set(d, &was);
        doc_finish_journal(d, 1);
        d->j.f = fresh;
        d->j.size = new_size;
        disk_set(d, &now);
    }
    d->sess_start = moved;
    d->shrunk = 1;
    d->later = 0;
    return GE_OK;
}

/* Appends an entry without contents, but that a POINT on DOS tells the names
 * of the two files of the save that it begins: they were free, so what bears
 * them later is not the user's. */
static int put_entry(Doc *d, int kind)
{
    u8 b[2];
    u16 n = 0;

    if (kind == JR_POINT && os_names_83() && d->temp != 0) {
        b[0] = (u8)d->temp;
        b[1] = (u8)d->back;
        n = 2;
    }
    return jr_append(&d->j, kind, 0, d->rev, d->clock, d->author, b, n);
}

/* Whether the document may be written to its file. */
static int may_save(const Doc *d)
{
    if (doc_busy)
        return GE_BUSY;
    if (d->read_only)
        return GE_PERM;
    return *doc_path(d) == '\0' ? GE_NOTFOUND     /* untitled: doc_save_as */
                              : GE_OK;
}

int doc_save(Doc *d)
{
    static LkGot got;
    char tmp[GUS_PATH_MAX];
    FileId id;
    int rc, again, marked, jrc = GE_OK;

    rc = may_save(d);
    if (rc != GE_OK)
        return rc;
    doc_stop_slices(d);
    /* Someone may have removed our lock (on Unix: the journal). If the
     * document is free, take it again; if it has a new owner, his work must
     * not be overwritten. */
    again = d->locked && !lk_held(d, d->path, d->jpath);
    if (again) {
        rc = lock_for_save(d, d->path, d->jpath, &got);
        if (rc != GE_OK)
            return rc;
    }
    marked = !again && d->j.f >= 0 && !d->later;
    rc = doc_temp_path(d, tmp, sizeof tmp);
    if (rc == GE_OK)
        rc = write_temp(d, tmp, d->path, &id);
    if (rc == GE_OK && marked) {
        /* First the journal, as in job_mark, with a save point in case the
         * power fails before the file has its name. If the journal cannot be
         * written the document is saved, but its history is not. */
        if (!d->nofile)
            jrc = put_entry(d, JR_POINT);
        if (jrc == GE_OK)
            jrc = doc_put_state(d, JR_SNAPSHOT, &id, 0, 0);
        if (jrc == GE_OK)
            jrc = jr_sync(&d->j);
        /* For a server it is the other way round: with a file that the journal does
         * not know all copies of the clients would be unknown, and the journal has
         * all that the old file lacks. */
        if (jrc != GE_OK && d->served) {
            (void)os_remove(tmp);
            return jrc;
        }
    }
    if (rc == GE_OK)
        rc = doc_replace(tmp, d->path, d->jpath, d->back);
    if (rc != GE_OK) {
        if (again)
            lk_undo(d->path, d->jpath, &got);
        return rc;
    }
    now_on_disk(d, &id, again ? d->snap_end : doc_journal_end(d),
                again ? 0 : d->ops_since, again ? d->snap_apart : 0);
    mark_saved(d);
    rc = jrc;
    if (again && got.f >= 0) {
        rc = move_journal(d, d->jpath, &got, &id);
        if (rc != GE_OK)
            lk_undo(d->path, d->jpath, &got);
    } else if (again && d->j.f >= 0 && !d->later) {
        rc = doc_put_snapshot(d, &id);
        if (rc == GE_OK)
            rc = jr_sync(&d->j);
    }
    if (again && rc == GE_OK)
        doc_set_locked(d, &got);
    return rc;
}

/* ---- saving in two stages ---- */

/* Whether the document can be saved by a save point. Takes the memory for
 * writing the file, so that slices need none. */
static int can_stage(Doc *d)
{
    if (d->type->steps == NULL || d->batch || !d->locked || d->nofile ||
        (d->j.f < 0 && !d->later) || !lk_held(d, d->path, d->jpath) ||
        doc_need_journal(d) != GE_OK)
        return 0;
    /* A file that only waits for its name gets it now. */
    if (d->job != NULL && d->job->step == JS_RENAME)
        (void)file_done(d, job_slice(d, 0, IN_FULL));
    doc_stop_slices(d);
    if (take_start(d) != GE_OK)
        return 0;
    if (job_start(d, JOB_FILE, 0, 0, 0) == GE_OK)
        return 1;
    take_free(d);
    return 0;
}

static int put_label(Doc *d, const char *label)
{
    u8 b[1 + DOC_LABEL_MAX];
    u16 n = (u16)GUS_MIN(strlen(label), DOC_LABEL_MAX - 1);

    b[0] = (u8)n;                       /* a varint: it is below 128 */
    memcpy(b + 1, label, n);
    return jr_append(&d->j, JR_NAME, 0, d->rev, d->clock, d->author, b,
                     (u16)(n + 1));
}

/* Writes the save point, if can_stage has said that this is possible. label:
 * NULL or a comment. */
static int put_point(Doc *d, const char *label)
{
    DocJob *job = d->job;
    int rc = label != NULL ? put_label(d, label) : GE_OK;

    if (rc == GE_OK && d->temp == 0)
        rc = doc_letters(d->path, d->jpath, &d->temp, &d->back);
    if (rc == GE_OK)
        rc = put_entry(d, JR_POINT);
    if (rc == GE_OK)
        rc = jr_sync(&d->j);
    if (rc != GE_OK) {
        doc_stop_slices(d);
        return rc;
    }
    d->names_done = 0;
    d->point = job->at = doc_journal_end(d);
    d->point_ops = job->ops = d->ops_since;
    d->point_rev = job->rev = d->rev;
    d->save_err = GE_OK;
    d->stuck = 0;
    d->work = 1;
    d->j.fresh = 1;                 /* the pause has to begin yet */
    mark_saved(d);
    if (d->again <= SAVES_MAX)
        d->again++;
    if (d->again > SAVES_MAX && !d->leisure)
        (void)doc_finish(d);
    return GE_OK;
}

int doc_save_begin(Doc *d)
{
    int rc = may_save(d);

    if (rc != GE_OK)
        return rc;
    d->leisure = 0;
    /* A journal that takes no more is no reason not to save. */
    if (can_stage(d) && put_point(d, NULL) == GE_OK)
        return GE_OK;
    return doc_save(d);
}

int doc_save_auto(Doc *d)
{
    int rc = may_save(d);

    if (rc != GE_OK || !doc_modified(d))
        return rc;
    if (d->job != NULL && d->job->kind == JOB_FILE)
        return GE_BUSY;
    d->leisure = 1;
    if (can_stage(d)) {
        rc = put_point(d, NULL);
        if (rc == GE_OK)
            return rc;
    } else {
        rc = GE_NOMEM;
    }
    /* Without a save point all of it is written here and now. */
    if (!d->nofile && d->file.size > AT_ONCE && d->type->steps != NULL &&
        lk_held(d, d->path, d->jpath))
        return rc;
    return doc_save(d);
}

int doc_save_version(Doc *d, const char *label)
{
    int rc = may_save(d);

    if (rc != GE_OK)
        return rc;
    d->leisure = 0;
    if (doc_modified(d) || d->nofile || d->point != 0) {
        if (can_stage(d) && put_point(d, label) == GE_OK)
            return GE_OK;
        rc = doc_save(d);
    }
    if (rc == GE_OK)
        rc = doc_need_journal(d);
    if (rc != GE_OK || d->j.f < 0)
        return rc != GE_OK ? rc : GE_UNSUPPORTED;
    /* The SNAPSHOT comes last, as doc_open likes it. */
    rc = put_label(d, label);
    if (rc == GE_OK)
        rc = put_entry(d, JR_POINT);
    if (rc == GE_OK)
        rc = doc_put_snapshot(d, &d->file);
    return rc == GE_OK ? jr_sync(&d->j) : rc;
}

int doc_save_as(Doc *d, const char *path)
{
    static LkGot got;
    char jpath[GUS_PATH_MAX], tmp[GUS_PATH_MAX], temp, back;
    OsStat st;
    FileId id;
    int rc;

    if (doc_busy)
        return GE_BUSY;
    if (d->served)
        return GE_PERM;
    if (path == NULL || *path == '\0')
        return GE_RANGE;
    if (strlen(path) >= sizeof d->path)
        return GE_TOOBIG;
    rc = os_path_sidecar(jpath, sizeof jpath, path, 'j');
    if (rc != GE_OK)
        return rc;
    if (d->locked && lk_held(d, path, jpath))
        return doc_save(d);
    if (!d->batch)
        rc = lock_for_save(d, path, jpath, &got);
    else if (os_stat(path, &st) == GE_OK && (st.is_dir || st.read_only))
        rc = GE_PERM;
    if (rc != GE_OK)
        return rc;
    /* The old file is completed. If it cannot be, its journal keeps the save
     * point until it is opened again. */
    (void)doc_finish(d);
    doc_stop_slices(d);
    rc = doc_letters(path, jpath, &temp, &back);
    if (rc == GE_OK)
        rc = jr_alt_path(tmp, sizeof tmp, jpath, temp);
    if (rc == GE_OK)
        rc = write_temp(d, tmp, path, &id);
    if (rc == GE_OK)
        rc = doc_replace(tmp, path, jpath, back);
    if (rc == GE_OK && !d->batch)
        rc = move_journal(d, jpath, &got, &id);
    if (rc != GE_OK) {
        if (!d->batch)
            lk_undo(path, jpath, &got);
        return rc;
    }
    doc_unlock(d);
    gus_strlcpy(d->path, path, sizeof d->path);
    gus_strlcpy(d->jpath, jpath, sizeof d->jpath);
    d->stray = d->made = 0;
    d->temp = d->back = 0;
    if (!d->batch) {
        doc_set_locked(d, &got);
        d->file = id;
    }
    d->read_only = 0;
    d->nofile = 0;
    d->save_err = GE_OK;
    mark_saved(d);
    return GE_OK;
}

int doc_write(Doc *d, IoWr *w, int crlf)
{
    int rc = d->type->save(d->model, w, crlf);

    return rc != GE_OK ? rc : io_wr_err(w);
}

/* ---- closing ---- */

/* Brings the model back to the save point. */
static int back_to_point(Doc *d)
{
    int rc;

    if (!doc_modified(d))
        return GE_OK;
    if (d->take == NULL)
        rc = take_read(d);
    else
        rc = GE_OK;
    if (rc == GE_OK)
        rc = take_back(d, IN_FULL);
    else
        rc = doc_go_back(d, &d->j, d->point, d->j.size, 0);
    return rc;
}

void doc_settle_point(Doc *d, int drop)
{
    int rc, cut;

    if (!drop || d->ops_since == d->point_ops) {
        (void)doc_finish(d);
        return;
    }
    /* What was not saved goes first, so that nothing brings it back. */
    if (d->job != NULL && d->job->step == JS_RENAME)
        (void)file_done(d, job_slice(d, 0, IN_FULL));
    if (d->point == 0)
        return;
    rc = jr_write(&d->j);
    if (rc == GE_OK)
        rc = back_to_point(d);
    doc_stop_slices(d);
    cut = jr_cut(&d->j, d->point);
    if (cut == GE_OK)
        d->ops_since = d->point_ops;
    d->rev = d->point_rev;
    mark_saved(d);
    /* Otherwise the next opening completes it. */
    if (rc == GE_OK && cut == GE_OK)
        (void)doc_finish(d);
    else if (rc == GE_OK && doc_save(d) == GE_OK)
        jr_drop(&d->j, d->jpath);   /* its history would bring them back */
}

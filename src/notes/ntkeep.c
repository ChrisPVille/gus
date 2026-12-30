/* ntkeep.c -- notes that were left while their files are not yet complete.
 *
 * Leaving a note saves it, which takes a moment: from then on the note is
 * safe in its journal, and the document service writes the file in idle time
 * (DR-18). Until it has done so the document stays open here. Coming back to
 * the note takes the document from here again, with its undo; whatever needs
 * the file or the lock ends the waiting with nt_keep_end().
 *
 * And what makes going down the list faster: the system is asked for the
 * files of the next note before the user gets there. */
#include "nt_int.h"
#include "wr_int.h"             /* wr_reason */
#include "gusres.h"
#include <string.h>

#define TICK_MS 240             /* between looks at the journal */

/* ================= following a save ================= */

/* The name of the document's file if it is in the notebook shown, or NULL. */
static const char *name_in_book(const Notes *n, const Doc *d)
{
    const char *path = doc_path(d), *name = os_path_base(path);
    const size_t len = strlen(n->book.dir);

    return (size_t)(name - path) == len + 1 &&
           strncmp(path, n->book.dir, len) == 0 ? name : NULL;
}

void nt_save_watch(Notes *n, const Doc *d, NtSave *s)
{
    const int now = doc_saving(d), err = doc_save_error(d);
    const char *name = name_in_book(n, d);
    char title[NT_TITLE];

    if (s->on != now)
        n->due = 1;
    if (s->on && !now && name != NULL) {
        if (err == GE_OK)
            nt_complete(&n->book, name, 1);
        else
            nt_reread(&n->book, name);      /* it is someone else's now */
        nt_list_changed(n);
    }
    s->on = (u8)now;
    if (err != GE_OK && err != s->err) {
        title[0] = 0;
        if (name != NULL)
            nt_str(&n->book, nt_id_of(&n->book, name), NT_S_TITLE, title,
                   sizeof title);
        tui_status_msgf(tui_str(err == GE_LOCKED ? STR_WR_TAKEN
                                                 : STR_WR_LATER),
                        title[0] ? title : os_path_base(doc_path(d)),
                        nt_reason(err));
        scr_bell();
    }
    s->err = (i8)err;
}

/* ================= the notes that were left ================= */

static void take_out(Notes *n, int i)
{
    n->nkept--;
    for (; i < n->nkept; i++)
        n->kept[i] = n->kept[i + 1];
}

/* Completes the file and closes the document. */
static void end_one(Notes *n, int i)
{
    NtKept k = n->kept[i];
    const char *name;

    take_out(n, i);
    /* If that cannot be done its journal has the note, and the next opening
     * completes the file. */
    (void)doc_finish(k.doc);
    nt_save_watch(n, k.doc, &k.save);
    name = name_in_book(n, k.doc);
    if (doc_saving(k.doc) && name != NULL)
        nt_complete(&n->book, name, 0);
    doc_close(k.doc);
}

void nt_keep(Notes *n, Doc *d)
{
    NtKept *k;

    if (n->nkept == NT_KEPT)
        end_one(n, 0);
    k = &n->kept[n->nkept++];
    k->doc = d;
    k->save = n->save;
    k->tick_at = os_ticks();
}

Doc *nt_keep_take(Notes *n, const char *path, NtSave *save)
{
    const char *p;
    Doc *d;
    int i;

    for (i = 0; i < n->nkept; i++) {
        d = n->kept[i].doc;
        p = doc_path(d);
        if ((os_names_83() ? gus_stricmp(p, path) : strcmp(p, path)) != 0)
            continue;
        *save = n->kept[i].save;
        take_out(n, i);
        return d;
    }
    return NULL;
}

void nt_keep_end(Notes *n)
{
    while (n->nkept > 0)
        end_one(n, 0);
}

int nt_keep_idle(Notes *n)
{
    const u32 now = os_ticks();
    NtKept *k;
    int i;

    for (i = 0; i < n->nkept; i++) {
        k = &n->kept[i];
        if (now - k->tick_at >= TICK_MS) {
            k->tick_at = now;
            doc_tick(k->doc, now);
        }
        if (doc_idle(k->doc) && doc_saving(k->doc))
            return 1;
        nt_save_watch(n, k->doc, &k->save);
        if (!doc_saving(k->doc)) {
            doc_close(k->doc);
            take_out(n, i);
            return 1;
        }
    }
    return 0;
}

/* ================= the next note ================= */

/* Each step is one call of the system. In a directory of 500 notes it takes
 * 0.3 to 0.4 M cycles to find a name, or to find out that there is none, and
 * the file has to come from the disk. All this it remembers. */
int nt_ahead(Notes *n)
{
    char path[GUS_PATH_MAX], journal[GUS_PATH_MAX];
    const i32 row = (i32)n->cur + n->dir;
    const u16 id = row >= 0 ? nt_row(&n->book, (u16)row) : NT_NONE;
    OsStat st;
    OsFile f;

    if (id == NT_NONE || nt_path(&n->book, id, path, sizeof path) != GE_OK) {
        n->ahead = 0;
        return 0;
    }
    switch (n->ahead++) {
    case 1:
        if (os_path_sidecar(journal, sizeof journal, path, 'j') == GE_OK)
            (void)os_stat(journal, &st);
        return 1;
    case 2:
        (void)os_stat(path, &st);
        return 1;
    }
    n->ahead = 0;
    if (nt_book_busy(&n->book))
        return 0;               /* its buffer is in use */
    f = os_open(path, OS_RD | OS_PLAIN);
    if (f >= 0) {
        (void)os_read(f, n->book.buf, NT_BUF);
        os_close(f);
    }
    return 0;
}

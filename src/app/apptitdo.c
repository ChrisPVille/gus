/* apptitdo.c -- giving a document another title: a change like any other, which
 * can be undone and is in its history. The file keeps its name. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "app_int.h"
#include "gustext.h"
#include "gusedit.h"
#include "gusrec.h"
#include "ca_int.h"
#include "sh_int.h"
#include "gusres.h"
#include "gusmem.h"
#include <string.h>

/* The headers of these modules do not go together. */
extern const DocType cd_type, cl_type, pl_type;

static int is_ext(const char *a, const char *b)
{
    return a != NULL && gus_stricmp(a, b) == 0;
}

void app_doc_title(Doc *d, char *buf, u16 size)
{
    const char *ext = doc_type(d)->ext, *s = NULL;

    buf[0] = 0;
    if (is_ext(ext, "gw") || is_ext(ext, "gs"))
        s = tx_prop_get((const TxDoc *)doc_model(d), "title");
    else if (is_ext(ext, "gc"))
        s = ca_prop((const CaBook *)doc_model(d), CA_BOOK, "title");
    else if (is_ext(ext, "grf"))
        rec_prop((const RecSet *)doc_model(d), "title", buf, size);
    if (s != NULL)
        gus_strlcpy(buf, s, size);
}

int app_doc_title_set(Doc *d, const char *title)
{
    union Change {
        u8 op[2 * APP_TITLE_MAX + 40];
        CaEdit e;
    } *u;
    const char *ext = doc_type(d)->ext;
    char old[APP_TITLE_MAX];
    int r;

    app_doc_title(d, old, sizeof old);
    if (strcmp(old, title) == 0)
        return GE_OK;
    if (strlen(title) >= APP_TITLE_MAX || strchr(title, '\n') != NULL)
        return GE_TOOBIG;
    u = (union Change *)mem_palloc(sizeof *u);
    if (u == NULL)
        return GE_NOMEM;
    doc_undo_break(d);
    if (is_ext(ext, "gw") || is_ext(ext, "gs")) {
        r = doc_apply(d, u->op, tx_op_prop(u->op, sizeof u->op, "title", title),
                      0);
    } else if (is_ext(ext, "gc")) {
        ca_begin(&u->e, d);
        ca_set_prop(&u->e, CA_BOOK, "title", *title ? title : NULL);
        r = ca_end(&u->e);
    } else if (is_ext(ext, "grf")) {
        r = rec_prop_set(d, "title", title, 0);
    } else {
        r = GE_UNSUPPORTED;
    }
    doc_undo_break(d);
    mem_pfree(u);
    return r;
}

int app_doc_title_ask(Doc *d)
{
    char title[APP_TITLE_MAX];
    int r;

    app_doc_title(d, title, sizeof title);
    if (tui_prompt(tui_str(STR_TITLE_TITLE), tui_str(STR_TITLE_LABEL), title,
                   sizeof title) != IDOK)
        return GE_CANCEL;
    r = app_doc_title_set(d, title);
    if (r != GE_OK)
        tui_error(tui_str(STR_TITLE_CANNOT), r);
    return r;
}

const DocType *app_doc_type(const char *path)
{
    const char *ext = os_path_ext(path);
    char schema[REC_NAME_MAX];

    if (is_ext(ext, "gw"))
        return &ed_doctype_write;
    if (is_ext(ext, "gs"))
        return &sh_doctype;
    if (is_ext(ext, "gc"))
        return &ca_doctype;
    if (!is_ext(ext, "grf") ||
        rec_file_schema(path, schema, sizeof schema) != GE_OK)
        return NULL;
    return strcmp(schema, "cards") == 0 ? &cd_type
         : strcmp(schema, "cal") == 0 ? &cl_type
         : strcmp(schema, "plan") == 0 ? &pl_type : NULL;
}

int app_title_set(const char *path, const char *title)
{
    const DocType *type = app_doc_type(path);
    const GusModule *m = app_module_for(path);
    DocOpenInfo info;
    Doc *d;
    int r;

    if (type == NULL || m == NULL)
        return GE_UNSUPPORTED;
    r = app_module_use(m);
    if (r != GE_OK)
        return r;
    memset(&info, 0, sizeof info);
    r = doc_open(&d, type, path, 0, &info);
    if (r != GE_OK)
        return r;
    /* Work of a crashed session is not saved behind the user's back. */
    if (info.recovered_ops > 0)
        r = GE_BUSY;
    else if (info.read_only)
        r = info.locked_by_other ? GE_LOCKED : GE_PERM;
    else
        r = app_doc_title_set(d, title);
    if (r == GE_OK && doc_modified(d)) {
        r = doc_save(d);
        if (r != GE_OK)
            doc_discard(d);
    }
    doc_close(d);
    return r;
}

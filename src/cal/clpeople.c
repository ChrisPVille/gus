/* clpeople.c -- who takes part in an event, and what they have answered
 * (CL-11). People come from Cards, groups as all who are in them. Sending an
 * invitation and getting the answers will be Post's work: here an invitation is
 * written to a file, and the answer is one that is imported. */
#include "cal_int.h"
#include "guscards.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

#define WHO 160

/* The user's own address; 0 also without Cards. */
static int my_mail(char *me, u16 size)
{
    return app_module("cards") != NULL && cards_me(CARDS_EMAIL, me, size);
}

int cl_is_me(const char *organizer)
{
    char me[120], name[80], mail[120];

    cl_person_split(organizer, name, sizeof name, mail, sizeof mail);
    return my_mail(me, sizeof me) && gus_stricmp(me, mail) == 0;
}

/* ================= the field ================= */

int cl_person(const char *text, int i, int *state, char *who, u16 size)
{
    u16 n;

    for (; i > 0 && text != NULL; i--) {
        text = strchr(text, '\n');
        if (text != NULL)
            text++;
    }
    if (text == NULL || text[0] == 0 || text[1] == 0)
        return 0;
    if (state != NULL)
        *state = text[0];
    for (n = 0, text += 2; text[n] && text[n] != '\n' && n + 1U < size; n++)
        who[n] = text[n];
    who[n] = 0;
    return 1;
}

void cl_person_split(const char *who, char *name, u16 nsize, char *mail,
                     u16 msize)
{
    const char *lt = strrchr(who, '<');
    u16 n;

    name[0] = mail[0] = 0;
    if (lt == NULL) {
        if (strchr(who, '@') != NULL)
            gus_strlcpy(mail, who, msize);
        else
            gus_strlcpy(name, who, nsize);
        return;
    }
    gus_strlcpy(mail, lt + 1, msize);
    n = (u16)strlen(mail);
    if (n > 0 && mail[n - 1] == '>')
        mail[n - 1] = 0;
    for (n = (u16)(lt - who); n > 0 && who[n - 1] == ' '; n--)
        ;
    n = GUS_MIN(n, (u16)(nsize - 1));
    memcpy(name, who, n);
    name[n] = 0;
}

/* Whether two are the same person: by the address, or else by the name. */
static int same(const char *a, const char *b)
{
    char na[80], nb[80], ma[100], mb[100];

    cl_person_split(a, na, sizeof na, ma, sizeof ma);
    cl_person_split(b, nb, sizeof nb, mb, sizeof mb);
    if (ma[0] || mb[0])
        return gus_stricmp(ma, mb) == 0;
    return gus_stricmp(na, nb) == 0;
}

/* The line of a person, NULL: he is not there. */
static char *line_of(char *text, const char *who)
{
    char one[WHO];

    while (cl_person(text, 0, NULL, one, sizeof one)) {
        if (same(one, who))
            return text;
        text = strchr(text, '\n');
        if (text == NULL)
            break;
        text++;
    }
    return NULL;
}

int cl_person_add(char *text, u16 size, int state, const char *who)
{
    char *p = line_of(text, who);
    u16 n = (u16)strlen(text);

    if (who[0] == 0)
        return 1;
    if (p != NULL) {
        *p = (char)state;
        return 1;
    }
    if (n + strlen(who) + 4 > size)
        return 0;
    if (n > 0)
        text[n++] = '\n';
    text[n++] = (char)state;
    text[n++] = ' ';
    gus_strlcpy(text + n, who, (u16)(size - n));
    return 1;
}

int cl_people_answer(char *text, u16 size, const char *reply)
{
    char who[WHO], *p;
    int i, state, n = 0;

    (void)size;
    for (i = 0; cl_person(reply, i, &state, who, sizeof who); i++)
        if ((p = line_of(text, who)) != NULL) {
            *p = (char)state;
            n++;
        }
    return n;
}

/* What a character means, in a word; "" if nothing was answered yet. */
static void state_word(int state, char *buf, u16 size)
{
    gus_strlcpy(buf, state == CLP_YES ? tui_str(STR_CL_P_YES)
                : state == CLP_NO ? tui_str(STR_CL_P_NO)
                : state == CLP_MAYBE ? tui_str(STR_CL_P_MAYBE) : "", size);
}

void cl_people_words(const char *text, char *buf, u16 size)
{
    char who[WHO], name[80], mail[100], word[16];
    int i, state;
    u16 n;

    n = gus_strlcpy(buf, tui_str(STR_CL_WITH), size);
    for (i = 0; n + 4U < size && cl_person(text, i, &state, who, sizeof who);
         i++) {
        cl_person_split(who, name, sizeof name, mail, sizeof mail);
        state_word(state, word, sizeof word);
        n = (u16)(n + gus_fmt(buf + n, (u16)(size - n), "%s%s", i ? ", " : "",
                              name[0] ? name : mail));
        if (word[0] && n + 4U < size)
            n = (u16)(n + gus_fmt(buf + n, (u16)(size - n), " (%s)", word));
    }
}

/* ================= the dialog ================= */

typedef struct People {
    TuiDlg *d;
    char *text;                 /* being changed */
    char *organizer;
    u16 osize;
} People;

static int count(const char *text)
{
    char who[4];
    int n = 0;

    while (cl_person(text, n, NULL, who, sizeof who))
        n++;
    return n;
}

static void row_text(void *ctx, u16 row, char *buf, u16 size)
{
    char who[WHO], word[16];
    int state;

    buf[0] = 0;
    if (!cl_person(((const People *)ctx)->text, (int)row, &state, who,
                   sizeof who))
        return;
    state_word(state, word, sizeof word);
    gus_fmt(buf, size, "%-6s %s", word, who);
}

static void show(People *x, u16 sel)
{
    const u16 n = (u16)count(x->text);

    tui_dlg_list(x->d, ID_CL_P_LIST, n, row_text, x);
    if (n > 0)
        tui_dlg_set_sel(x->d, ID_CL_P_LIST, GUS_MIN(sel, (u16)(n - 1)));
}

/* CardsFn */
static void add_one(void *ctx, const char *who)
{
    People *x = (People *)ctx;

    if (line_of(x->text, who) == NULL &&
        !cl_person_add(x->text, REC_TEXT_MAX + 1, CLP_ASKED, who))
        scr_bell();
}

/* Who asks is the user, if he has said who he is. */
static void first_one(People *x)
{
    char me[120];

    tui_dlg_get_text(x->d, ID_CL_P_ORG, me, sizeof me);
    if (me[0] == 0 && my_mail(me, sizeof me))
        tui_dlg_set_text(x->d, ID_CL_P_ORG, me);
}

static void take_out(char *text, int row)
{
    char *p = text, *next;

    for (; row > 0 && p != NULL; row--)
        if ((p = strchr(p, '\n')) != NULL)
            p++;
    if (p == NULL)
        return;
    next = strchr(p, '\n');
    if (next != NULL)
        memmove(p, next + 1, strlen(next + 1) + 1);
    else if (p > text)
        p[-1] = 0;
    else
        *p = 0;
}

static int typed(People *x)
{
    char who[120];

    tui_dlg_get_text(x->d, ID_CL_P_WHO, who, sizeof who);
    if (who[0] == 0)
        return 0;
    add_one(x, who);
    tui_dlg_set_text(x->d, ID_CL_P_WHO, "");
    first_one(x);
    show(x, REC_NONE - 1);
    tui_dlg_focus(x->d, ID_CL_P_WHO);
    return 1;
}

static int people_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    static const char next[] = "?+-~?";
    People *x = (People *)ctx;
    u16 sel;
    char *p;
    int i;

    if (msg == TUI_DM_INIT) {
        x->d = d;
        tui_dlg_set_text(d, ID_CL_P_ORG, x->organizer);
        show(x, 0);
        return 0;
    }
    if (msg != TUI_DM_BUTTON && msg != TUI_DM_ACTIVATE)
        return 0;
    sel = tui_dlg_get_sel(d, ID_CL_P_LIST);
    if (id == IDOK && msg == TUI_DM_BUTTON) {
        if (typed(x))                   /* Enter after a name adds it */
            return 1;
        tui_dlg_get_text(d, ID_CL_P_ORG, x->organizer, x->osize);
        return 0;
    }
    if (id == ID_CL_P_ADD) {
        (void)typed(x);
    } else if (id == ID_CL_P_CARDS) {
        if (app_module("cards") == NULL)
            scr_bell();
        else if (cards_pick_each(CARDS_EMAIL, add_one, x) > 0)
            first_one(x);
        show(x, REC_NONE - 1);
    } else if (id == ID_CL_P_REMOVE) {
        take_out(x->text, (int)sel);
        show(x, sel);
    } else if (id == ID_CL_P_ANSWER || id == ID_CL_P_LIST) {
        /* An answer that came on the telephone, say. */
        for (i = 0, p = x->text; p != NULL && i < (int)sel; i++)
            if ((p = strchr(p, '\n')) != NULL)
                p++;
        if (p != NULL && *p)
            *p = strchr(next, *p) != NULL ? strchr(next, *p)[1] : CLP_ASKED;
        show(x, sel);
    } else {
        return 0;
    }
    return 1;
}

int cl_people_run(char *text, char *organizer, u16 size)
{
    const char *topic;
    People x;
    int id = IDCANCEL;

    memset(&x, 0, sizeof x);
    x.organizer = organizer;
    x.osize = size;
    x.text = (char *)mem_palloc(REC_TEXT_MAX + 1);
    if (x.text != NULL) {
        gus_strlcpy(x.text, text, REC_TEXT_MAX + 1);
        x.d = tui_dlg_create(DLG_CL_PEOPLE, people_proc, &x);
    }
    if (x.d == NULL) {
        tui_error(tui_str(STR_CL_EVENT), GE_NOMEM);
    } else {
        topic = tui_help_context("cal.people");
        id = tui_dlg_run(x.d);
        tui_help_context(topic);
        tui_dlg_free(x.d);
        if (id == IDOK)
            gus_strlcpy(text, x.text, REC_TEXT_MAX + 1);
    }
    mem_pfree(x.text);
    return id;
}

/* ================= invitations ================= */

/* Who invites: the event says so, or the user has said who he is in Cards. */
static int has_organizer(ClCal *c, RecNo no)
{
    char me[120];

    if (rec_get(c->set, no, c->map.f[CF_ORGANIZER], me, sizeof me) > 0)
        return 1;
    if (!my_mail(me, sizeof me)) {
        tui_msgbox(tui_str(STR_CL_INVITE), tui_str(STR_CL_NO_ORGANIZER),
                   TUI_MB_OK);
        return 0;
    }
    return rec_book_did(c->book, rec_set(c->doc, rec_id(c->set, no),
                                         c->map.f[CF_ORGANIZER], me, 0)) ==
        GE_OK;
}

/* Others answer by the UID: it must not change with the name of the file. */
static int has_uid(ClCal *c, RecNo no)
{
    char uid[120];

    if (rec_get(c->set, no, c->map.f[CF_UID], NULL, 0) > 0)
        return 1;
    cl_uid(c, no, uid, sizeof uid);
    return rec_book_did(c->book, rec_set(c->doc, rec_id(c->set, no),
                                         c->map.f[CF_UID], uid, DOC_JOIN)) ==
        GE_OK;
}

void cl_invite(ClWin *w, const ClItem *t)
{
    ClCal *c = w->cal[t->cal];
    char *path;
    u8 *buf;
    IoWr out;
    OsFile f;
    int rc, rc2;

    if (rec_get(c->set, t->no, c->map.f[CF_PEOPLE], NULL, 0) == 0) {
        tui_msgbox(tui_str(STR_CL_INVITE), tui_str(STR_CL_NOBODY), TUI_MB_OK);
        return;
    }
    if (!has_organizer(c, t->no) || !has_uid(c, t->no))
        return;
    path = (char *)app_kept(KEPT_CAL_INVITE, GUS_PATH_MAX, tui_str(STR_CL_INVITE));
    if (path == NULL)
        return;
    if (path[0] == 0)
        (void)os_path_join(path, GUS_PATH_MAX, app_start_dir(),
                           tui_str(STR_CL_INVITE_NAME));
    if (tui_file_dialog(tui_str(STR_CL_INVITE), path, GUS_PATH_MAX, "ics",
                        TUI_FD_SAVE) != IDOK)
        return;
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    rc = (int)f;
    if (f >= 0) {
        buf = (u8 *)mem_palloc(1024);
        rc = GE_NOMEM;
        if (buf != NULL) {
            io_wr_file(&out, f, buf, 1024);
            rc = cl_invite_write(c, t->no, &out);
            if (rc == GE_OK)
                rc = io_flush(&out);
        }
        mem_pfree(buf);
        rc2 = os_close_sync(f);
        rc = rc == GE_OK ? rc2 : rc;
        if (rc != GE_OK)
            os_remove(path);
    }
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_CL_INVITED), os_path_base(path));
    else
        tui_error(tui_str(STR_CL_CANNOT_EXPORT), rc);
}

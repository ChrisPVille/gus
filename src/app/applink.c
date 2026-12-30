/* applink.c -- links to any object of GUS (NT-8): their syntax, and following
 * them. docs/formats/links.md. */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "app_int.h"
#include "gusedit.h"
#include "gusres.h"
#include <string.h>

#define GOES 10                 /* modules with a way to a position */

static struct {
    const char *module;
    AppGoFn go;
} goes[GOES];

/* ================= the text of a link ================= */

/* What would end a link or a part of it. */
static int special(int c)
{
    return c == '%' || c == '#' || c == '|' || c == '[' || c == ']' ||
        (c >= 0 && c < ' ');
}

/* Adds a text to buf, n being its length so far. */
static u16 encode(char *buf, u16 size, u16 n, const char *s)
{
    static const char hex[] = "0123456789ABCDEF";

    for (; *s; s++) {
        if (special(*s)) {
            if (n + 3U < size) {
                buf[n] = '%';
                buf[n + 1] = hex[(u8)*s >> 4];
                buf[n + 2] = hex[(u8)*s & 15];
            }
            n = (u16)(n + 3);
        } else {
            if (n + 1U < size)
                buf[n] = *s;
            n++;
        }
    }
    if (n < size)
        buf[n] = 0;
    return n;
}

static int digit(int c)
{
    return gus_isdigit(c) ? c - '0' : gus_isxdigit(c)
        ? gus_toupper(c) - 'A' + 10 : -1;
}

/* Reads up to one of the characters in `ends`. Returns the bytes used, or -1 if
 * the text does not fit. */
static int decode(char *to, u16 size, const char *s, u16 n, const char *ends)
{
    u16 i, k = 0;
    int c;

    for (i = 0; i < n && strchr(ends, s[i]) == NULL; i++) {
        c = (u8)s[i];
        if (c == 0)
            return -1;
        if (c == '%' && i + 2 < n && digit((u8)s[i + 1]) >= 0 &&
            digit((u8)s[i + 2]) >= 0) {
            c = digit((u8)s[i + 1]) << 4 | digit((u8)s[i + 2]);
            i += 2;
        }
        if (k + 1U >= size || c == 0)
            return -1;
        to[k++] = (char)c;
    }
    to[k] = 0;
    return (int)i;
}

int app_link_parse(AppLink *l, const char *text, u16 n)
{
    int k;

    l->path[0] = l->pos[0] = l->label[0] = 0;
    if (n >= 4 && text[0] == '[' && text[1] == '[') {
        if (text[n - 1] != ']' || text[n - 2] != ']')
            return 0;
        text += 2;
        n = (u16)(n - 4);
    }
    while (n > 0 && *text == ' ') {
        text++;
        n--;
    }
    if (n < 5 || gus_strnicmp(text, "gus:", 4) != 0)
        return 0;
    text += 4;
    n = (u16)(n - 4);
    k = decode(l->path, sizeof l->path, text, n, "#|");
    if (k <= 0)
        return 0;
    text += k;
    n = (u16)(n - k);
    if (n > 0 && *text == '#') {
        k = decode(l->pos, sizeof l->pos, text + 1, (u16)(n - 1), "|");
        if (k < 0)
            return 0;
        text += k + 1;
        n = (u16)(n - k - 1);
    }
    /* A label that is too long is only cut. */
    if (n > 0) {
        n = (u16)GUS_MIN(n - 1U, sizeof l->label - 1);
        memcpy(l->label, text + 1, n);
        l->label[n] = 0;
    }
    return 1;
}

u16 app_link_find(const char *line, u16 n, u16 at, u16 *start)
{
    AppLink l;
    u16 i, k;

    for (i = 0; i + 8U < n; i++) {
        if (line[i] != '[' || line[i + 1] != '[')
            continue;
        for (k = (u16)(i + 2); k + 1U < n && line[k] != ']' &&
             line[k] != '['; k++)
            ;
        if (k + 1U >= n || line[k] != ']' || line[k + 1] != ']' ||
            at >= k + 2U)
            continue;
        k = (u16)(k + 2 - i);
        if (app_link_parse(&l, line + i, k)) {
            *start = i;
            return k;
        }
    }
    return 0;
}

/* ================= paths ================= */

static int is_abs(const char *path)
{
    return path[0] == '/' || path[0] == '\\' || (path[0] && path[1] == ':');
}

/* The part of path below dir, NULL if it is elsewhere. */
static const char *below(const char *path, const char *dir)
{
    const u16 n = (u16)strlen(dir);

    if (n == 0 || (os_names_83() ? gus_strnicmp(path, dir, n)
                   : strncmp(path, dir, n)) != 0)
        return NULL;
    if (dir[n - 1] == '/' || dir[n - 1] == '\\')
        return path + n;
    return path[n] == '/' || path[n] == '\\' ? path + n + 1 : NULL;
}

/* The directory of a document, with a trailing separator; "" if unknown. */
static void dir_of(const char *from, char *dir, u16 size)
{
    dir[0] = 0;
    if (from != NULL && os_path_abs(dir, size, from) == GE_OK)
        dir[os_path_base(dir) - dir] = 0;
    else
        dir[0] = 0;
}

static int data_dir(char *dir, u16 size)
{
    char given[GUS_PATH_MAX];
    int rc = os_dir_data(given, sizeof given);

    return rc == GE_OK ? os_path_abs(dir, size, given) : rc;
}

static int there(const char *dir, const char *name, char *path, u16 size)
{
    OsStat st;
    int rc = dir[0] ? os_path_join(path, size, dir, name)
        : os_path_abs(path, size, name);

    return rc == GE_OK ? os_stat(path, &st) : rc;
}

int app_link_path(const AppLink *l, const char *from, char *path, u16 size)
{
    char dir[GUS_PATH_MAX];
    int rc = GE_NOTFOUND, big;

    if (is_abs(l->path))
        return there("", l->path, path, size);
    dir_of(from, dir, sizeof dir);
    if (dir[0])
        rc = there(dir, l->path, path, size);
    if (rc != GE_OK) {
        big = rc == GE_TOOBIG;
        rc = data_dir(dir, sizeof dir);
        if (rc == GE_OK)
            rc = there(dir, l->path, path, size);
        if (rc == GE_NOTFOUND && big)
            rc = GE_TOOBIG;
    }
    return rc;
}

int app_link_make(char *buf, u16 size, const char *path, const char *pos,
                  const char *label, const char *from)
{
    char abs[GUS_PATH_MAX], dir[GUS_PATH_MAX], other[GUS_PATH_MAX];
    const char *p;
    char *q;
    u16 n;
    int rc = os_path_abs(abs, sizeof abs, path);

    if (rc != GE_OK)
        return rc;
    dir_of(from, dir, sizeof dir);
    p = below(abs, dir);
    if (p == NULL && data_dir(other, sizeof other) == GE_OK) {
        p = below(abs, other);
        /* The document's own directory is looked at first. */
        if (p != NULL && dir[0] &&
            there(dir, p, other, sizeof other) == GE_OK)
            p = NULL;
    }
    if (p == NULL)
        p = abs;
    for (q = abs; *q; q++)
        if (*q == '\\')
            *q = '/';
    gus_strlcpy(buf, "[[gus:", size);
    n = encode(buf, size, 6, p);
    if (pos != NULL && *pos) {
        if (n + 1U < size)
            buf[n] = '#';
        n = encode(buf, size, (u16)(n + 1), pos);
    }
    if (n + 4U > size)
        return GE_TOOBIG;
    if (label != NULL && *label) {
        buf[n++] = '|';
        for (; *label && n + 3U < size; label++)
            buf[n++] = (char)(*label == '[' ? '(' : *label == ']' ? ')'
                              : (u8)*label < ' ' ? ' ' : *label);
    }
    memcpy(buf + n, "]]", 3);
    return GE_OK;
}

/* ================= following ================= */

int app_go_set(const char *module, AppGoFn go)
{
    int i;

    for (i = 0; i < GOES; i++)
        if (goes[i].module == NULL || strcmp(goes[i].module, module) == 0) {
            goes[i].module = module;
            goes[i].go = go;
            return GE_OK;
        }
    return GE_TOOBIG;
}

/* The way to a position in the window that is active. */
static AppGoFn way(void)
{
    const TuiWin *w = tui_win_active();
    int i;

    for (i = 0; w != NULL && i < GOES && goes[i].module != NULL; i++)
        if (strcmp(goes[i].module, tui_win_class(w)->name) == 0)
            return goes[i].go;
    return (AppGoFn)0;
}

int app_open_at(const char *path, const char *pos)
{
    char abs[GUS_PATH_MAX], notes[GUS_PATH_MAX], dir[GUS_PATH_MAX];
    const GusModule *m = app_module("notes");
    AppGoFn go;
    int rc = os_path_abs(abs, sizeof abs, path);

    /* A note is shown among the others of its notebook, not in Write. */
    if (rc == GE_OK && m != NULL && data_dir(dir, sizeof dir) == GE_OK &&
        os_path_join(notes, sizeof notes, dir, "notes") == GE_OK &&
        below(abs, notes) != NULL &&
        gus_stricmp(os_path_ext(abs), "gw") == 0)
        rc = app_open_in(m, abs);
    else
        rc = app_open(path);
    if (rc != GE_OK || pos == NULL || *pos == 0)
        return rc;
    go = way();
    rc = go != NULL ? go(pos) : GE_UNSUPPORTED;
    if (rc != GE_OK && rc != GE_CANCEL)
        tui_status_msgf(tui_str(STR_LINK_NO_PLACE), os_path_base(path), pos);
    return rc;
}

int app_link_go(const AppLink *l, const char *from)
{
    char path[GUS_PATH_MAX];
    int rc;

    /* Messages are found by Post, when there is one. */
    if (gus_strnicmp(l->path, "mail:", 5) == 0) {
        const GusModule *post = app_module("post");

        rc = post != NULL && post->open != NULL ? app_module_use(post)
            : GE_UNSUPPORTED;
        if (rc == GE_OK)
            return post->open(l->path);
        tui_msgbox(tui_str(STR_LINK_TITLE), tui_str(STR_LINK_NO_POST),
                   TUI_MB_OK);
        return rc;
    }
    rc = app_link_path(l, from, path, sizeof path);
    if (rc != GE_OK) {
        tui_msgboxf(tui_str(STR_LINK_TITLE), TUI_MB_OK,
                    tui_str(STR_LINK_GONE), l->path);
        return rc;
    }
    return app_open_at(path, l->pos);
}

int app_link_copy(const char *path, const char *pos, const char *label)
{
    char buf[APP_LINK_MAX];
    int rc = path != NULL && *path
        ? app_link_make(buf, sizeof buf, path, pos, label, NULL)
        : GE_NOTFOUND;

    if (rc == GE_NOTFOUND) {
        tui_status_msg(tui_str(STR_LINK_NO_FILE));
        return rc;
    }
    if (rc == GE_OK)
        rc = ed_clip_set_text((const u8 *)buf, (u16)strlen(buf));
    if (rc == GE_OK)
        tui_status_msg(tui_str(STR_LINK_COPIED));
    else
        tui_error(tui_str(STR_LINK_CANNOT), rc);
    return rc;
}

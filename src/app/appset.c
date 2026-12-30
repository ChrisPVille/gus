/* appset.c -- the settings file <config>/gus.ini.
 *
 * Every line of the file is kept as one small allocation in a list, so that
 * comments and keys of other versions come back where they were. The file is
 * read at the first question.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "app_int.h"
#include <string.h>

#define COMMENTS 64             /* lines that are no settings */
#define TEXT_MAX (APP_KEY_MAX + APP_VALUE_MAX + 1)

typedef struct Line {
    struct Line *next;
    u8 klen;                    /* length of the key, 0 = a comment */
    char text[1];               /* "key=value" */
} Line;

static Line *lines;
static u8 loaded;
static int load_status;         /* why the file could not be read */

/* ---- the list ---- */

static Line **find(const char *key)
{
    Line **p;
    u16 n = (u16)strlen(key);

    for (p = &lines; *p != NULL; p = &(*p)->next)
        if ((*p)->klen == n && gus_strnicmp((*p)->text, key, n) == 0)
            break;
    return p;
}

static int count(int settings)
{
    const Line *l;
    int n = 0;

    for (l = lines; l != NULL; l = l->next)
        n += (l->klen != 0) == settings;
    return n;
}

/* Puts a line in place of *at, or at the end if that is NULL. key NULL: a
 * comment. */
static int put_line(Line **at, const char *key, const char *value)
{
    u16 k = (u16)(key != NULL ? strlen(key) : 0), v = (u16)strlen(value);
    Line *l = (Line *)mem_palloc((u16)(sizeof *l + k + 1 + v));

    if (l == NULL)
        return GE_NOMEM;
    l->klen = (u8)k;
    if (key != NULL) {
        memcpy(l->text, key, k);
        l->text[k] = '=';
        k++;
    }
    memcpy(l->text + k, value, v + 1);
    l->next = NULL;
    if (*at != NULL) {
        l->next = (*at)->next;
        mem_pfree(*at);
    }
    *at = l;
    if (k == 10 && gus_strnicmp(l->text, "user.name=", 10) == 0)
        os_user_given(l->text + 10);
    return GE_OK;
}

void app_settings_free(void)
{
    Line *l;

    while ((l = lines) != NULL) {
        lines = l->next;
        mem_pfree(l);
    }
    loaded = 0;
    load_status = GE_OK;
}

/* ---- reading ---- */

/* 1 if this can be a key: letters, digits, '.', '-' and '_'. */
static int good_key(const char *s)
{
    u16 n = (u16)strlen(s);

    if (n == 0 || n >= APP_KEY_MAX)
        return 0;
    for (; *s; s++)
        if (!gus_isalnum((u8)*s) && strchr(".-_", *s) == NULL)
            return 0;
    return 1;
}

/* Cuts the spaces off both ends of a text in place. */
static char *trim(char *s)
{
    u16 n;

    while (gus_isspace((u8)*s))
        s++;
    for (n = (u16)strlen(s); n > 0 && gus_isspace((u8)s[n - 1]); n--)
        ;
    s[n] = 0;
    return s;
}

/* Of a key that comes twice the last one counts. What exceeds the limits is
 * left out. */
static int take_line(char *text)
{
    char *eq = strchr(text, '='), *key = trim(text), *value;
    Line **p;

    if (*key != '#' && eq != NULL) {
        *eq = 0;
        value = trim(eq + 1);
        key = trim(text);
        if (good_key(key)) {
            p = find(key);
            if (*p == NULL && count(1) == APP_KEYS)
                return GE_OK;
            if (strlen(value) >= APP_VALUE_MAX)
                value[APP_VALUE_MAX - 1] = 0;
            return put_line(p, key, value);
        }
        *eq = '=';
    }
    if (count(0) == COMMENTS)
        return GE_OK;
    for (p = &lines; *p != NULL; p = &(*p)->next)
        ;
    return put_line(p, NULL, text);
}

static void load(void)
{
    char path[GUS_PATH_MAX], text[TEXT_MAX];
    u8 buf[256];
    IoRd r;
    OsFile f;
    int more, st;
    i16 n;

    loaded = 1;
    load_status = app_config_path(path, sizeof path, "gus.ini");
    if (load_status != GE_OK)
        return;
    f = os_open(path, OS_RD);
    if (f < 0) {
        load_status = f == GE_NOTFOUND ? GE_OK : f;
        return;
    }
    io_rd_file(&r, f, buf, sizeof buf);
    for (;;) {
        n = io_get_line(&r, text, sizeof text, &more);
        if (n < 0 && n != GE_TOOBIG)
            break;
        st = take_line(text);
        if (st != GE_OK)
            load_status = st;
        while (n == GE_TOOBIG)
            n = io_get_line(&r, text, sizeof text, &more);
    }
    if (io_rd_err(&r) != GE_OK)
        load_status = io_rd_err(&r);
    os_close(f);
}

/* ---- the interface ---- */

/* An empty value counts as none. The result stays valid until this key is
 * set again. */
const char *app_setting(const char *key, const char *fallback)
{
    const Line *l;

    if (!loaded)
        load();
    l = *find(key);
    return l != NULL && l->text[l->klen + 1] ? l->text + l->klen + 1
                                             : fallback;
}

i32 app_setting_num(const char *key, i32 fallback)
{
    const char *s = app_setting(key, "");
    i32 v;
    int n = gus_atoi(s, &v);

    return n > 0 && s[n] == 0 ? v : fallback;
}

/* CONTRACT NOTE: a value of NULL or "" clears the setting. A settings file
 * that exists but could not be read completely is never overwritten: then
 * the reason is returned and the new value holds for this session only. */
int app_setting_set(const char *key, const char *value)
{
    const Line *l;
    AppSave *s;
    Line **p;
    int r;

    if (!loaded)
        load();
    if (value == NULL)
        value = "";
    if (!good_key(key) || strchr(value, '\n') != NULL ||
        strchr(value, '\r') != NULL)
        return GE_RANGE;
    if (strlen(value) >= APP_VALUE_MAX)
        return GE_TOOBIG;
    p = find(key);
    if (strcmp(*p != NULL ? (*p)->text + (*p)->klen + 1 : "", value) == 0)
        return GE_OK;
    if (*p == NULL && count(1) == APP_KEYS)
        return GE_TOOBIG;
    r = put_line(p, key, value);
    if (r != GE_OK)
        return r;
    if (load_status != GE_OK)
        return load_status;
    s = app_save_begin("gus.ini", &r);
    if (s == NULL)
        return r;
    for (l = lines; l != NULL; l = l->next) {
        io_puts(&s->w, l->text);
        io_puts(&s->w, os_names_83() ? "\r\n" : "\n");
    }
    return app_save_end(s);
}

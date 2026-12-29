/* tui_keys.c -- key names, compiled key maps and the user's own map. */
#include "gus.h"
#include "guscore.h"
#include "gusio.h"
#include "gusmem.h"
#include "gusos.h"
#include "tui_int.h"
#include "tui_grc.h"
#include "gusres.h"
#include <string.h>

/* ---- key names ---- */

typedef struct KeyName {
    const char *name;
    u16 key;
} KeyName;

/* The sizes are here for the half of this file with the labels (mk/ovl.hot). */
static const KeyName names[15] = {
    { "Enter", SK_ENTER }, { "Tab", SK_TAB }, { "Esc", SK_ESC },
    { "Bksp", SK_BKSP }, { "Up", SK_UP }, { "Down", SK_DOWN },
    { "Left", SK_LEFT }, { "Right", SK_RIGHT }, { "Home", SK_HOME },
    { "End", SK_END }, { "PgUp", SK_PGUP }, { "PgDn", SK_PGDN },
    { "Ins", SK_INS }, { "Del", SK_DEL }, { "Space", ' ' }
};

static const KeyName prefixes[3] = {
    { "Shift+", SK_SHIFT }, { "Ctrl+", SK_CTRL }, { "Alt+", SK_ALT }
};

/* Key without modifiers, 0 if the name is unknown. */
static u16 parse_base(const char *s)
{
    i32 n;
    int pf;
    u16 i;

    if (s[0] > ' ' && s[0] < 127 && s[1] == 0)
        return (u8)s[0];
    for (i = 0; i < GUS_COUNT(names); i++)
        if (gus_stricmp(s, names[i].name) == 0)
            return names[i].key;
    pf = gus_toupper((u8)s[0]) == 'P';
    s += pf;
    if (gus_toupper((u8)*s) == 'F' && gus_isdigit((u8)s[1]) &&
        s[1 + gus_atoi(s + 1, &n)] == 0 && n >= 1 && n <= (pf ? 4 : 12))
        return (u16)((pf ? SK_PF1 : SK_F1) + n - 1);
    return 0;
}

int tui_key_parse(const char *name, u16 *key)
{
    u16 mods = 0, k, i, len;

    if (gus_strnicmp(name, "Esc ", 4) == 0 && name[4] && name[5] == 0) {
        mods = SK_ALT;
        name += 4;
    }
    for (i = 0; i < GUS_COUNT(prefixes); i++) {
        len = (u16)strlen(prefixes[i].name);
        if (gus_strnicmp(name, prefixes[i].name, len) == 0 && name[len]) {
            mods |= prefixes[i].key;
            name += len;
        }
    }
    k = parse_base(name);
    if (k == 0)
        return GE_FORMAT;
    if (k < 0x100) {
        if (mods & SK_SHIFT)
            return GE_FORMAT;
        if (mods & SK_CTRL) {
            k = (u16)gus_toupper(k);
            /* Flow control, and the letters that are Bksp, Tab, Enter. */
            if (k < 'A' || k > '_' || strchr("SQHIM[", k) != NULL)
                return GE_FORMAT;
        }
    }
    *key = tui_key_norm((u16)(k | mods));
    return GE_OK;
}

u16 tui_key_norm(u16 key)
{
    u16 base = (u16)(key & SK_BASE);

    if ((key & (SK_ALT | SK_CTRL)) == SK_ALT && base >= 'A' && base <= 'Z')
        return (u16)(key + ('a' - 'A'));
    return key;
}

void tui_key_name(u16 key, char *buf, u16 size)
{
    u16 base = (u16)(key & SK_BASE), i;
    char one[2];

    buf[0] = 0;
    for (i = 0; i < GUS_COUNT(prefixes); i++)
        if (key & prefixes[i].key)
            gus_strlcat(buf, prefixes[i].name, size);
    for (i = 0; i < GUS_COUNT(names); i++)
        if (names[i].key == base) {
            gus_strlcat(buf, names[i].name, size);
            return;
        }
    i = (u16)strlen(buf);
    if (base >= SK_F1 && base <= SK_F12) {
        gus_fmt(buf + i, (u16)(size - i), "F%u", base - SK_F1 + 1);
    } else if (base >= SK_PF1 && base <= SK_PF4) {
        gus_fmt(buf + i, (u16)(size - i), "PF%u", base - SK_PF1 + 1);
    } else if (base > ' ' && base < 0x100) {
        one[0] = (char)(key & SK_ALT ? gus_toupper(base) : base);
        one[1] = 0;
        gus_strlcat(buf, one, size);
    }
}

/* ---- the user's map ---- */

#define USER_MAX 64             /* bindings */
#define USER_TEXT 256           /* bytes of arguments */

typedef struct UserKey {
    u16 context, key;
    u16 cmd;                    /* 0 removes the built-in binding */
    u16 arg;                    /* offset in user_text */
} UserKey;

static UserKey *user;           /* sorted by context and key, or NULL */
static u16 nuser;
static char *user_text;         /* behind the bindings; starts with "" */
static u16 text_len;

/* Index of a binding, or where it would go. */
static u16 user_find(u16 context, u16 key, int *found)
{
    u16 i;

    for (i = 0; i < nuser; i++)
        if (user[i].context > context ||
            (user[i].context == context && user[i].key >= key))
            break;
    *found = i < nuser && user[i].context == context && user[i].key == key;
    return i;
}

static int user_add(u16 context, u16 key, u16 cmd, const char *arg)
{
    u16 len = (u16)(strlen(arg) + 1), i;
    int found;

    i = user_find(context, key, &found);
    if ((!found && nuser == USER_MAX) ||
        (*arg && len > USER_TEXT - text_len))
        return GE_TOOBIG;
    if (!found) {
        memmove(user + i + 1, user + i, (nuser - i) * sizeof *user);
        nuser++;
    }
    user[i].context = context;
    user[i].key = key;
    user[i].cmd = cmd;
    user[i].arg = 0;
    if (*arg) {
        user[i].arg = text_len;
        memcpy(user_text + text_len, arg, len);
        text_len = (u16)(text_len + len);
    }
    return GE_OK;
}

/* Cuts the next word or quoted string off a line. NULL at its end. */
static char *next_word(char **line)
{
    char *s = *line, *start, *to;
    int quoted;

    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == 0 || *s == '#') {
        *line = s;
        return NULL;
    }
    quoted = *s == '"';
    s += quoted;
    for (start = to = s; *s; s++) {
        if (quoted ? *s == '"' : *s == ' ' || *s == '\t')
            break;
        if (quoted && *s == '\\' && s[1])
            s++;
        *to++ = *s;
    }
    if (*s)
        s++;
    *to = 0;
    *line = s;
    return start;
}

/* Key contexts, KC_GLOBAL included. */
static u16 contexts(void)
{
    return gr_files[gr_nfile].first[GR_CONTEXT];
}

/* One line of a key map: CONTEXT KEY COMMAND [ARGUMENT]. */
static int user_line(char *line)
{
    char *w[5];
    char alt[6];
    u16 context, key, cmd;
    int n;

    for (n = 0; n < 5; n++)
        if ((w[n] = next_word(&line)) == NULL)
            break;
    if (n == 0)
        return GE_OK;
    if (n >= 4 && gus_stricmp(w[1], "Esc") == 0 && w[2][1] == 0) {
        gus_fmt(alt, sizeof alt, "Alt+%s", w[2]);
        w[1] = alt;
        w[2] = w[3];
        w[3] = w[4];
        n--;
    }
    if (n < 3 || n > 4 || tui_key_parse(w[1], &key) != GE_OK)
        return GE_FORMAT;
    for (context = 0; context < contexts(); context++)
        if (strcmp(w[0], context ? tui_res_context(context) : "*") == 0)
            break;
    cmd = tui_cmd_find(w[2]);
    if (context == contexts() || (cmd == 0 && strcmp(w[2], "none") != 0))
        return GE_FORMAT;
    return user_add(context, key, cmd, n == 4 ? w[3] : "");
}

int tui_keys_load(void)
{
    char path[GUS_PATH_MAX], line[120];
    u8 buf[128];
    IoRd r;
    OsFile f;
    int no = 0, bad = 0, more;
    i16 n;

    tui_keys_free();
    if (os_dir_config(path, sizeof path) != GE_OK ||
        os_path_join(path, sizeof path, path, "keys.gk") != GE_OK)
        return 0;
    f = os_open(path, OS_RD);
    if (f < 0)
        return 0;
    user = (UserKey *)mem_palloc(USER_MAX * sizeof(UserKey) + USER_TEXT);
    if (user != NULL) {
        user_text = (char *)(user + USER_MAX);
        user_text[0] = 0;
        text_len = 1;
        io_rd_file(&r, f, buf, sizeof buf);
        for (;;) {
            n = io_get_line(&r, line, sizeof line, &more);
            if (n < 0 && n != GE_TOOBIG)
                break;
            no++;
            if ((n == GE_TOOBIG || user_line(line) != GE_OK) && bad == 0)
                bad = no;
            while (n == GE_TOOBIG)
                n = io_get_line(&r, line, sizeof line, &more);
        }
    }
    os_close(f);
    return bad;
}

/* ---- look-up ---- */

/* The map in use, as gr_map() tells it. */
static struct {
    const u16 *ctx;             /* NULL: not loaded yet */
    const u16 *ents, *pref;
    u16 *mem;
    u16 no, n;                  /* its number, its bindings */
} map;

static int map_load(u16 no)
{
    const u16 n = gr_maps[no].n, head = (u16)(contexts() + 1);
    u16 *to = NULL;

#ifdef GUS_DOS
    to = (u16 *)mem_palloc((u16)((head + 3 * n) * sizeof(u16)));
    if (to == NULL)
        return GE_NOMEM;
#endif
    mem_pfree(map.mem);
    map.mem = to;
    map.ctx = gr_map(no, to);
    map.ents = map.ctx + head;
    map.pref = map.ents + 2 * n;
    map.no = no;
    map.n = n;
    return GE_OK;
}

int tui_keymap_set(const char *name)
{
    u16 i;
    int rc;

    for (i = 0; i < gr_nmap; i++)
        if (gus_stricmp(name, gr_maps[i].name) == 0) {
            rc = map_load(i);
            tui_status_new_keys();
            tui_damage_all();   /* the hint names keys */
            return rc;
        }
    return GE_NOTFOUND;
}

void tui_keys_free(void)
{
    mem_pfree(user);
    user = NULL;
    nuser = 0;
    tui_status_new_keys();
}

void tui_keymap_free(void)
{
    mem_pfree(map.mem);
    map.mem = NULL;
    map.ctx = NULL;
}

/* Command and argument of a compiled binding's value. */
static u16 binding(u16 value, const char **arg)
{
    const u16 GR_FAR *a;

    *arg = "";
    if (!(value & 0x8000))
        return value;
    a = gr_key_args + 2 * (value & 0x7FFF);
    *arg = (const char *)gr_key_text + a[1];
    return a[0];
}

/* The command alone. */
static u16 command_of(u16 value)
{
    return value & 0x8000 ? gr_key_args[2 * (value & 0x7FFF)] : value;
}

/* Looks in one context. Returns 1 if there is an entry, which may say that
 * the key does nothing. */
static int find(u16 context, u16 key, u16 *cmd, const char **arg)
{
    u16 lo, hi, mid, i;
    int found;

    if (nuser > 0) {
        i = user_find(context, key, &found);
        if (found) {
            *cmd = user[i].cmd;
            *arg = user_text + user[i].arg;
            return 1;
        }
    }
    if (map.ctx == NULL && map_load(map.no) != GE_OK)
        return 0;
    lo = map.ctx[context];
    hi = map.ctx[context + 1];
    /* Typing should be fast, and characters come first in the table. */
    if (lo == hi || key < map.ents[2 * lo])
        return 0;
    while (lo < hi) {
        mid = (u16)((lo + hi) >> 1);
        i = map.ents[2 * mid];
        if (i == key) {
            *cmd = binding(map.ents[2 * mid + 1], arg);
            return 1;
        }
        if (i > key)
            hi = mid;
        else
            lo = (u16)(mid + 1);
    }
    return 0;
}

u16 tui_key_lookup(int context, u16 key, const char **arg)
{
    u16 cmd = 0;

    *arg = "";
    key = tui_key_norm(key);
    if (context > KC_GLOBAL && context < contexts() &&
        find((u16)context, key, &cmd, arg))
        return cmd;
    find(KC_GLOBAL, key, &cmd, arg);
    return cmd;
}

u16 tui_key_cmd(int context, u16 key)
{
    const char *arg;

    return tui_key_lookup(context, key, &arg);
}

/* ---- labels ---- */

/* 1 if the terminal has the key. */
static int can_type(u16 key)
{
    const ScrCaps *c = scr_caps();
    u16 base = (u16)(key & SK_BASE);

    if (c->pc_keys)
        return base < SK_PF1;
    if (base < 0x100 || base <= SK_BKSP || base >= SK_PF1)
        return !(key & (SK_SHIFT | SK_CTRL)) || base < 0x100;
    if (key & (SK_SHIFT | SK_CTRL))
        return 0;
    return base <= SK_RIGHT || c->tier > 0;
}

/* Writes the label if this key works for the command in the context. */
static int try_label(u16 key, u16 cmd, const char *arg, int context,
                     char *buf, u16 size)
{
    const char *a;

    if (!can_type(key) || tui_key_lookup(context, key, &a) != cmd ||
        strcmp(a, arg) != 0)
        return 0;
    tui_key_name(key, buf, size);
    if (!scr_caps()->pc_keys && strncmp(buf, "Alt+", 4) == 0)
        memcpy(buf, "Esc ", 4);
    return 1;
}

void tui_key_label_arg(u16 cmd, const char *arg, int context, char *buf,
                       u16 size)
{
    u16 lo = 0, hi, mid, i;

    buf[0] = 0;
    if (cmd == 0 || (map.ctx == NULL && map_load(map.no) != GE_OK))
        return;
    hi = map.n;
    for (i = 0; i < nuser; i++)
        if (user[i].cmd == cmd &&
            try_label(user[i].key, cmd, arg, context, buf, size))
            return;
    while (lo < hi) {           /* the first binding of the command */
        mid = (u16)((lo + hi) >> 1);
        if (command_of(map.ents[2 * map.pref[mid] + 1]) < cmd)
            lo = (u16)(mid + 1);
        else
            hi = mid;
    }
    for (; lo < map.n; lo++) {
        i = map.pref[lo];
        if (command_of(map.ents[2 * i + 1]) != cmd ||
            try_label(map.ents[2 * i], cmd, arg, context, buf, size))
            return;
    }
}

void tui_key_label(u16 cmd, int context, char *buf, u16 size)
{
    tui_key_label_arg(cmd, "", context, buf, size);
}

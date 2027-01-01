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

/* The sizes are here for the half of this file with the labels (tools/mk/ovl.hot). */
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
            /* Ctrl+H, I, M and Space are Bksp, Tab, Enter and nothing where
             * the keyboard does not tell them apart. */
            if ((k < 'A' || k > '_' || k == '[') && k != ' ')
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

/* The second key of a sequence: a letter whatever Shift and Ctrl say. */
static u16 second(u16 key)
{
    u16 base = (u16)(key & SK_BASE);

    if (base < 0x100)
        key &= (u16)~SK_CTRL;
    return (u16)(base >= 'A' && base <= 'Z' ? key + ('a' - 'A') : key);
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

#define USER_MAX TUI_KEYS_MAX            /* bindings */
#define USER_TEXT 256           /* bytes of arguments */

typedef struct UserKey {
    u16 context;
    u16 first, key;             /* first: of a sequence, else 0 */
    u16 cmd;                    /* 0 removes the built-in binding */
    u16 arg;                    /* offset in user_text */
} UserKey;

static UserKey *user;           /* sorted by context, first, key; or NULL */
static u16 nuser;
static char *user_text;         /* behind the bindings; starts with "" */
static u16 text_len;

/* Index of a binding, or where it would go. */
static u16 user_find(u16 context, u16 first, u16 key, int *found)
{
    const UserKey *u = user;
    u16 i;

    *found = 0;
    for (i = 0; i < nuser; i++, u++) {
        if (u->context < context)
            continue;
        if (u->context > context || u->first > first)
            break;
        if (u->first == first && u->key >= key) {
            *found = u->key == key;
            break;
        }
    }
    return i;
}

static int user_add(const TuiKeyLine *b)
{
    u16 len = (u16)(strlen(b->arg) + 1), i;
    int found;

    i = user_find(b->context, b->first, b->key, &found);
    if ((!found && nuser == USER_MAX) ||
        (*b->arg && len > USER_TEXT - text_len))
        return GE_TOOBIG;
    if (!found) {
        memmove(user + i + 1, user + i, (nuser - i) * sizeof *user);
        nuser++;
    }
    user[i].context = b->context;
    user[i].first = b->first;
    user[i].key = b->key;
    user[i].cmd = b->cmd;
    user[i].arg = 0;
    if (*b->arg) {
        user[i].arg = text_len;
        memcpy(user_text + text_len, b->arg, len);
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

/* "Esc x" at w[i] becomes one word, "Alt+x", in `to`. Returns the words. */
static int join_esc(char **w, int i, int n, char *to, u16 size)
{
    if (i + 1 >= n || gus_stricmp(w[i], "Esc") != 0 || w[i + 1][0] == 0 ||
        w[i + 1][1] != 0)
        return n;
    gus_fmt(to, size, "Alt+%s", w[i + 1]);
    w[i] = to;
    for (i++; i < n - 1; i++)
        w[i] = w[i + 1];
    return n - 1;
}

/* CONTEXT KEY [KEY] COMMAND [ARGUMENT] */
int tui_key_line(char *line, TuiKeyLine *b)
{
    char *w[7], alt[2][6];
    u16 context, key2;
    int n, at = 2;

    for (n = 0; n < 7; n++)
        if ((w[n] = next_word(&line)) == NULL)
            break;
    if (n == 0)
        return GE_EOF;
    n = join_esc(w, 1, n, alt[0], sizeof alt[0]);
    if (n >= 3 && gus_stricmp(w[2], "Esc") == 0)
        n = join_esc(w, 2, n, alt[1], sizeof alt[1]);
    if (n < 3)
        return GE_FORMAT;
    if (tui_key_parse(w[1], &b->key) != GE_OK)
        return GE_RANGE;
    b->first = 0;
    if (n >= 4 && tui_cmd_find(w[2]) == 0 && strcmp(w[2], "none") != 0 &&
        tui_key_parse(w[2], &key2) == GE_OK) {
        if (b->key >= ' ' && b->key < 0x100)
            return GE_RANGE;    /* a character begins no sequence */
        b->first = b->key;
        b->key = second(key2);
        at = 3;
    }
    if (n > at + 2)
        return GE_FORMAT;
    for (context = 0; context < contexts(); context++)
        if (strcmp(w[0], context ? tui_res_context(context) : "*") == 0)
            break;
    if (context == contexts())
        return GE_NOTFOUND;
    b->context = context;
    b->cmd = tui_cmd_find(w[at]);
    if (b->cmd == 0 && strcmp(w[at], "none") != 0)
        return GE_UNSUPPORTED;
    b->arg = n == at + 2 ? w[at + 1] : "";
    return GE_OK;
}

/* One line of the user's map. */
static int user_line(char *line)
{
    TuiKeyLine b;
    int rc = tui_key_line(line, &b);

    if (rc == GE_EOF)
        return GE_OK;
    return rc == GE_OK ? user_add(&b) : rc;
}

int tui_keys_load(void)
{
    char path[GUS_PATH_MAX], line[TUI_KEYS_LINE];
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
    const u16 *ents, *pref, *pre;
    u16 *mem;
    u16 no, n, np;              /* its number, its bindings, its first keys */
} map;

/* Keys are another set now: the last line and the window show some. */
static void new_labels(void)
{
    tui_status_new_keys();
    tui_damage_all();
}

static int map_load(u16 no)
{
    const u16 n = gr_maps[no].n, np = gr_maps[no].np;
    const u16 head = (u16)(contexts() + np + 1);
    u16 *to = NULL;

#ifdef GUS_DOS
    to = (u16 *)mem_palloc((u16)((head + 3 * n + 2 * np) * sizeof(u16)));
    if (to == NULL)
        return GE_NOMEM;
#endif
    mem_pfree(map.mem);
    map.mem = to;
    map.ctx = gr_map(no, to);
    map.ents = map.ctx + head;
    map.pref = map.ents + 2 * n;
    map.pre = map.pref + n;
    map.np = np;
    map.no = no;
    map.n = n;
    return GE_OK;
}

static int set_map(const char *name)
{
    u16 i;
    int rc;

    for (i = 0; i < gr_nmap; i++)
        if (gus_stricmp(name, gr_maps[i].name) == 0) {
            rc = map_load(i);
            new_labels();
            return rc;
        }
    return GE_NOTFOUND;
}

const char *tui_keymap_now(const char *name)
{
    /* What the two were called before there was "modern". */
    return gus_stricmp(name, "cua") == 0 || gus_stricmp(name, "vt100") == 0 ?
           "classic" : name;
}

int tui_keymap_set(const char *name)
{
#ifndef GUS_PC_ONLY
    char buf[sizeof gr_maps[0].name + 2];
#endif

    name = tui_keymap_now(name);
#ifndef GUS_PC_ONLY
    /* The twin for terminals without Alt and F1. DOS has none. */
    if (!scr_caps()->pc_keys && strlen(name) < sizeof buf - 2) {
        gus_strlcpy(buf, name, sizeof buf);
        gus_strlcat(buf, "vt", sizeof buf);
        if (set_map(buf) == GE_OK)
            return GE_OK;
    }
#endif
    return set_map(name);
}

#ifndef GUS_PC_ONLY
static u8 esc_mode;

void tui_esc_set(int mode)
{
    esc_mode = (u8)mode;
    new_labels();
}

int tui_esc_first(void)
{
    return esc_mode ? esc_mode == TUI_ESC_FIRST : !scr_caps()->pc_keys;
}

const char *tui_esc_name(void)
{
    return &"Esc Esc"[tui_esc_first() ? 0 : 4];
}
#endif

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

/* 1 if the user's map has a sequence that begins with the key. */
static int user_first(u16 context, u16 key)
{
    u16 i;

    for (i = 0; i < nuser; i++)
        if (user[i].context == context && user[i].first == key)
            return 1;
    return 0;
}

/* Context of the second keys behind `first` in the compiled map, 0 if there is
 * none. */
static u16 behind(u16 context, u16 first)
{
    u16 i;

    for (i = 0; i < map.np; i++)
        if (map.pre[2 * i] == context && map.pre[2 * i + 1] == first)
            return (u16)(contexts() + i);
    return 0;
}

#define SEQUENCE 2              /* the key begins one */

/* Looks in one context, for a key alone (first 0) or the second of a sequence.
 * Returns 1 if there is an entry, which may say that the key does nothing, 0,
 * or SEQUENCE. */
static int find(u16 context, u16 first, u16 key, u16 *cmd, const char **arg)
{
    u16 lo, hi, mid, i;
    int found, special = !first && (key < ' ' || key > 0xFF);

    if (nuser > 0) {
        i = user_find(context, first, key, &found);
        if (found) {
            *cmd = user[i].cmd;
            *arg = user_text + user[i].arg;
            return 1;
        }
        if (special && user_first(context, key))
            return SEQUENCE;
    }
    if (map.ctx == NULL && map_load(map.no) != GE_OK)
        return 0;
    if (special && map.np > 0 && behind(context, key))
        return SEQUENCE;
    if (first && (context = behind(context, first)) == 0)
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

/* The same in a context, the one around it and then in the global one. */
static int seek(int context, u16 first, u16 key, u16 *cmd, const char **arg)
{
    int r = 0;

    *cmd = 0;
    *arg = "";
    if (context > KC_GLOBAL && context < contexts()) {
        r = find((u16)context, first, key, cmd, arg);
        if (!r && gr_inside[context])
            r = find(gr_inside[context], first, key, cmd, arg);
    }
    return r ? r : find(KC_GLOBAL, first, key, cmd, arg);
}

u16 tui_key_lookup(int context, u16 key, const char **arg)
{
    u16 cmd;

    seek(context, 0, tui_key_norm(key), &cmd, arg);
    return cmd;
}

int tui_key_prefix(int context, u16 key)
{
    const char *arg;
    u16 cmd;

    return seek(context, 0, tui_key_norm(key), &cmd, &arg) == SEQUENCE;
}

u16 tui_key_second(int context, u16 first, u16 key, const char **arg)
{
    u16 cmd;

    seek(context, tui_key_norm(first), second(key), &cmd, arg);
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
#ifdef GUS_PC_ONLY
    return (key & SK_BASE) < SK_PF1;
#else
    const ScrCaps *c = scr_caps();
    u16 base = (u16)(key & SK_BASE);

    if (base < 0x100) {
        if (key == (SK_CTRL | 'S') || key == (SK_CTRL | 'Q'))
            return !(c->keys & SCR_K_FLOW);
        if (key == (SK_CTRL | 'I') || key == (SK_CTRL | 'M') ||
            key == (SK_CTRL | 'H'))
            return c->keys & SCR_K_LONG;
        return key != (SK_CTRL | ' ') || c->pc_keys;
    }
    if (base <= SK_BKSP && (key & (SK_SHIFT | SK_CTRL)))
        return c->pc_keys && (key == (SK_SHIFT | SK_TAB) ||
                              (c->keys & SCR_K_LONG));
    if (c->pc_keys)
        return base < SK_PF1 && !((c->keys & SCR_K_BARE) && base > SK_BKSP &&
                                  (key & ~SK_BASE));
    if (base >= SK_PF1 || base <= SK_BKSP)
        return !(key & (SK_SHIFT | SK_CTRL));
    if (key & (SK_SHIFT | SK_CTRL))
        return 0;
    /* A VT220 has F6 to F12, and Esc in the place of F11. */
    return base <= SK_RIGHT || (c->tier > 0 && (base < SK_F1 ||
                                (base > SK_F1 + 4 && base != SK_F1 + 10)));
#endif
}

/* The name of a key as this keyboard has it: Esc for Alt if that begins it. */
static void own_name(u16 key, char *buf, u16 size)
{
    tui_key_name(key, buf, size);
#ifndef GUS_PC_ONLY
    if (tui_esc_first() && strncmp(buf, "Alt+", 4) == 0)
        memcpy(buf, "Esc ", 4);
#endif
}

void tui_key_pair_name(u16 first, u16 key, char *buf, u16 size)
{
    char *to = buf;

    if (first) {
        own_name(first, buf, size);
        gus_strlcat(buf, " ", size);
        to += strlen(buf);
        if (key > ' ' && key < 0x100)
            key = (u16)gus_toupper(key);
    }
    own_name(key, to, (u16)(size - (to - buf)));
}

/* Writes the label if this key works for the command in the context. */
static int try_label(u16 first, u16 key, u16 cmd, const char *arg,
                     int context, char *buf, u16 size)
{
    const char *a;
    u16 is;

    if ((first && !can_type(first)) || !can_type(key))
        return 0;
    is = first ? tui_key_second(context, first, key, &a) :
        tui_key_lookup(context, key, &a);
    if (is != cmd || strcmp(a, arg) != 0)
        return 0;
    if (first)
        tui_key_pair_name(first, key, buf, size);   /* overlaid, and rare */
    else
        own_name(key, buf, size);
    return 1;
}

/* The same for binding i of the compiled map. */
static int try_entry(u16 i, u16 cmd, const char *arg, int context, char *buf,
                     u16 size)
{
    u16 k, first = 0;

    for (k = map.np; k > 0; k--)
        if (i >= map.ctx[contexts() + k - 1]) {
            first = map.pre[2 * k - 1];
            break;
        }
    return try_label(first, map.ents[2 * i], cmd, arg, context, buf, size);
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
            try_label(user[i].first, user[i].key, cmd, arg, context, buf,
                      size))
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
            try_entry(i, cmd, arg, context, buf, size))
            return;
    }
}

void tui_key_label(u16 cmd, int context, char *buf, u16 size)
{
    tui_key_label_arg(cmd, "", context, buf, size);
}

/* ---- lists of the built-in maps ---- */

const char *tui_keymap_name(u16 i)
{
    static char buf[sizeof gr_maps[0].name];

    if (i >= gr_nmap)
        return "";
    gus_strlcpy(buf, gr_maps[i].name, sizeof buf);
    return buf;
}

int tui_keymap_entry(u16 i, u16 k, TuiKeyLine *b)
{
    u16 c = 0;

    if (map.ctx == NULL || map.no != i)
        if (map_load(i) != GE_OK)
            return 0;
    if (k >= map.n)
        return 0;
    while (k >= map.ctx[c + 1])
        c++;
    b->first = 0;
    b->context = c;
    if (c >= contexts()) {
        c = (u16)(c - contexts());
        b->context = map.pre[2 * c];
        b->first = map.pre[2 * c + 1];
    }
    b->key = map.ents[2 * k];
    b->cmd = binding(map.ents[2 * k + 1], &b->arg);
    return 1;
}

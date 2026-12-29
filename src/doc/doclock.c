/* doclock.c -- who holds a document: the line that says so, for both kinds of
 * locks (doclock_unix.c, doclock_dos.c). Format: docs/formats/gj.md. */
#include "doc_int.h"
#include "guscore.h"
#include <string.h>

/* Makes a name one non-empty word, as the line format needs. */
static void one_word(char *s)
{
    if (*s == '\0') {
        s[0] = '-';
        s[1] = '\0';
    }
    for (; *s; s++)
        if ((u8)*s <= ' ')
            *s = '_';
}

/* Who we are, cut to the size of the fields; a longer name is no error. */
void lk_identity(DocLockInfo *me)
{
    memset(me, 0, sizeof *me);
    if (os_user_name(me->user, sizeof me->user) == GE_TOOBIG)
        me->user[sizeof me->user - 1] = '\0';
    if (os_host_name(me->host, sizeof me->host) == GE_TOOBIG)
        me->host[sizeof me->host - 1] = '\0';
    one_word(me->user);
    one_word(me->host);
    me->pid = os_pid();
    me->time = os_time();
}

u16 lk_line(char *buf, u16 size, const DocLockInfo *info)
{
    return gus_fmt(buf, size, "gus-lock 1 %s %s %lu %lu\n", info->user,
                   info->host, (unsigned long)info->pid,
                   (unsigned long)info->time);
}

int lk_same_host(const DocLockInfo *info)
{
    DocLockInfo me;

    lk_identity(&me);
    return strcmp(info->host, me.host) == 0;
}

/* Copies the next space-separated word; returns the rest of the line. */
static const char *next_word(const char *s, char *word, u16 size)
{
    u16 n = 0;

    while (*s == ' ')
        s++;
    for (; (u8)*s > ' '; s++)
        if (n + 1U < size)
            word[n++] = *s;
    word[n] = '\0';
    return s;
}

static int parse_u32(const char *s, u32 *v)
{
    u32 acc = 0;

    if (!gus_isdigit((u8)*s))
        return 0;
    for (; gus_isdigit((u8)*s); s++)
        acc = acc * 10 + (u32)(*s - '0');
    *v = acc;
    return *s == '\0';
}

static int parse(const char *s, DocLockInfo *info)
{
    char word[16];

    s = next_word(s, word, sizeof word);
    if (strcmp(word, "gus-lock") != 0)
        return 0;
    s = next_word(s, word, sizeof word);
    if (strcmp(word, "1") != 0)
        return 0;
    s = next_word(s, info->user, sizeof info->user);
    s = next_word(s, info->host, sizeof info->host);
    s = next_word(s, word, sizeof word);
    if (!parse_u32(word, &info->pid))
        return 0;
    next_word(s, word, sizeof word);
    return parse_u32(word, &info->time);
}

int lk_parse(const char *line, DocLockInfo *info)
{
    memset(info, 0, sizeof *info);
    if (parse(line, info))
        return 1;
    memset(info, 0, sizeof *info);
    info->user[0] = info->host[0] = '?';
    return 0;
}

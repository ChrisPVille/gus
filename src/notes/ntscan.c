/* ntscan.c -- what the list shows of a note, read from its file: title,
 * tags, pin, links. */
#include "nt_int.h"
#include "gusfind.h"
#include "tx_fmt.h"             /* tx_scan_byte */
#include <string.h>

#define LONGEST 65536UL         /* bytes looked at */
#define LINE 200

u32 nt_hash(const char *title)
{
    u8 low[NT_TITLE];
    u16 n = 0;

    for (; *title && n < sizeof low; title++)
        low[n++] = (u8)gus_tolower((u8)*title);
    return gus_crc32(0, low, n);
}

/* Copies text without control characters and blanks at its ends. */
static void copy_clean(char *to, u16 size, const u8 *s, u16 n)
{
    u16 k = 0;

    for (; n > 0; s++, n--) {
        if (*s <= ' ' && (k == 0 || to[k - 1] == ' '))
            continue;
        if (k == size - 1)
            break;
        to[k++] = (char)(*s < ' ' || *s == 127 ? ' ' : *s);
    }
    while (k > 0 && to[k - 1] == ' ')
        k--;
    to[k] = 0;
}

static void header(NtInfo *info, const char *line)
{
    if (strncmp(line, "%tags ", 6) == 0)
        copy_clean(info->tags, sizeof info->tags, (const u8 *)line + 6,
                   (u16)strlen(line + 6));
    else if (strncmp(line, "%pin", 4) == 0)
        info->flags |= NTF_PIN;
}

/* Keeps the link to a title. */
static void add_link(NtInfo *info, const u8 *text, u16 n)
{
    char title[NT_TITLE];
    u32 h;
    u8 i;

    copy_clean(title, sizeof title, text, n);
    if (title[0] == 0 || info->nlink == NT_LINKS)
        return;
    h = nt_hash(title);
    for (i = 0; i < info->nlink; i++)
        if (info->link[i] == h)
            return;
    info->link[info->nlink++] = h;
}

/* Keeps the link whose text follows "[[" in the stream. */
static void take_link(NtInfo *info, IoRd *r)
{
    u8 raw[LINE], text[LINE];
    u16 n = 0;
    int c;

    while ((c = io_peek(r)) >= 0 && c != '\n' && c != '[' && c != ']' &&
           n < sizeof raw) {
        raw[n++] = (u8)c;
        io_getc(r);
    }
    if (c != ']')
        return;
    io_getc(r);
    if (io_peek(r) != ']')
        return;
    /* A mark may begin in the link and end after it. */
    n = find_gw_line(raw, n, text, NULL);
    add_link(info, text, n);
}

/* Looks for "[[" in the rest of the file, a buffer at a time. */
static void find_links(NtInfo *info, IoRd *r)
{
    const u8 *p, *end;

    while (io_rd_tell(r) < LONGEST && io_peek(r) >= 0) {
        end = r->data + r->len;
        p = tx_scan_byte(r->data + r->pos, end, '[');
        r->pos = (u16)(p - r->data);
        if (p == end)
            continue;
        io_getc(r);
        if (io_peek(r) == '[') {
            io_getc(r);
            take_link(info, r);
        }
    }
}

int nt_scan(const char *path, NtInfo *info, u8 *buf)
{
    char line[LINE];
    u8 text[LINE];
    IoRd r;
    OsFile f = os_open(path, OS_RD);
    i16 n;
    int more, head = 1;

    info->flags = info->nlink = 0;
    info->title[0] = info->tags[0] = 0;
    if (f < 0)
        return f;
    io_rd_file(&r, f, buf, NT_BUF);
    r.whole = 1;
    io_rd_chars(&r, IO_CH_KEEP, 0);
    while (info->title[0] == 0) {
        n = io_get_line(&r, line, sizeof line, &more);
        if (n == GE_TOOBIG)
            n = sizeof line - 1;
        if (n < 0)
            break;
        if (head && line[0] == '%') {
            header(info, line);
            while (more && (n = io_get_line(&r, line, sizeof line,
                                            &more)) == GE_TOOBIG)
                ;
            continue;
        }
        head = 0;
        n = (i16)find_gw_line((const u8 *)line, (u16)n, text, NULL);
        copy_clean(info->title, sizeof info->title, text, (u16)n);
    }
    find_links(info, &r);
    n = (i16)io_rd_err(&r);
    os_close(f);
    return n;
}

/* ================= from a document ================= */

/* Copies up to n characters of a paragraph from pos on without fields, as
 * find_gw_line() gives them. */
static u16 read_plain(const TxStore *t, u32 pos, u16 n, u8 *out)
{
    u8 raw[LINE];
    u16 attr, k, len = 0;

    for (; n > 0; n = (u16)(n - k), pos += k) {
        k = tx_run(t, pos, raw, GUS_MIN(n, LINE), &attr);
        if (k == 0 || raw[0] == '\n')
            break;
        if (attr & TXA_FIELD)
            continue;
        if (attr & TXA_RAW) {
            len = (u16)(len + find_gw_line(raw, k, out + len, NULL));
        } else {
            memcpy(out + len, raw, k);
            len = (u16)(len + k);
        }
    }
    return len;
}

/* Keeps the links in the text of a comment. */
static void comment_links(const char *s, NtInfo *info)
{
    u16 k;

    while ((s = strstr(s, "[[")) != NULL) {
        s += 2;
        k = (u16)strcspn(s, "[]\n");
        if (s[k] == ']' && s[k + 1] == ']')
            add_link(info, (const u8 *)s, GUS_MIN(k, LINE));
        s += k;
    }
}

/* Keeps the link whose text begins at pos. */
static void link_at(const TxStore *t, u32 pos, NtInfo *info)
{
    u8 text[LINE];
    const u16 n = tx_read(t, pos, text, LINE);
    u16 k;

    for (k = 0; k < n && text[k] != ']' && text[k] != '[' &&
         text[k] != '\n'; k++)
        ;
    if (k + 1 < n && text[k] == ']' && text[k + 1] == ']')
        add_link(info, text, read_plain(t, pos, k, text));
}

void nt_scan_text(const TxDoc *d, NtInfo *info)
{
    const char *tags = tx_prop_get(d, "tags");
    const TxStore *t = d->text;
    const u8 *p;
    u8 text[LINE];
    TxComment c;
    TxWalk w;
    u32 pos;
    int i;

    info->flags = (u8)(tx_prop_get(d, "pin") != NULL ? NTF_PIN : 0);
    info->nlink = 0;
    info->title[0] = info->tags[0] = 0;
    if (tags != NULL)
        copy_clean(info->tags, sizeof info->tags, (const u8 *)tags,
                   (u16)strlen(tags));
    for (pos = 0; pos < tx_len(t) && info->title[0] == 0;
         pos = tx_para_end(t, pos) + 1)
        copy_clean(info->title, sizeof info->title, text,
                   read_plain(t, pos, LINE, text));
    /* As in the file, the title is no place for links. */
    tx_walk_begin(&w, t);
    w.pos = pos;
    while (w.pos < LONGEST && tx_walk_fill(&w)) {
        p = tx_scan_byte(w.p, w.p + w.n, '[');
        if (p == w.p + w.n) {
            tx_walk_take(&w, w.n);
            continue;
        }
        tx_walk_take(&w, (u16)(p - w.p + 1));
        tx_walk_drop(&w);
        if (tx_char(t, w.pos) != '[')
            continue;
        link_at(t, w.pos + 1, info);
        if (tx_walk_fill(&w))
            tx_walk_take(&w, 1);
    }
    tx_walk_drop(&w);
    for (i = 0; i < tx_cmt_count(d); i++)
        if (tx_cmt_get(d, i, &c) == GE_OK && c.text != NULL)
            comment_links(c.text, info);
}

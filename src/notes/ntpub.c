/* ntpub.c -- a notebook as HTML pages (NT-13): one for each note, named like
 * its file, and an index. HTML 4.01 without scripts, styles or pictures, all in
 * ASCII, so that any browser shows it, a text browser too.
 *
 * Links between notes lead to their pages. Files that a note links to are
 * copied to "files", but not what is in the user's calendars, address books and
 * plans: of those only the text of the link is published. */
#include "nt_int.h"
#include "wr_int.h"
#include "gusres.h"
#include "guschar.h"
#include <string.h>

#define BUF 4096U
#define DEEP 3                  /* levels of lists */
#define BOXES 60
#define COPIES 60               /* files copied */

typedef struct Pub {
    NtBook *b;
    const char *dir;
    IoWr w;
    u8 *buf;
    char from[GUS_PATH_MAX];    /* the note being written */
    char name[GUS_PATH_MAX];    /* of a copy */
    AppLink link;
    u16 files;
    struct {                    /* files copied */
        u32 path, name;         /* checksums: of where it was, and of its name
                                 * in "files", in small letters */
        u16 nth;                /* 2: the second of its name, "report-2.gw" */
    } copied[COPIES];
    u16 ncopied;
    u16 lost;                   /* files that could not be copied */
    int rc;                     /* of a copy */
    /* the list that is open */
    u8 depth;
    char kind[DEEP];            /* 'u', 'o' */
    u8 table;
    u32 box[BOXES];             /* paragraphs with a task of Plan */
    u8 done[BOXES];
    u16 nbox;
} Pub;

static const char *ext(void)
{
    return os_names_83() ? ".htm" : ".html";
}

/* ================= text ================= */

static void put_ch(IoWr *w, int c)
{
    c &= 0xFF;
    if (c == '<')
        io_puts(w, "&lt;");
    else if (c == '>')
        io_puts(w, "&gt;");
    else if (c == '&')
        io_puts(w, "&amp;");
    else if (c == '"')
        io_puts(w, "&quot;");
    else if (c >= 0x80)
        io_printf(w, "&#%u;", (unsigned)ch_unicode((u8)c));
    else if (c >= ' ' || c == '\t')
        io_putc(w, (u8)c);
}

/* The character of a tag like {u+0141}; *s goes to its end. 0: there is none. */
static int put_tag(IoWr *w, const char **s)
{
    u32 u;
    const int n = ch_tag((const u8 *)*s, (u16)GUS_MIN(strlen(*s), CH_TAG), &u);

    if (n > 0) {
        *s += n - 1;
        io_printf(w, "&#%lu;", (unsigned long)u);
    }
    return n;
}

static void put_text(IoWr *w, const char *s)
{
    for (; *s; s++)
        if (*s != '{' || !put_tag(w, &s))
            put_ch(w, *s);
}

/* A name of a file as part of an address. */
static void put_url(IoWr *w, const char *s)
{
    for (; *s; s++)
        if (gus_isalnum((u8)*s) || strchr("-_./", *s) != NULL)
            io_putc(w, (u8)*s);
        else
            io_printf(w, "%%%02x", (unsigned)(u8)*s);
}

/* "meeting.gw" as "meeting.html". */
static void page_name(const char *file, char *buf, u16 size)
{
    const char *dot = strrchr(file, '.');
    const u16 n = dot != NULL ? (u16)(dot - file) : (u16)strlen(file);

    gus_strlcpy(buf, file, (u16)GUS_MIN(n + 1U, size));
    /* A note must not take the place of the index. */
    if (gus_stricmp(buf, "index") == 0)
        gus_strlcat(buf, "_", size);
    gus_strlcat(buf, ext(), size);
}

/* ================= files ================= */

static int open_file(Pub *p, const char *name, OsFile *f)
{
    char path[GUS_PATH_MAX];
    int rc = os_path_join(path, sizeof path, p->dir, name);

    if (rc != GE_OK)
        return rc;
    *f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    if (*f < 0)
        return (int)*f;
    io_wr_file(&p->w, *f, p->buf, BUF);
    return GE_OK;
}

static int close_file(Pub *p, OsFile f, int rc)
{
    int rc2;

    if (rc == GE_OK)
        rc = io_flush(&p->w);
    rc2 = os_close(f);
    if (rc == GE_OK)
        p->files++;
    return rc == GE_OK ? rc2 : rc;
}

/* The name of a copy: that of the file, or "report-2.gw" for the second file of
 * this name. Returns its checksum. */
static u32 copy_name(char *buf, u16 size, const char *path, u16 nth)
{
    const char *base = os_path_base(path), *ext = os_path_ext(path);
    u32 crc = 0;
    u8 c;

    gus_strlcpy(buf, base, size);
    if (nth > 1)
        gus_fmt(buf + strlen(base) - strlen(ext) - (*ext != 0),
                (u16)(size - strlen(base)), "-%u%s%s", (unsigned)nth,
                *ext ? "." : "", ext);
    for (base = buf; *base; base++) {
        c = (u8)gus_tolower((u8)*base);
        crc = gus_crc32(crc, &c, 1);
    }
    return crc;
}

/* Copies a file to "files", and puts its name there into name. 0: it is not
 * published. */
static int copy(Pub *p, const char *path, char *name, u16 size)
{
    char dir[GUS_PATH_MAX], to[GUS_PATH_MAX];
    const u32 hash = gus_crc32(0, (const u8 *)path, (u16)strlen(path));
    u16 nth = 1;
    u32 as;
    OsFile in, out;
    OsStat st;
    u8 *buf;
    i16 n;
    u16 i;
    int rc;

    if (gus_stricmp(os_path_ext(path), "grf") == 0 ||
        os_stat(path, &st) != GE_OK || st.is_dir)
        return 0;
    for (i = 0; i < p->ncopied; i++)
        if (p->copied[i].path == hash) {
            (void)copy_name(name, size, path, p->copied[i].nth);
            return 1;
        }
    /* Another file may have this name. */
    do {
        as = copy_name(name, size, path, nth);
        for (i = 0; i < p->ncopied && p->copied[i].name != as; i++)
            ;
    } while (i < p->ncopied && nth++ < COPIES);
    if (p->ncopied == COPIES ||
        os_path_join(dir, sizeof dir, p->dir, "files") != GE_OK ||
        os_path_join(to, sizeof to, dir, name) != GE_OK) {
        p->lost++;
        return 0;
    }
    rc = os_mkdir(dir);
    if (rc != GE_OK && rc != GE_EXISTS) {
        p->rc = rc;
        return 0;
    }
    buf = (u8 *)mem_palloc(BUF);
    in = buf != NULL ? os_open(path, OS_RD) : (OsFile)GE_NOMEM;
    if (in < 0) {
        mem_pfree(buf);
        p->lost++;
        return 0;
    }
    out = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
    rc = out < 0 ? (int)out : GE_OK;
    while (rc == GE_OK && (n = os_read(in, buf, BUF)) != 0)
        rc = n < 0 ? (int)n : os_write(out, buf, (u16)n) == n ? GE_OK
            : GE_IO;
    os_close(in);
    if (out >= 0 && os_close(out) != GE_OK && rc == GE_OK)
        rc = GE_IO;
    mem_pfree(buf);
    if (rc != GE_OK) {
        p->rc = rc;
        return 0;
    }
    p->copied[p->ncopied].path = hash;
    p->copied[p->ncopied].name = as;
    p->copied[p->ncopied++].nth = nth;
    p->files++;
    return 1;
}

/* ================= links ================= */

/* The note of this notebook that a path names, NT_NONE. */
static u16 note_of(const Pub *p, const char *path)
{
    const u16 n = (u16)strlen(p->b->dir);

    if (strncmp(path, p->b->dir, n) != 0 || (path[n] != '/' && path[n] != '\\'))
        return NT_NONE;
    return nt_id_of(p->b, path + n + 1);
}

static void put_page_link(Pub *p, u16 id, const char *text)
{
    char name[OS_NAME_MAX], html[OS_NAME_MAX + 8];

    nt_str(p->b, id, NT_S_NAME, name, sizeof name);
    page_name(name, html, sizeof html);
    io_puts(&p->w, "<a href=\"");
    put_url(&p->w, html);
    io_puts(&p->w, "\">");
    put_text(&p->w, text);
    io_puts(&p->w, "</a>");
}

/* A link of n bytes with its brackets. */
static void put_link(Pub *p, const char *s, u16 n)
{
    char title[NT_TITLE], path[GUS_PATH_MAX];
    const char *label;
    u16 id;
    int rc;

    if (!app_link_parse(&p->link, s, n)) {
        gus_strlcpy(title, s + 2, (u16)GUS_MIN(n - 3U, sizeof title));
        id = nt_id_titled(p->b, title);
        if (id != NT_NONE)
            put_page_link(p, id, title);
        else
            put_text(&p->w, title);
        return;
    }
    label = p->link.label[0] ? p->link.label : os_path_base(p->link.path);
    rc = app_link_path(&p->link, p->from, path, sizeof path);
    if (rc != GE_OK) {
        p->lost += rc == GE_TOOBIG;
        put_text(&p->w, label);
        return;
    }
    id = note_of(p, path);
    if (id != NT_NONE) {
        put_page_link(p, id, label);
    } else if (copy(p, path, p->name, sizeof p->name)) {
        io_puts(&p->w, "<a href=\"files/");
        put_url(&p->w, p->name);
        io_puts(&p->w, "\">");
        put_text(&p->w, label);
        io_puts(&p->w, "</a>");
    } else {
        put_text(&p->w, label);
    }
}

/* Length of the link at pos with its brackets, 0: none begins there. */
static u16 link_at(const TxStore *t, u32 pos, u32 end, char *buf)
{
    const u16 n = tx_read(t, pos, (u8 *)buf,
                          (u16)GUS_MIN(end - pos, APP_LINK_MAX));
    u16 i;

    if (n < 5 || buf[1] != '[')
        return 0;
    for (i = 2; i + 1U < n; i++) {
        if (buf[i] == '[')
            return 0;
        if (buf[i] == ']')
            return buf[i + 1] == ']' && i > 2 ? (u16)(i + 2) : (u16)0;
    }
    return 0;
}

/* ================= paragraphs ================= */

static const struct {
    u16 bit;
    const char *tag;
} marks[] = {
    { TXA_BOLD, "b" }, { TXA_ITALIC, "i" }, { TXA_UNDER, "u" },
    { TXA_STRIKE, "s" }, { TXA_SUPER, "sup" }, { TXA_SUB, "sub" },
    { TXA_MONO, "tt" }, { TXA_NOTE, "small" }
};

static void set_marks(IoWr *w, u16 *now, u16 want)
{
    int i;

    if (*now == want)
        return;
    for (i = (int)GUS_COUNT(marks) - 1; i >= 0; i--)
        if (*now & marks[i].bit)
            io_printf(w, "%s</%s>", marks[i].bit == TXA_NOTE ? ")" : "",
                      marks[i].tag);
    for (i = 0; i < (int)GUS_COUNT(marks); i++)
        if (want & marks[i].bit)
            io_printf(w, "<%s>%s", marks[i].tag,
                      marks[i].bit == TXA_NOTE ? " (" : "");
    *now = want;
}

#define SHOWN (TXA_BOLD | TXA_ITALIC | TXA_UNDER | TXA_SUPER | TXA_SUB | \
               TXA_MONO | TXA_STRIKE | TXA_NOTE)

static void put_para(Pub *p, const TxStore *t, u32 at, u32 end,
                     const char *cell)
{
    char *buf = (char *)mem_palloc(APP_LINK_MAX);
    char tag[CH_TAG];
    const char *s;
    u16 now = 0, attr, n;
    int c;

    for (n = 0; n < p->nbox && p->box[n] != at; n++)
        ;
    if (n < p->nbox) {
        io_puts(&p->w, p->done[n] ? "[x]" : "[ ]");
        at += 3;
    }
    for (; at < end; at++) {
        attr = tx_attr(t, at);
        c = tx_char(t, at);
        if ((attr & (TXA_SUG_DEL | TXA_FIELD)) ||
            ((attr & TXA_RAW) &&        /* but \c{u+0141} is the character */
             (c != '{' || tx_tag_edge(t, at + 1, 1) == at + 1)))
            continue;
        if (c == '\t' && cell != NULL) {
            set_marks(&p->w, &now, 0);
            io_printf(&p->w, "</%s><%s>", cell, cell);
            continue;
        }
        set_marks(&p->w, &now, (u16)(attr & SHOWN));
        if (c == '[' && buf != NULL && (n = link_at(t, at, end, buf)) > 0) {
            put_link(p, buf, n);
            at += n - 1U;
            continue;
        }
        if (c == '{') {
            tag[tx_read(t, at, (u8 *)tag, CH_TAG - 1)] = 0;
            s = tag;
            if (put_tag(&p->w, &s)) {
                at += (u16)(s - tag);
                continue;
            }
        }
        put_ch(&p->w, c);
    }
    set_marks(&p->w, &now, 0);
    mem_pfree(buf);
}

/* Closes lists down to a level. */
static void close_lists(Pub *p, int depth)
{
    while ((int)p->depth > depth) {
        p->depth--;
        io_printf(&p->w, "</li>\n</%cl>\n", p->kind[p->depth]);
    }
}

static void open_item(Pub *p, int level, int kind)
{
    close_lists(p, level);
    if ((int)p->depth == level && p->kind[level - 1] != kind)
        close_lists(p, level - 1);
    else if ((int)p->depth == level)
        io_puts(&p->w, "</li>\n");
    while ((int)p->depth < level) {
        io_printf(&p->w, "<%cl>\n", kind);
        p->kind[p->depth++] = (char)kind;
        if ((int)p->depth < level)
            io_puts(&p->w, "<li>");
    }
    io_puts(&p->w, "<li>");
}

static void one_para(Pub *p, const TxStore *t, u32 at, u32 end)
{
    const u16 style = tx_attr(t, end) & TXP_STYLE;
    const char *tag = "p", *cell;
    int level = 0, kind = 'u';

    if (style >= TXS_LI && style <= TXS_LI3)
        level = style - TXS_LI + 1;
    if (style >= TXS_OL && style <= TXS_OL3) {
        level = style - TXS_OL + 1;
        kind = 'o';
    }
    if (p->table && style != TXS_TR && style != TXS_TH) {
        io_puts(&p->w, "</table>\n");
        p->table = 0;
    }
    if (level > 0) {
        open_item(p, level, kind);
        put_para(p, t, at, end, NULL);
        return;
    }
    close_lists(p, 0);
    if (style == TXS_TR || style == TXS_TH) {
        cell = style == TXS_TH ? "th" : "td";
        if (!p->table)
            io_puts(&p->w, "<table border=\"1\">\n");
        p->table = 1;
        io_printf(&p->w, "<tr><%s>", cell);
        put_para(p, t, at, end, cell);
        io_printf(&p->w, "</%s></tr>\n", cell);
        return;
    }
    if (at == end)
        return;
    if (style == TXS_TITLE)
        tag = "h1";
    else if (style >= TXS_H1 && style <= TXS_H4)
        tag = style == TXS_H1 ? "h1" : style == TXS_H2 ? "h2"
            : style == TXS_H3 ? "h3" : "h4";
    else if (style == TXS_CODE)
        tag = "pre";
    if (style == TXS_QUOTE)
        io_puts(&p->w, "<blockquote>");
    io_printf(&p->w, "<%s>", tag);
    put_para(p, t, at, end, NULL);
    io_printf(&p->w, "</%s>", tag);
    if (style == TXS_QUOTE)
        io_puts(&p->w, "</blockquote>");
    io_putc(&p->w, '\n');
}

/* ================= pages ================= */

static void head(Pub *p, const char *title)
{
    io_puts(&p->w, "<!DOCTYPE html PUBLIC \"-//W3C//DTD HTML 4.01 "
            "Transitional//EN\"\n \"http://www.w3.org/TR/html4/loose.dtd\">\n"
            "<html>\n<head>\n<meta http-equiv=\"Content-Type\" "
            "content=\"text/html; charset=US-ASCII\">\n<title>");
    put_text(&p->w, title);
    io_puts(&p->w, "</title>\n</head>\n<body>\n");
}

/* The notes that link to this one. */
static void back(Pub *p, u16 id, const char *title)
{
    char other[NT_TITLE];
    const u32 hash = nt_hash(title);
    u16 row, from;
    int n = 0;

    for (row = 0; (row = nt_linking(p->b, hash, row, &from)) != NT_NONE;
         row++) {
        if (from == id)
            continue;
        if (n++ == 0) {
            io_puts(&p->w, "<hr>\n<p>");
            put_text(&p->w, tui_str(STR_NT_H_BACK));
        }
        io_puts(&p->w, n == 1 ? ": " : ", ");
        nt_str(p->b, from, NT_S_TITLE, other, sizeof other);
        put_page_link(p, from, other);
    }
    if (n > 0)
        io_puts(&p->w, "</p>\n");
}

static int note_page(Pub *p, u16 id)
{
    char title[NT_TITLE], name[OS_NAME_MAX], html[OS_NAME_MAX + 8];
    TxDoc *tx;
    OsFile f;
    u32 at, end;
    int rc = nt_path(p->b, id, p->from, sizeof p->from);

    if (rc == GE_OK)
        rc = wr_read_file(&tx, p->from, WF_GW, 0);
    if (rc != GE_OK)
        return rc;
    nt_str(p->b, id, NT_S_TITLE, title, sizeof title);
    nt_str(p->b, id, NT_S_NAME, name, sizeof name);
    page_name(name, html, sizeof html);
    rc = open_file(p, html, &f);
    if (rc == GE_OK) {
        head(p, title);
        io_printf(&p->w, "<p><a href=\"index%s\">", ext());
        put_text(&p->w, tui_str(STR_NT_H_INDEX));
        io_puts(&p->w, "</a></p>\n");
        p->depth = p->table = 0;
        p->nbox = nt_boxes(tx->text, p->box, p->done, BOXES);
        for (at = 0; at < tx_len(tx->text); at = end + 1) {
            end = tx_para_end(tx->text, at);
            one_para(p, tx->text, at, end);
        }
        close_lists(p, 0);
        if (p->table)
            io_puts(&p->w, "</table>\n");
        back(p, id, title);
        io_puts(&p->w, "</body>\n</html>\n");
        rc = close_file(p, f, p->rc);
    }
    tx_doc_free(tx);
    return rc;
}

static int index_page(Pub *p)
{
    char name[OS_NAME_MAX], title[NT_TITLE], tags[NT_TAGS];
    OsFile f;
    u16 i, id;
    int rc;

    gus_strlcpy(name, "index", sizeof name);
    gus_strlcat(name, ext(), sizeof name);
    rc = open_file(p, name, &f);
    if (rc != GE_OK)
        return rc;
    head(p, os_path_base(p->b->dir));
    io_puts(&p->w, "<h1>");
    put_text(&p->w, os_path_base(p->b->dir));
    io_puts(&p->w, "</h1>\n<ul>\n");
    for (i = 0; i < p->b->n; i++) {
        id = nt_row(p->b, i);
        nt_str(p->b, id, NT_S_TITLE, title, sizeof title);
        nt_str(p->b, id, NT_S_TAGS, tags, sizeof tags);
        io_puts(&p->w, "<li>");
        put_page_link(p, id, title);
        if (tags[0]) {
            io_puts(&p->w, " - ");
            put_text(&p->w, tags);
        }
        io_puts(&p->w, "</li>\n");
    }
    io_puts(&p->w, "</ul>\n</body>\n</html>\n");
    return close_file(p, f, GE_OK);
}

int nt_publish(NtBook *b, const char *dir, int (*progress)(u16 permille),
               u16 *files, u16 *lost)
{
    Pub *p = (Pub *)mem_pcalloc(sizeof *p);
    int rc = GE_NOMEM;
    u16 i;

    *files = *lost = 0;
    if (p != NULL)
        p->buf = (u8 *)mem_palloc(BUF);
    if (p != NULL && p->buf != NULL) {
        p->b = b;
        p->dir = dir;
        nt_book_finish(b);
        nt_filter(b, "");
        nt_book_finish(b);
        rc = os_mkdir(dir);
        rc = rc == GE_EXISTS ? GE_OK : rc;
        for (i = 0; i < b->n && rc == GE_OK; i++) {
            if (progress != NULL &&
                progress((u16)((u32)i * 1000 / b->n)) != GE_OK)
                rc = GE_CANCEL;
            else
                rc = note_page(p, nt_row(b, i));
        }
        if (rc == GE_OK)
            rc = index_page(p);
        *files = p->files;
        *lost = p->lost;
        mem_pfree(p->buf);
    }
    mem_pfree(p);
    return rc;
}

int nt_publish_ask(Notes *n, const char *dir)
{
    char path[GUS_PATH_MAX], title[40], label[40], shown[100];
    u16 files, lost;
    int rc;

    if (nt_save(n) != GE_OK)
        return GE_IO;
    if (dir != NULL) {
        gus_strlcpy(path, dir, sizeof path);
    } else {
        rc = os_path_join(path, sizeof path, app_start_dir(),
                          "www");
        gus_strlcpy(title, tui_str(STR_NT_PUBLISH), sizeof title);
        gus_strlcpy(label, tui_str(STR_NT_PUBLISH_DIR), sizeof label);
        (void)os_path_show(path);
        if (rc != GE_OK || tui_prompt_file(title, label, path,
                                             sizeof path) != IDOK ||
            path[0] == 0)
            return GE_CANCEL;
    }
    /* What is waiting to be written has to be in the files. */
    nt_keep_end(n);
    tui_progress_begin(tui_str(STR_NT_PUBLISH), path);
    rc = nt_publish(&n->book, path, tui_progress_update, &files, &lost);
    tui_progress_end();
    n->book.low = 0;
    nt_list_changed(n);
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_NT_PUBLISHED),
                    app_path_fit(shown, sizeof shown, path,
                                 tui_str(STR_NT_PUBLISHED)));
    else if (rc != GE_CANCEL)
        nt_error(STR_NT_CANNOT_PUBLISH, path, rc);
    if (rc == GE_OK && lost > 0)
        tui_msgboxf(tui_str(STR_NT_PUBLISH), TUI_MB_OK,
                    tui_str(STR_NT_PUB_LOST), (unsigned)lost);
    return rc;
}

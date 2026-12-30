/* ntbatch.c -- notes on the command line (design rule 12, NT-5): listing,
 * showing, adding, export. Exit status 0, or 1 after a line on standard
 * error. */
#include "nt_int.h"
#include "wr_int.h"
#include "gusres.h"
#include <string.h>

#define BUF 2048U

typedef struct Args {
    const char *what;           /* the option that says what to do */
    const char *arg;            /* what stands alone */
    const char *book, *title, *tags, *out, *format;
} Args;

/* ================= output ================= */

static int complain(u16 fmt, const char *what, int status)
{
    char buf[200];

    gus_fmt(buf, sizeof buf, tui_str(fmt), what, nt_reason(status));
    gus_strlcat(buf, os_names_83() ? "\r\n" : "\n", sizeof buf);
    (void)os_write(OS_STDERR, buf, (u16)strlen(buf));
    return 1;
}

/* Text with '\n' as the system ends lines. */
static void put_text(IoWr *w, const char *s)
{
    for (; *s; s++) {
        if (*s == '\n' && os_names_83())
            io_putc(w, '\r');
        io_putc(w, (u8)*s);
    }
}

/* ================= the notebook ================= */

/* Reads the list; NULL after a message. */
static NtBook *read_book(const Args *a)
{
    char dir[GUS_PATH_MAX];
    NtBook *b = (NtBook *)mem_palloc(sizeof *b);
    char root[GUS_PATH_MAX];
    const char *book = a->book != NULL ? a->book : nt_book_name();
    OsStat st;
    int rc = nt_root(root, sizeof root);

    /* A name typed wrong does not make a notebook. */
    if (rc == GE_OK)
        rc = os_path_join(dir, sizeof dir, root, book);
    if (rc == GE_OK && a->book != NULL)
        rc = os_stat(dir, &st);
    if (rc == GE_OK)
        rc = nt_book_dir(dir, sizeof dir, book);
    if (rc == GE_OK)
        rc = b != NULL ? nt_book_open(b, dir, NT_BY_DATE) : GE_NOMEM;
    if (rc != GE_OK) {
        mem_pfree(b);
        complain(STR_NT_B_BOOK, book, rc);
        return NULL;
    }
    nt_book_finish(b);
    return b;
}

static void end_book(NtBook *b)
{
    if (b->dirty)
        (void)nt_book_save(b);  /* spares reading the notes again */
    nt_book_close(b);
    mem_pfree(b);
}

/* Lines "file TAB date TAB title TAB tags"; arg: a filter. */
static int list(const Args *a)
{
    char date[12], text[NT_TAGS];
    u8 buf[256];
    u32 mtime;
    NtBook *b = read_book(a);
    GusDate d;
    IoWr w;
    u16 i, id;

    if (b == NULL)
        return 1;
    if (a->arg != NULL)
        nt_filter(b, a->arg);
    nt_book_finish(b);
    io_wr_file(&w, OS_STDOUT, buf, sizeof buf);
    for (i = 0; i < nt_rows(b); i++) {
        id = nt_row(b, i);
        nt_flags(b, id, &mtime);
        gus_date_from_time(mtime + (u32)os_tz_offset(mtime), &d);
        gus_fmt_date(date, &d);
        nt_str(b, id, NT_S_NAME, text, sizeof text);
        io_puts(&w, text);
        io_putc(&w, '\t');
        io_puts(&w, date);
        io_putc(&w, '\t');
        nt_str(b, id, NT_S_TITLE, text, sizeof text);
        io_puts(&w, text);
        io_putc(&w, '\t');
        nt_str(b, id, NT_S_TAGS, text, sizeof text);
        io_puts(&w, text);
        put_text(&w, "\n");
    }
    end_book(b);
    return io_flush(&w) == GE_OK ? 0 : 1;
}

/* One note, or all of the notebook, in a format. */
static int show(const Args *a, int all)
{
    const int fmt = a->format != NULL ? wr_format(a->format)
                                      : all ? WF_MD : WF_TXT;
    char path[GUS_PATH_MAX];
    NtBook *b;
    TxDoc *tx;
    OsFile f = OS_STDOUT;
    u8 *buf;
    IoWr w;
    int rc = GE_OK, rc2;

    if (fmt != WF_TXT && fmt != WF_MD && fmt != WF_GW)
        return complain(STR_NT_B_VALUE, a->format, 0);
    if (!all && a->arg == NULL)
        return complain(STR_NT_B_NOVALUE, a->what, 0);
    b = read_book(a);
    if (b == NULL)
        return 1;
    if (!all) {
        rc = nt_path(b, nt_id_titled(b, a->arg), path, sizeof path);
    }
    buf = (u8 *)mem_palloc(BUF);
    if (rc == GE_OK && buf == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK && a->out != NULL) {
        f = os_open(a->out, OS_WR | OS_CREATE | OS_TRUNC);
        rc = f < 0 ? f : GE_OK;
    }
    if (rc == GE_OK) {
        io_wr_file(&w, f, buf, BUF);
        if (all) {
            rc = nt_export_book(b, &w, fmt, NULL);
        } else if ((rc = wr_read_file(&tx, path, WF_GW, 0)) == GE_OK) {
            rc = wr_write(tx, &w, fmt, 0);
            tx_doc_free(tx);
        }
        if (rc == GE_OK)
            rc = io_flush(&w);
        rc2 = f != OS_STDOUT ? os_close_sync(f) : GE_OK;
        if (rc == GE_OK)
            rc = rc2;
    }
    mem_pfree(buf);
    end_book(b);
    return rc == GE_OK ? 0 : complain(STR_NT_B_READ, all ? "" : a->arg, rc);
}

#ifdef GUS_FULL
/* The notebook as HTML pages in a directory. */
static int publish(const Args *a)
{
    NtBook *b;
    u16 files, lost;
    int rc;

    if (a->arg == NULL)
        return complain(STR_NT_B_NOVALUE, a->what, 0);
    b = read_book(a);
    if (b == NULL)
        return 1;
    rc = nt_publish(b, a->arg, NULL, &files, &lost);
    end_book(b);
    if (rc == GE_OK && lost > 0) {
        char buf[160];

        gus_fmt(buf, sizeof buf, tui_str(STR_NT_PUB_LOST), (unsigned)lost);
        gus_strlcat(buf, "\n", sizeof buf);
        os_write(OS_STDERR, buf, (u16)strlen(buf));
        return 1;
    }
    return rc == GE_OK ? 0 : complain(STR_NT_B_PUBLISH, a->arg, rc);
}
#endif

/* ================= adding ================= */

/* The text is arg or comes from standard input; without a title its first
 * line is that. Prints the path of the note. */
static int add(const Args *a)
{
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX], title[NT_TITLE];
    char *buf = (char *)mem_palloc(BUF);
    DocOpenInfo info;
    Doc *d;
    u16 n = 0, skip = 0;
    i16 k;
    int rc = nt_book_dir(dir, sizeof dir, a->book);

    if (buf == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK && a->arg != NULL)
        n = GUS_MIN(gus_strlcpy(buf, a->arg, BUF), BUF - 1);
    while (rc == GE_OK && a->arg == NULL && n < BUF - 1) {
        k = os_read(OS_STDIN, buf + n, (u16)(BUF - 1 - n));
        if (k <= 0) {
            rc = k;
            break;
        }
        n = (u16)(n + k);
    }
    if (rc == GE_OK) {
        buf[n] = 0;
        title[0] = 0;
        if (a->title != NULL)
            gus_strlcpy(title, a->title, sizeof title);
        else {
            skip = (u16)strcspn(buf, "\r\n");
            gus_strlcpy(title, buf, (u16)GUS_MIN(skip + 1, NT_TITLE));
            if (skip >= NT_TITLE)
                skip = 0;       /* cut: the text has all of it */
            else
                skip = (u16)(skip + strspn(buf + skip, "\r\n"));
        }
        rc = n == 0 && title[0] == 0 ? GE_EOF
            : nt_create(dir, title, buf + skip, a->tags, path, sizeof path);
    }
    /* More than a buffer: the rest is appended. */
    if (rc == GE_OK && a->arg == NULL && n == BUF - 1) {
        rc = nt_doc_open(&d, path, DOC_NOJOURNAL, &info);
        while (rc == GE_OK && (k = os_read(OS_STDIN, buf, BUF)) != 0)
            rc = k < 0 ? k : nt_append(d, buf, (u16)k);
        if (rc == GE_OK)
            rc = doc_save(d);
        doc_close(d);
    }
    mem_pfree(buf);
    if (rc != GE_OK)
        return complain(STR_NT_B_ADD, "", rc);
    gus_strlcat(path, os_names_83() ? "\r\n" : "\n", sizeof path);
    return os_write(OS_STDOUT, path, (u16)strlen(path)) > 0 ? 0 : 1;
}

/* ================= the command line ================= */

static int help(void)
{
    u8 buf[128];
    IoWr w;

    io_wr_file(&w, OS_STDOUT, buf, sizeof buf);
    put_text(&w, tui_str(STR_NT_USAGE));
    return io_flush(&w) == GE_OK ? 0 : 1;
}

/* Returns 0, or 1 after a message. */
static int parse(Args *a, int argc, char **argv)
{
    static const char *const what[] = {
        "--list", "--cat", "--add", "--export", "--help"
#ifdef GUS_FULL
        , "--publish"
#endif
    };
    static const char *const valued[] = {
        "--book", "--title", "--tags", "-o", "--format"
    };
    const char **value[5];
    u16 k;
    int i;

    memset(a, 0, sizeof *a);
    value[0] = &a->book;
    value[1] = &a->title;
    value[2] = &a->tags;
    value[3] = &a->out;
    value[4] = &a->format;
    for (i = 1; i < argc; i++) {
        for (k = 0; k < GUS_COUNT(what); k++)
            if (strcmp(argv[i], what[k]) == 0)
                break;
        if (k < GUS_COUNT(what)) {
            a->what = what[k];
            continue;
        }
        for (k = 0; k < GUS_COUNT(valued); k++)
            if (strcmp(argv[i], valued[k]) == 0)
                break;
        if (k < GUS_COUNT(valued)) {
            if (++i >= argc)
                return complain(STR_NT_B_NOVALUE, valued[k], 0);
            *value[k] = argv[i];
        } else if (argv[i][0] == '-' && argv[i][1] == '-') {
            return complain(STR_NT_B_OPTION, argv[i], 0);
        } else if (a->arg != NULL) {
            return complain(STR_NT_B_MANY, argv[i], 0);
        } else {
            a->arg = argv[i];
        }
    }
    return a->what == NULL ? complain(STR_NT_B_WHAT, "", 0) : 0;
}

int nt_batch(int argc, char **argv)
{
    Args a;

    if (parse(&a, argc, argv) != 0)
        return 1;
    if (strcmp(a.what, "--help") == 0)
        return help();
    if (strcmp(a.what, "--list") == 0)
        return list(&a);
    if (strcmp(a.what, "--add") == 0)
        return add(&a);
    if (strcmp(a.what, "--cat") == 0)
        return show(&a, 0);
#ifdef GUS_FULL
    if (strcmp(a.what, "--publish") == 0)
        return publish(&a);
#endif
    if (a.format == NULL)
        a.format = a.arg;       /* --export md */
    return show(&a, 1);
}

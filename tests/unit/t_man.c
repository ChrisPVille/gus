/* t_man.c -- the printed manual (TK-10) and the key map checker (TK-6). */
#include "gus.h"
#include "gtest.h"
#include "gusmem.h"
#include "gusos.h"
#include "guscore.h"
#include "gusio.h"
#include "app_int.h"
#include "appman.h"
#include "appacc.h"
#include "appclip.h"
#include "tui_int.h"
#include <stdlib.h>

#ifdef GUS_UNIX
extern int putenv(char *);
#endif

static const GusModule none = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };
const GusModule *const gus_modules[] = { &help_module, &keys_module, &none };

static int batch(const GusModule *m, const char *a, const char *b,
                 const char *c, const char *d)
{
    static char words[5][80];
    const char *from[5];
    char *argv[6];
    int n;

    from[0] = m->name;
    from[1] = a;
    from[2] = b;
    from[3] = c;
    from[4] = d;
    for (n = 0; n < 5 && from[n] != NULL; n++) {
        gus_strlcpy(words[n], from[n], sizeof words[n]);
        argv[n] = words[n];
    }
    argv[n] = NULL;
    return m->batch(n, argv);
}

static void write_file(const char *path, const char *text)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, text, (u16)strlen(text)), (long)strlen(text));
    CHECK_EQ(os_close(f), GE_OK);
}

/* ---- the book as text ---- */

/* The first page after page `from` on which a line begins with the text (behind
 * blanks), and that line; 0: none. A text that begins with '*' may be anywhere
 * in the line. */
static u16 page_of(const char *path, const char *text, u16 from, char *line,
                   u16 size)
{
    static u8 buf[512];
    OsFile f = os_open(path, OS_RD);
    u16 page = 1, i;
    IoRd r;
    i16 n;

    CHECK(f >= 0);
    io_rd_file(&r, f, buf, sizeof buf);
    while ((n = io_get_line(&r, line, size, NULL)) >= 0) {
        for (i = 0; line[i] == ' ' || line[i] == '\f' || line[i] == '\r'; i++)
            page = (u16)(page + (line[i] == '\f'));
        if (page > from &&
            (*text == '*' ? gus_strstr(line, text + 1, 0) != NULL
             : strncmp(line + i, text, strlen(text)) == 0)) {
            os_close(f);
            return page;
        }
    }
    os_close(f);
    return 0;
}

/* The number at the end of a line. */
static u16 last_number(const char *s)
{
    u16 n = (u16)strlen(s);
    i32 v = 0;

    while (n > 0 && !gus_isdigit((u8)s[n - 1]))
        n--;
    while (n > 0 && gus_isdigit((u8)s[n - 1]))
        n--;
    (void)gus_atoi(s + n, &v);
    return (u16)v;
}

/* The list of the chapters takes some pages. */
static int in_contents(u16 page, u16 contents)
{
    return page >= contents && page < contents + 4;
}

/* Lines of the text that say `text` and nothing else, and those with a carriage
 * return before the end: a printer's way to make something bold. */
static u16 lines_of(const char *path, const char *text, u16 *over)
{
    static u8 buf[512];
    char line[200];
    OsFile f = os_open(path, OS_RD);
    u16 i, n, found = 0;
    IoRd r;

    CHECK(f >= 0);
    io_rd_file(&r, f, buf, sizeof buf);
    *over = 0;
    while (io_get_line(&r, line, sizeof line, NULL) >= 0) {
        for (i = 0; line[i] == ' ' || line[i] == '\f'; i++)
            ;
        n = (u16)strlen(line);
        while (n > i && line[n - 1] == '\r')
            line[--n] = 0;
        *over = (u16)(*over + (strchr(line, '\r') != NULL));
        found = (u16)(found + (strcmp(line + i, text) == 0));
    }
    os_close(f);
    return found;
}

static void test_text(void)
{
    char line[200];
    u16 contents, keys, windows, index, over;

    CHECK_EQ(batch(&help_module, "--export", "text", "-o", "man.txt"), 0);
    CHECK_EQ(page_of("man.txt", "Version " GUS_VERSION_STR, 0, line,
                     sizeof line), 1);
    /* A file to read has each heading once (UX2-137), and its contents say of
     * which program a page is that stands with those of another. */
    CHECK_EQ(lines_of("man.txt", "Shared Documents", &over), 1);
    CHECK_EQ(over, 0);
    CHECK(page_of("man.txt", "Import and Export (Cards)", 1, line, sizeof line) > 0);
    CHECK(page_of("man.txt", "Export and Import (Show)", 1, line, sizeof line) > 0);
    CHECK_EQ(page_of("man.txt", "Export and Import  ", 1, line, sizeof line), 0);
    contents = page_of("man.txt", "Contents", 0, line, sizeof line);
    CHECK_EQ(contents, 2);
    /* A chapter is on the page that the contents name. */
    CHECK(in_contents(page_of("man.txt", "Keys", contents - 1, line, sizeof line), contents));
    keys = last_number(line);
    CHECK(keys > contents);
    CHECK(page_of("man.txt", "Keys", (u16)(keys - 1), line, sizeof line)
          == keys);
    CHECK(in_contents(page_of("man.txt", "Windows", contents - 1, line, sizeof line), contents));
    windows = last_number(line);
    CHECK(windows > keys);
    CHECK(page_of("man.txt", "Windows", (u16)(windows - 1), line, sizeof line)
          == windows);
    /* A link names the page of its topic. */
    index = page_of("man.txt", "Index", windows, line, sizeof line);
    CHECK(index > windows);
    CHECK(in_contents(page_of("man.txt", "Calculator", contents - 1, line,
                     sizeof line), contents));
    CHECK(page_of("man.txt", "*Windows, ", (u16)(index - 1), line,
                  sizeof line) >= index);
    /* The modules are chapters, though the contents page of this help does not
     * name them all: their rows are not indented. */
    CHECK(page_of("man.txt", "Write", contents - 1, line, sizeof line) > 0);
    CHECK(strncmp(line, "  Write ", 8) == 0);
    /* No page is unknown. */
    CHECK_EQ(page_of("man.txt", "*(page ?", 0, line, sizeof line), 0);
    CHECK_EQ(page_of("man.txt", "*Contents, ", (u16)(index - 1), line, sizeof line), 0);
    os_remove("man.txt");
}

/* ---- as PDF: links and outline ---- */

static void test_pdf(void)
{
    static u8 buf[512];
    static char line[400];
    OsFile f;
    IoRd r;
    u16 links = 0, heads = 0, first = 1;
    i16 n;

    pr_compress = 0;
    CHECK_EQ(batch(&help_module, "--export", "pdf", "-o", "man.pdf"), 0);
    f = os_open("man.pdf", OS_RD);
    CHECK(f >= 0);
    io_rd_file(&r, f, buf, sizeof buf);
    while ((n = io_get_line(&r, line, sizeof line, NULL)) >= 0 ||
           n == GE_TOOBIG) {
        if (first)
            CHECK(strncmp(line, "%PDF-1.4", 8) == 0);
        first = 0;
        links = (u16)(links + (gus_strstr(line, "/Link", 0) != NULL));
        heads = (u16)(heads + (gus_strstr(line, "/Title", 0) != NULL));
    }
    os_close(f);
    CHECK(links > 100);
    CHECK(heads > 40);
    os_remove("man.pdf");
    pr_compress = 1;
}

/* ---- the command line ---- */

static void test_batch(void)
{
    CHECK_EQ(batch(&help_module, "--export", "doc", NULL, NULL), 1);
    CHECK_EQ(batch(&help_module, "--export", NULL, NULL, NULL), 1);
    CHECK_EQ(batch(&help_module, "--what", "x", NULL, NULL), 1);
    CHECK_EQ(batch(&help_module, "nosuchtopic", NULL, NULL, NULL), 1);
    CHECK_EQ(batch(&help_module, "keys", "-o", "keys.txt", NULL), 0);
    {
        char line[200];

        CHECK_EQ(page_of("keys.txt", "Keys", 0, line, sizeof line), 1);
        CHECK_EQ(page_of("keys.txt", "Alt+F10", 0, line, sizeof line), 1);
        CHECK(gus_strstr(line, "command palette", 0) != NULL);
        CHECK(strchr(line, HLP_LINK) == NULL);
    }
    os_remove("keys.txt");
}

/* ---- key maps ---- */

static int check(const char *text)
{
    write_file("my.gk", text);
    return batch(&keys_module, "--check", "my.gk", NULL, NULL);
}

static void test_keys(void)
{
    CHECK_EQ(check("# mine\n\n* F5 window.zoom\nKC_EDIT Ctrl+K X app.quit\n"
                   "* F9 macro.play letter\n"), 0);
    CHECK_EQ(check("* F5 window.zoom\n* F5 window.next\n"), 0);  /* a note */
    CHECK_EQ(check("* F55 window.zoom\n"), 1);
    CHECK_EQ(check("KC_NONE F5 window.zoom\n"), 1);
    CHECK_EQ(check("* F5 window.zooom\n"), 1);
    CHECK_EQ(check("* F5\n"), 1);
    CHECK_EQ(check("* Ctrl+K X app.quit\n* Ctrl+K app.menu\n"), 1);
    CHECK_EQ(check("* Ctrl+K app.menu\n* Ctrl+K X app.quit\n"), 1);
    CHECK_EQ(check("* Ctrl+S file.save\n"), 0);
    os_remove("my.gk");
    CHECK_EQ(batch(&keys_module, "--check", "none.gk", NULL, NULL), 1);
    CHECK_EQ(batch(&keys_module, "--list", "wordstar", NULL, NULL), 0);
    CHECK_EQ(batch(&keys_module, "--list", "emacs", NULL, NULL), 1);
    CHECK_EQ(batch(&keys_module, "--maps", NULL, NULL, NULL), 0);
    CHECK_EQ(batch(&keys_module, "--foo", NULL, NULL, NULL), 1);
}

/* What --list prints is what --check and the program read: every binding of
 * every map goes through a line of text and comes back. */
static void test_round_trip(void)
{
    char first[20], key[20], line[160];
    TuiKeyLine a, b;
    u16 m, k, n = 0;

    for (m = 0; *tui_keymap_name(m); m++)
        for (k = 0; tui_keymap_entry(m, k, &a); k++, n++) {
            first[0] = 0;
            if (a.first)
                tui_key_name(a.first, first, sizeof first);
            tui_key_name(a.key, key, sizeof key);
            gus_fmt(line, sizeof line, "%s %s %s %s \"%s\"",
                    a.context ? tui_res_context(a.context) : "*", first, key,
                    a.cmd ? tui_cmd_name(a.cmd) : "none",
                    a.arg != NULL ? a.arg : "");
            CHECK_EQ(tui_key_line(line, &b), GE_OK);
            CHECK_EQ(b.context, a.context);
            CHECK_EQ(b.first, a.first);
            CHECK_EQ(b.key, a.key);
            CHECK_EQ(b.cmd, a.cmd);
        }
    CHECK(n > 500);
    tui_keymap_free();
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char home[] = "HOME=.";

    putenv(home);
#endif
    os_init(argc, argv);
    CHECK_EQ(mem_init(300000UL, 100000UL, 0), GE_OK);
    GT_RUN(test_text);
    GT_RUN(test_pdf);
    GT_RUN(test_batch);
    GT_RUN(test_keys);
    GT_RUN(test_round_trip);
    app_settings_free();
    tui_res_free();
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}

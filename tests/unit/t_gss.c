/* t_gss.c -- style sheets: the built-in defaults, every key of
 * docs/formats/gss.md, bad input, and where a document's sheet is found. */
#include "gtest.h"
#include "gusstyle.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"

#ifdef GUS_UNIX
extern int putenv(char *);          /* not declared in strict C89 mode */
#endif

static GssSheet *sheet;
static u16 unknown;

static char *add_len(char *q, const char *key, PrLen v)
{
    return q + gus_fmt(q, 24, " %s%ld", key, (long)v);
}

/* The print settings as text: font, size/leading in millipoints, then what
 * differs from nothing. */
static const char *show_print(const char *style)
{
    static const char *const align[] = { "", " center", " right", " justify" };
    static const char *const marker[] = {
        "", " bullet", " dash", " number", " alpha"
    };
    static char buf[240];
    const GssPrint *p = gss_print(sheet, style);
    char *q = buf;

    q += gus_fmt(q, 60, "%s %ld/%ld", pr_font_name(p->font), (long)p->size,
                 (long)p->leading);
    if (p->space_before != 0)
        q = add_len(q, "before=", p->space_before);
    if (p->space_after != 0)
        q = add_len(q, "after=", p->space_after);
    if (p->indent_left != 0)
        q = add_len(q, "left=", p->indent_left);
    if (p->indent_right != 0)
        q = add_len(q, "right=", p->indent_right);
    if (p->indent_first != 0)
        q = add_len(q, "first=", p->indent_first);
    gus_fmt(q, 80, "%s%s%s%s%s%s%s", align[p->align], marker[p->marker],
            p->keep_next ? " keep" : "", p->break_before ? " break" : "",
            p->widow_ctl ? "" : " nowidow", p->row ? " row" : "",
            p->header_row ? " head" : "");
    return buf;
}

static const char *show_screen(const char *style)
{
    static const char *const name[] = {
        "bold ", "under ", "dim ", "upper ", "center ", "number ", "alpha ",
        "row "
    };
    static char buf[120];
    const GssScreen *s = gss_screen(sheet, style);
    u16 i;

    buf[0] = '\0';
    for (i = 0; i < 8; i++)
        if (s->flags & (1U << i))
            gus_strlcat(buf, name[i], sizeof buf);
    i = (u16)strlen(buf);
    gus_fmt(buf + i, (u16)(sizeof buf - i), "%d[%s]", (int)s->indent,
            s->prefix);
    return buf;
}

static int load(const char *text)
{
    IoRd r;

    unknown = 999;
    io_rd_mem(&r, (const u8 *)text, (u16)strlen(text));
    return gss_load(sheet, &r, &unknown);
}

/* Loads the header and these lines, which hold `bad` unknown things. */
static void body(const char *lines, u16 bad)
{
    static char buf[2000];

    gus_fmt(buf, sizeof buf, "%%gus style 1\n%s", lines);
    CHECK_EQ(load(buf), GE_OK);
    CHECK_EQ(unknown, bad);
    if (unknown != bad)
        printf("  in: %s\n", lines);
}

/* ---- defaults ---- */

typedef struct Want {
    const char *name, *print, *screen;
} Want;

static const Want defaults[] = {
    { "p", "Times-Roman 11000/13000 after=6000", "0[]" },
    { "title", "Helvetica-Bold 24000/28000 after=18000 center",
      "bold upper center 0[]" },
    { "h1", "Helvetica-Bold 18000/22000 before=18000 after=9000 keep",
      "bold upper 0[]" },
    { "h2", "Helvetica-Bold 14000/17000 before=14000 after=6000 keep",
      "bold 0[]" },
    { "h3", "Helvetica-Bold 12000/15000 before=12000 after=4000 keep",
      "bold under 0[]" },
    { "h4", "Helvetica-BoldOblique 11000/13000 before=10000 after=3000 keep",
      "under 0[]" },
    { "li", "Times-Roman 11000/13000 after=2000 left=18000 first=-12000 "
      "bullet", "2[* ]" },
    { "li2", "Times-Roman 11000/13000 after=2000 left=36000 first=-12000 "
      "dash", "4[- ]" },
    { "li3", "Times-Roman 11000/13000 after=2000 left=54000 first=-12000 "
      "bullet", "6[* ]" },
    { "ol", "Times-Roman 11000/13000 after=2000 left=18000 first=-18000 "
      "number", "number 2[]" },
    { "ol2", "Times-Roman 11000/13000 after=2000 left=36000 first=-18000 "
      "alpha", "alpha 4[]" },
    { "ol3", "Times-Roman 11000/13000 after=2000 left=54000 first=-18000 "
      "number", "number 6[]" },
    { "quote", "Times-Italic 11000/13000 after=6000 left=24000 right=24000",
      "4[]" },
    { "code", "Courier 9000/11000 left=12000 nowidow", "dim 0[]" },
    { "caption", "Helvetica 9000/11000 after=9000 center",
      "dim center 0[]" },
    /* gss.md gives no spacing for rows: see gsssheet.c. */
    { "tr", "Times-Roman 10000/12000 before=2000 after=2000 row", "row 0[]" },
    { "th", "Times-Bold 10000/12000 before=2000 after=2000 row head",
      "bold row 0[]" }
};

static void check_defaults(void)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(defaults); i++) {
        CHECK_STR(show_print(defaults[i].name), defaults[i].print);
        CHECK_STR(show_screen(defaults[i].name), defaults[i].screen);
    }
}

static void test_defaults(void)
{
    CHECK_EQ(GUS_COUNT(defaults), TXS_USER);
    check_defaults();
}

static void test_unknown(void)
{
    const GssScreen *a, *b;
    char name[8];
    u16 i;

    CHECK_STR(show_print("table"), defaults[0].print);
    a = gss_screen(sheet, "table");
    b = gss_screen(sheet, "x");
    CHECK_STR(show_screen("table"), "dim 0[@table ]");
    CHECK_STR(show_screen("x"), "dim 0[@x ]");
    CHECK_STR(show_screen("sevench"), "dim 0[@sevench ]");
    CHECK_STR(show_screen("eightchr"), "dim 0[@eightch ]");
    /* Asking again gives the same address. */
    CHECK(gss_screen(sheet, "table") == a);
    CHECK(gss_screen(sheet, "x") == b);
    CHECK_STR(a->prefix, "@table ");
    /* More names than a document can have. */
    for (i = 0; i < 100; i++) {
        gus_fmt(name, sizeof name, "u%u", (unsigned)i);
        CHECK_EQ(gss_screen(sheet, name)->flags, GSS_S_DIM);
    }
    CHECK_EQ(gss_screen(sheet, NULL)->flags, GSS_S_DIM);
    CHECK_STR(show_print("u99"), defaults[0].print);
    /* It follows the sheet's p, and names that were asked for do not take
     * the room of styles. */
    body("@p size=12\n@u5 size=9\n", 0);
    CHECK_STR(show_print("table"), "Times-Roman 12000/13000 after=6000");
    CHECK_STR(show_print("u5"), "Times-Roman 9000/13000 after=6000");
    CHECK_STR(show_screen("u5"), "0[]");
}

/* ---- keys ---- */

static void test_keys(void)
{
    body("%name Report\n"
         "\n"
         "@p      font=times size=10.5 lead=12.75 align=justify after=6\n"
         "@h1     font=helv-bold size=18 lead=22 before=18.125 after=9 keep "
         "screen=bold,upper\r\n"
         "@li\tfont=times size=11 lead=13 left=18 first=-12.5 marker=bullet\n"
         "@code   font=courier size=9 lead=11 left=18 screen=dim\n"
         "@mine   base=quote left=36 right=36\n"
         "@last break widow=off font=helv-bolditalic align=right right=.5", 0);
    CHECK_STR(show_print("p"),
              "Times-Roman 10500/12750 after=6000 justify");
    CHECK_STR(show_print("h1"), "Helvetica-Bold 18000/22000 before=18125 "
              "after=9000 keep");
    /* A style that was only asked for is not one of the sheet's. */
    gss_screen(sheet, "stranger");
    CHECK_STR(gss_style_name(sheet, 0), "mine");
    CHECK_STR(gss_style_name(sheet, 1), "last");
    CHECK(gss_style_name(sheet, 2) == NULL);
    CHECK_STR(show_print("li"), "Times-Roman 11000/13000 after=2000 "
              "left=18000 first=-12500 bullet");
    CHECK_STR(show_print("code"), "Courier 9000/11000 left=18000 nowidow");
    CHECK_STR(show_print("mine"), "Times-Italic 11000/13000 after=6000 "
              "left=36000 right=36000");
    CHECK_STR(show_screen("mine"), "4[]");
    CHECK_STR(show_print("last"), "Helvetica-BoldOblique 10500/12750 "
              "after=6000 right=500 right break nowidow");
    /* Untouched. */
    CHECK_STR(show_print("h2"), defaults[3].print);

    /* Another sheet starts from the defaults again. */
    body("", 0);
    check_defaults();
    CHECK_STR(show_print("mine"), defaults[0].print);
}

static void test_values(void)
{
    static const char *const font[][2] = {
        { "times", "Times-Roman" }, { "times-bold", "Times-Bold" },
        { "times-italic", "Times-Italic" },
        { "times-bolditalic", "Times-BoldItalic" },
        { "helv", "Helvetica" }, { "helv-italic", "Helvetica-Oblique" },
        { "courier-bold", "Courier-Bold" }
    };
    char buf[60];
    u16 i;

    for (i = 0; i < GUS_COUNT(font); i++) {
        gus_fmt(buf, sizeof buf, "@p font=%s\n", font[i][0]);
        body(buf, 0);
        CHECK_STR(pr_font_name(gss_print(sheet, "p")->font), font[i][1]);
    }
    body("@h1 keep=off\n@h2 keep=on break=on\n@h3 break=off widow=on\n"
         "@code widow\n@title align=left\n@quote align=center\n", 0);
    CHECK_EQ(gss_print(sheet, "h1")->keep_next, 0);
    CHECK_EQ(gss_print(sheet, "h2")->keep_next, 1);
    CHECK_EQ(gss_print(sheet, "h2")->break_before, 1);
    CHECK_EQ(gss_print(sheet, "h3")->break_before, 0);
    CHECK_EQ(gss_print(sheet, "code")->widow_ctl, 1);
    CHECK_EQ(gss_print(sheet, "title")->align, PR_ALIGN_LEFT);
    CHECK_EQ(gss_print(sheet, "quote")->align, PR_ALIGN_CENTER);
    /* Digits after the third decimal are dropped. */
    body("@p size=10.12399 lead=13. before=0.001 first=-0.5\n", 0);
    CHECK_STR(show_print("p"), "Times-Roman 10123/13000 before=1 after=6000 "
              "first=-500");
}

static void test_screen(void)
{
    body("@p screen=bold,under,dim,upper,center,indent=12,prefix=>>\n"
         "@li screen=dim\n@ol screen=\n@li2 screen=prefix=\n"
         "@h1 screen=none\n@tr screen=dim\n"
         "@ol2 screen=prefix=0123456789\n", 0);
    CHECK_STR(show_screen("p"), "bold under dim upper center 12[>>]");
    CHECK_STR(show_screen("li"), "dim 2[* ]");
    CHECK_STR(show_screen("ol"), "number 2[]");
    CHECK_STR(show_screen("li2"), "4[]");
    CHECK_STR(show_screen("h1"), "0[]");
    CHECK_STR(show_screen("tr"), "dim row 0[]");
    CHECK_STR(show_screen("ol2"), "4[012345678]");
    /* The marker shows on the screen as well, unless the line says more. */
    body("@a marker=number\n@b marker=alpha\n@c marker=dash\n"
         "@d marker=bullet screen=prefix=o\n@e screen=prefix=x marker=bullet\n"
         "@li marker=none\n", 0);
    CHECK_STR(show_screen("a"), "number 0[]");
    CHECK_STR(show_screen("b"), "alpha 0[]");
    CHECK_STR(show_screen("c"), "0[- ]");
    CHECK_STR(show_screen("d"), "0[o]");
    CHECK_STR(show_screen("e"), "0[x]");
    CHECK_STR(show_screen("li"), "2[]");
}

static void test_base(void)
{
    /* base= counts wherever it stands in the line, and means the style as
     * the sheet has it so far. */
    body("@quote left=30\n@a left=40 base=quote\n@b base=a right=7\n"
         "@h1 base=b\n@a size=8\n@num2 base=ol\n@steps base=th size=8\n", 0);
    CHECK_STR(show_print("b"), "Times-Italic 11000/13000 after=6000 "
              "left=40000 right=7000");
    CHECK_STR(show_print("h1"), "Times-Italic 11000/13000 after=6000 "
              "left=40000 right=7000");
    /* A second line starts afresh. */
    CHECK_STR(show_print("a"), "Times-Roman 8000/13000 after=6000");
    CHECK_STR(show_screen("num2"), "number 2[]");
    CHECK_STR(show_print("steps"), "Times-Bold 8000/12000 before=2000 "
              "after=2000 row head");
    body("@h1 size=40\n@h1 lead=50\n", 0);
    CHECK_STR(show_print("h1"), "Helvetica-Bold 18000/50000 before=18000 "
              "after=9000 keep");
    body("@a base=nowhere size=9\n@b base=\n@c base\n", 3);
    CHECK_STR(show_print("a"), "Times-Roman 9000/13000 after=6000");
}

/* ---- bad input ---- */

static void test_bad(void)
{
    static const char *const bad[] = {
        "size=abc", "size=", "size", "size=0", "size=-3", "size=0.5",
        "size=501", "lead=1.2.3", "lead=12pt", "after=-1", "before=2001",
        "left=99999999999", "first=-2001", "right=-", "right=.",
        "font=arial", "font=times-", "font=times-fat", "font=", "font",
        "align=middle", "marker=star", "keep=maybe", "widow=", "colour=red",
        "=3", "screen=blink", "screen=indent=", "screen=indent=99",
        "screen=indent=2x", "Size=12"
    };
    static char buf[1500];
    u16 i;

    for (i = 0; i < GUS_COUNT(bad); i++) {
        gus_fmt(buf, sizeof buf, "@p %s right=3\n", bad[i]);
        body(buf, 1);
        CHECK_STR(show_print("p"), "Times-Roman 11000/13000 after=6000 "
                  "right=3000");
        CHECK_STR(show_screen("p"), "0[]");
    }
    body("@p x=1 y=2 z screen=blink,bold,wink\n", 5);
    CHECK_STR(show_screen("p"), "bold 0[]");

    /* Lines that are no styles. */
    body("hello\n@\n@ p size=9\n@UPPER size=9\n@sixteencharacter size=9\n"
         "%other thing\n@fifteencharacte size=9\n", 5);
    CHECK_EQ(gss_print(sheet, "p")->size, PR_PT(11));
    CHECK_EQ(gss_print(sheet, "fifteencharacte")->size, PR_PT(9));

    /* A line that is too long loses its end, the next one is read. */
    strcpy(buf, "@p size=9 ");
    for (i = 0; i < 180; i++)
        strcat(buf, "keep  ");
    strcat(buf, "size=12\n@h1 size=7\n");
    body(buf, 1);
    CHECK_STR(show_print("p"), "Times-Roman 9000/13000 after=6000 keep");
    CHECK_EQ(gss_print(sheet, "h1")->size, PR_PT(7));
}

static void test_header(void)
{
    CHECK_EQ(load("%gus style 1\n@p size=9"), GE_OK);
    CHECK_EQ(load(""), GE_FORMAT);
    CHECK_EQ(load("%gus write 1\n@p size=8\n"), GE_FORMAT);
    CHECK_EQ(load("%gus style\n"), GE_FORMAT);
    CHECK_EQ(load("%gus style \n"), GE_FORMAT);
    CHECK_EQ(load("%gus style 1x\n"), GE_FORMAT);
    CHECK_EQ(load("@p size=8\n"), GE_FORMAT);
    CHECK_EQ(load("%gus style 2\n@p size=8\n"), GE_VERSION);
    CHECK_EQ(load("%gus style 10\n"), GE_VERSION);
    /* A refused stream changes nothing. */
    CHECK_EQ(gss_print(sheet, "p")->size, PR_PT(9));
    CHECK_EQ(load("%gus style 1"), GE_OK);
    CHECK_EQ(unknown, 0);
    CHECK_EQ(gss_print(sheet, "p")->size, PR_PT(11));
}

static void test_many(void)
{
    static char buf[1500];
    char *q = buf;
    IoRd r;
    u16 i;

    q += gus_fmt(q, 40, "%%gus style 1\n@p size=9\n");
    for (i = 0; i < TXS_MAX - TXS_USER; i++)
        q += gus_fmt(q, 40, "@s%u size=%u\n", (unsigned)i, (unsigned)i + 5);
    CHECK_EQ(load(buf), GE_OK);
    for (i = 0; i < TXS_MAX - TXS_USER; i++) {
        gus_fmt(buf + 1480, 20, "s%u", (unsigned)i);
        CHECK_EQ(gss_print(sheet, buf + 1480)->size, PR_PT(i + 5));
    }
    strcpy(q, "@onemore size=3\n");
    CHECK_EQ(load(buf), GE_TOOBIG);
    CHECK_EQ(gss_print(sheet, "p")->size, PR_PT(11));
    /* unknown may be NULL. */
    io_rd_mem(&r, (const u8 *)"%gus style 1\nhm\n", 16);
    CHECK_EQ(gss_load(sheet, &r, NULL), GE_OK);
}

/* Defaults of the sheet's own: what is read afterwards changes only what it
 * names, and an error brings them back. */
static void test_own_defaults(void)
{
    GssSheet *keep = sheet;
    static const char own[] = "%gus style 1\n@p size=20 lead=24\n"
        "@slide font=helv-bold size=36 screen=bold,prefix=#~\n@li base=p left=30\n";
    u32 before = mem_used();

    CHECK_EQ(gss_new(&sheet), GE_OK);
    CHECK_EQ(gss_set_defaults(sheet, own), GE_OK);
    CHECK_EQ(gss_print(sheet, "slide")->size, PR_PT(36));
    CHECK_EQ(gss_screen(sheet, "slide")->flags, GSS_S_BOLD);
    CHECK_STR(gss_screen(sheet, "slide")->prefix, "# ");
    CHECK_EQ(gss_print(sheet, "li")->indent_left, PR_PT(30));
    CHECK_EQ(load("%gus style 1\n@slide size=30\n@code size=8\n"), GE_OK);
    CHECK_EQ(gss_print(sheet, "slide")->size, PR_PT(30));
    CHECK_EQ(gss_print(sheet, "slide")->font, PR_HELV + PR_F_BOLD);
    CHECK_EQ(gss_print(sheet, "p")->size, PR_PT(20));
    CHECK_EQ(gss_print(sheet, "code")->size, PR_PT(8));
    CHECK_EQ(load("%gus style 1\n"), GE_OK);
    CHECK_EQ(gss_print(sheet, "slide")->size, PR_PT(36));
    CHECK_EQ(gss_print(sheet, "code")->size, PR_PT(9));
    CHECK_EQ(gss_set_defaults(sheet, "%gus style 1\n@p size=9\n"), GE_OK);
    CHECK_EQ(gss_print(sheet, "p")->size, PR_PT(9));
    CHECK_EQ(gss_print(sheet, "li")->size, PR_PT(11));
    CHECK_EQ(gss_set_defaults(sheet, "nothing"), GE_FORMAT);
    gss_free(sheet);
    sheet = keep;
    CHECK_EQ(mem_used(), before);
}

/* Styles that are read when somebody asks for one that is not built in. */
static void test_more(void)
{
    GssSheet *keep = sheet;
    static const char more[] = "%gus style 1\n@toc1 base=p size=13 left=14\n";
    u32 before = mem_used(), kept;

    CHECK_EQ(gss_new(&sheet), GE_OK);
    CHECK_EQ(gss_set_more(sheet, more), GE_OK);
    kept = mem_used();
    CHECK_EQ(gss_print(sheet, "p")->size, PR_PT(11));
    CHECK_EQ(gss_screen(sheet, "h1")->flags & GSS_S_DIM, 0);
    CHECK_EQ(mem_used(), kept);             /* not read yet */
    CHECK_EQ(load("no sheet\n"), GE_FORMAT);
    CHECK_EQ(gss_print(sheet, "toc1")->size, PR_PT(13));
    CHECK(mem_used() > kept);
    CHECK_STR(gss_style_name(sheet, 0), "toc1");

    /* The first to ask is a sheet, or whoever wants the names. */
    CHECK_EQ(gss_set_more(sheet, more), GE_OK);
    CHECK_EQ(load("%gus style 1\n@p size=9\n@toc1 left=20\n@x base=toc1\n"),
             GE_OK);
    CHECK_EQ(gss_print(sheet, "toc1")->size, PR_PT(13));
    CHECK_EQ(gss_print(sheet, "toc1")->indent_left, PR_PT(20));
    CHECK_EQ(gss_print(sheet, "x")->size, PR_PT(13));
    CHECK_EQ(gss_print(sheet, "p")->size, PR_PT(9));
    gss_free(sheet);
    CHECK_EQ(gss_new(&sheet), GE_OK);
    CHECK_EQ(gss_set_more(sheet, more), GE_OK);
    CHECK_STR(gss_style_name(sheet, 0), "toc1");
    CHECK_EQ(gss_screen(sheet, "other")->flags, GSS_S_DIM);
    CHECK_EQ(gss_print(sheet, "toc1")->size, PR_PT(13));
    gss_free(sheet);
    sheet = keep;
    CHECK_EQ(mem_used(), before);
}

/* ---- finding the sheet ---- */

static void put_file(const char *dir, const char *sub, const char *name,
                     const char *text)
{
    char path[GUS_PATH_MAX], file[GUS_PATH_MAX];
    OsFile f;
    int rc;

    CHECK_EQ(os_path_join(path, sizeof path, dir, sub), GE_OK);
    rc = os_mkdir(path);
    CHECK(rc == GE_OK || rc == GE_EXISTS);
    CHECK_EQ(os_path_join(file, sizeof file, path, name), GE_OK);
    f = os_open(file, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    if (f < 0)
        return;
    CHECK_EQ(os_write(f, text, (u16)strlen(text)), strlen(text));
    os_close(f);
}

static void drop_file(const char *dir, const char *sub, const char *name)
{
    char path[GUS_PATH_MAX], file[GUS_PATH_MAX];

    CHECK_EQ(os_path_join(path, sizeof path, dir, sub), GE_OK);
    CHECK_EQ(os_path_join(file, sizeof file, path, name), GE_OK);
    CHECK_EQ(os_remove(file), GE_OK);
}

static long p_size(void)
{
    return (long)(gss_print(sheet, "p")->size / 1000);
}

static void test_search(void)
{
    char conf[GUS_PATH_MAX], lib[GUS_PATH_MAX];
    TxDoc *d;

    CHECK_EQ(os_dir_config(conf, sizeof conf), GE_OK);
    CHECK_EQ(os_dir_lib(lib, sizeof lib), GE_OK);
    CHECK_EQ(tx_doc_new(&d), GE_OK);
    put_file(".", "docs", "one.gss", "%gus style 1\n@p size=21\n");
    put_file(conf, "styles", "one.gss", "%gus style 1\n@p size=22\n");
    put_file(lib, "styles", "one.gss", "%gus style 1\n@p size=23\n");
    put_file(lib, "styles", "two.gss", "%gus style 1\n@p size=24\n");
    put_file(".", "docs", "bad.gss", "%gus style 7\n@p size=25\n");
    put_file(lib, "styles", "bad.gss", "%gus style 1\n@p size=26\n");

    CHECK_EQ(gss_load_for(sheet, d, "docs/a.gw"), GE_NOTFOUND);
    CHECK_EQ(p_size(), 11);
    CHECK_EQ(tx_prop_set(d, "style", ""), GE_OK);
    CHECK_EQ(gss_load_for(sheet, d, "docs/a.gw"), GE_NOTFOUND);

    CHECK_EQ(tx_prop_set(d, "style", "one.gss"), GE_OK);
    CHECK_EQ(gss_load_for(sheet, d, "docs/a.gw"), GE_OK);
    CHECK_EQ(p_size(), 21);
    /* No path: not from the current directory. */
    CHECK_EQ(gss_load_for(sheet, d, NULL), GE_OK);
    CHECK_EQ(p_size(), 22);
    CHECK_EQ(gss_load_for(sheet, d, ""), GE_OK);
    CHECK_EQ(p_size(), 22);
    CHECK_EQ(gss_load_for(sheet, d, "a.gw"), GE_OK);
    CHECK_EQ(p_size(), 22);
    CHECK_EQ(os_chdir("docs"), GE_OK);
    CHECK_EQ(gss_load_for(sheet, d, "a.gw"), GE_OK);
    CHECK_EQ(p_size(), 21);
    CHECK_EQ(os_chdir(".."), GE_OK);
    drop_file(".", "docs", "one.gss");
    CHECK_EQ(gss_load_for(sheet, d, "docs/a.gw"), GE_OK);
    CHECK_EQ(p_size(), 22);
    drop_file(conf, "styles", "one.gss");
    CHECK_EQ(gss_load_for(sheet, d, "docs/a.gw"), GE_OK);
    CHECK_EQ(p_size(), 23);

    CHECK_EQ(tx_prop_set(d, "style", "two.gss"), GE_OK);
    CHECK_EQ(gss_load_for(sheet, d, "docs/a.gw"), GE_OK);
    CHECK_EQ(p_size(), 24);
    /* A sheet that is missing or refused leaves the defaults. */
    CHECK_EQ(tx_prop_set(d, "style", "bad.gss"), GE_OK);
    CHECK_EQ(gss_load_for(sheet, d, "docs/a.gw"), GE_VERSION);
    CHECK_EQ(p_size(), 11);
    CHECK_EQ(tx_prop_set(d, "style", "none.gss"), GE_OK);
    CHECK_EQ(gss_load_for(sheet, d, "docs/a.gw"), GE_NOTFOUND);
    CHECK_EQ(p_size(), 11);
    tx_doc_free(d);
}

static void test_memory(void)
{
    GssSheet *s;
    u32 before = mem_used();

    CHECK_EQ(gss_new(&s), GE_OK);
    printf("sheet: %lu bytes\n", (unsigned long)(mem_used() - before));
    CHECK(mem_used() - before < 3000);
    gss_screen(s, "one");
    gss_free(s);
    gss_free(NULL);
    CHECK_EQ(mem_used(), before);
    CHECK_EQ(mem_check(), GE_OK);
}

int main(int argc, char **argv)
{
#ifdef GUS_UNIX
    /* Everything below $HOME stays in the scratch directory. */
    static char home[GUS_PATH_MAX + 8] = "HOME=";
    static char lib[GUS_PATH_MAX + 16] = "GUSLIB=";

    os_getcwd(home + 5, GUS_PATH_MAX);
    os_getcwd(lib + 7, GUS_PATH_MAX);
    strcat(lib, "/lib");
    os_mkdir(lib + 7);
    putenv(home);
    putenv(lib);
#endif
    os_init(argc, argv);
    if (mem_init(60000UL, 30000UL, 256) != GE_OK || gss_new(&sheet) != GE_OK)
        return 1;
    GT_RUN(test_defaults);
    GT_RUN(test_unknown);
    GT_RUN(test_keys);
    GT_RUN(test_values);
    GT_RUN(test_screen);
    GT_RUN(test_base);
    GT_RUN(test_bad);
    GT_RUN(test_header);
    GT_RUN(test_many);
    GT_RUN(test_own_defaults);
    GT_RUN(test_more);
    GT_RUN(test_search);
    gss_free(sheet);
    CHECK_EQ(mem_used(), 0);
    GT_RUN(test_memory);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}

/* t_calc_fhelp.c -- the helper of the entry line (cafhelp.c): its texts are those
 * of the functions there are, the list, the arguments, its keys; and that it comes
 * only after a pause or with its key. */
#include "gus.h"
#include "gtest.h"
#include "t_cw.h"

/* Each function has a text with as many arguments as it takes, and each text a
 * function, but for those that the edition for DOS leaves out. */
static void t_texts(void)
{
    const FmFuncDef *f;
    const char *s, *p;
    char name[20];
    u16 i, k, n;
    int args, need, lines, more, found;

    for (i = 0; (f = fm_func_at(i)) != NULL; i++) {
        found = 0;
        for (k = STR_FN_ABS; k <= STR_FN_YEARFRAC; k++) {
            s = tui_str(k);
            n = (u16)strlen(f->name);
            if (strncmp(s, f->name, n) != 0 || s[n] != '(')
                continue;
            found = 1;
            args = s[n + 1] != ')';
            need = more = lines = 0;
            for (p = s + n; *p != '\n'; p++) {
                args += *p == ',';
                more |= *p == '.';
                need += *p == '[';
            }
            for (; *p; p++)
                lines += *p == '\n';
            args -= more;
            need = args - need;
            if (need != f->min || (more ? f->max <= args : f->max != args) ||
                lines != args + 1)
                printf("%s\n", f->name);
            CHECK_EQ(need, f->min);
            CHECK(more ? f->max > args : f->max == args);
            CHECK_EQ(lines, args + 1);
        }
        if (!found)
            printf("no text: %s\n", f->name);
        CHECK(found);
    }
    name[0] = 0;
    for (k = STR_FN_ABS; k <= STR_FN_YEARFRAC; k++) {
        s = tui_str(k);
        n = (u16)(strchr(s, '(') - s);
        CHECK(n < sizeof name && (strncmp(name, s, n) < 0));
        memcpy(name, s, n);
        name[n] = 0;
        for (args = 0; *s; s++, args++) {
            if (*s == '\n')
                args = -1;
            CHECK(args < 74);
        }
    }
}

static int shown(const char *text)
{
    int y;

    for (y = 0; y < 25; y++)
        if (tk_shows(y, text))
            return 1;
    return 0;
}

static void begin(void)
{
    cw_open_mem();
    CHECK_EQ(app_new("calc"), GE_OK);
    cw_drain();
}

static void end(void)
{
    static const Step no[] = { { 'n', 0, 0 } };

    if (doc_modified(cw_win()->d->doc))
        ASKING(no, tui_cmd(CMD_WINDOW_CLOSE, NULL));
    else
        cw_cmd(CMD_WINDOW_CLOSE, NULL);
    cw_close();
}

static void t_list(void)
{
    CaWin *w;

    begin();
    w = cw_win();
    cw_type("=");
    CHECK(w->fhelp == NULL);
    cw_type("p");
    CHECK(w->fhelp != NULL);
    CHECK(tui_win_active() == w->win);          /* it never has the keys */
    CHECK(shown("PI()") && shown("PMT(rate, periods, present, [future], [type])"));
    CHECK(shown("PERCENTILE(range, part)"));    /* GUS-Lite marks it */
    cw_type("m");
    CHECK(!shown("PI()") && shown("PMT("));
    CHECK(shown("The payment for each period of a loan"));
    CHECK(tk_consistent());
#ifdef GUS_FULL
    dt_gold("calc_functions");
#endif
    tk_type(SK_TAB);
    CHECK_STR(w->text, "=PMT(");
    CHECK_EQ(w->mode, CM_ENTER);
    /* the arguments */
    CHECK(shown("rate: the interest for one period, such as 5%/12"));
    cw_type("5%/12,");
    CHECK(shown("periods: how many payments there are"));
#ifdef GUS_FULL
    dt_gold("calc_arguments");
#endif
    cw_type("(12+1)*2,abs(");
    CHECK(shown("ABS(x)") && shown("x: a number"));
    cw_type("9)");
    CHECK(shown("present: the amount of the loan"));
    cw_type(")");
    CHECK(w->fhelp == NULL && !shown("PMT(rate"));
    CHECK(tk_consistent());
    cw_type("\n");
    CHECK_EQ(w->mode, CM_READY);
    CHECK_STR(cw_text("A1"), "=PMT(5%/12,(12+1)*2,ABS(9))");
    end();
}

static void t_keys(void)
{
    CaWin *w;

    begin();
    w = cw_win();
    /* Down and Enter; then the end of the entry */
    cw_type("=s");
    tk_type(SK_DOWN);
    tk_type(SK_DOWN);
    tk_type(SK_UP);
    CHECK_EQ(w->mode, CM_ENTER);
    tk_type(SK_ENTER);
    CHECK_STR(w->text, "=SECOND(");
    CHECK_EQ(w->mode, CM_ENTER);
    tk_type(SK_ESC);                    /* nothing to choose: the entry goes */
    CHECK_EQ(w->mode, CM_READY);
    CHECK(w->fhelp == NULL);
    /* the end of a long list, and back */
    cw_type("=s");
    for (; !shown("SYD("); )
        tk_type(SK_DOWN);
    tk_type(SK_DOWN);
    tk_type(SK_ENTER);
    CHECK_STR(w->text, "=SYD(");
    tk_type(SK_ESC);
    /* Esc closes the list and leaves the entry */
    cw_type("=su");
    CHECK(shown("SUM(number, ...)"));
    tk_type(SK_ESC);
    CHECK_EQ(w->mode, CM_ENTER);
    CHECK(w->fhelp == NULL);
    cw_type("m");
    CHECK(w->fhelp == NULL);
    cw_type("(1)+a");
    CHECK(shown("ABS(x)"));
    tk_type(SK_BKSP);
    CHECK(w->fhelp == NULL);
    cw_type("2\n");
    CHECK_STR(cw_show("A1"), "3");
    /* no list in a text, for a cell, or where nothing was typed yet */
    cw_go("B1");
    cw_type("=\"a");
    CHECK(w->fhelp == NULL);
    tk_type(SK_ESC);
    cw_type("sum");
    CHECK(w->fhelp == NULL);
    tk_type(SK_ESC);
    cw_type("=a1");
    CHECK(w->fhelp == NULL);
    tk_type(SK_ESC);
    cw_go("A1");
    tk_type(SK_F1 + 1);
    CHECK(w->fhelp == NULL);
    tk_type(SK_ESC);
    /* what Enter would end is not completed */
    cw_type("=true\n");
    CHECK_STR(cw_show("A1"), "TRUE");
    cw_go("A1");
    cw_type("=false");
    tk_type(SK_TAB);                    /* nor what Tab would end */
    CHECK_STR(cw_show("A1"), "FALSE");
    CHECK_STR(cw_sel(), "B1");
    /* pointing: the cells are to be seen */
    cw_go("A5");
    cw_type("=sum(");
    CHECK(w->fhelp != NULL);
    tk_type(SK_UP);
    CHECK(w->fhelp == NULL && w->mode == CM_POINT);
    cw_type(",");
    CHECK(shown("number: a number, or cells"));
    tk_type(SK_ESC);
    tk_type(SK_ESC);
    CHECK(tk_consistent());
    end();
}

/* The last argument, or the last two, as often as one likes. */
static void t_more(void)
{
    begin();
    cw_type("=sum(1,2,3,");
    CHECK(shown("number: a number, or cells"));
    tk_type(SK_ESC);
#ifdef GUS_FULL
    cw_type("=sumifs(a1,a2,a3,");
    CHECK(shown("range: cells to look at, of the same shape"));
    cw_type("a4,");
    CHECK(shown("criterion: a value, or a text such as \">=5\""));
    tk_type(SK_ESC);
#endif
    cw_type("=pi(");
    CHECK(shown("The number pi, 3.14159..."));
    tk_type(SK_ESC);
    cw_type("=abs(1,");                 /* too many: none is marked */
    CHECK(shown("The number without its sign"));
    tk_type(SK_ESC);
    end();
}

static void t_names(void)
{
    CaWin *w;
    CaEdit e;
    FmRange r;

    begin();
    w = cw_win();
    ca_range_set(&r, w->sheet, 1, 1, 3, 1);
    ca_begin(&e, w->d->doc);
    ca_set_name(&e, w->d->b->nnames, "Sales", &r);
    CHECK_EQ(ca_end(&e), GE_OK);
    cw_drain();
    cw_type("=sum(sal");
    CHECK(shown("Sales") && shown("Sheet1!B2:B4"));
    tk_type(SK_TAB);
    CHECK_STR(w->text, "=sum(Sales");
    cw_type(")");
    tk_type(SK_ESC);
    cw_type("=sales");                  /* Enter: the name is whole */
    tk_type(SK_ENTER);
    CHECK_EQ(w->mode, CM_READY);
    cw_cmd(CMD_CALC_SHEET_NEW, NULL);
    w = cw_win();
    cw_type("=shee");
    CHECK(shown("A sheet of this workbook"));
    tk_type(SK_TAB);
    CHECK_STR(w->text, "=Sheet1!");
    tk_type(SK_ESC);
    end();
}

/* The setting, a window that closes meanwhile, a wrong entry. */
static void t_other(void)
{
    CaWin *w;

    begin();
    w = cw_win();
    cw_type("=sum(b2:c3");
    tk_type(SK_ENTER);                  /* UX-069: where the ) is missing */
    CHECK_EQ(w->mode, CM_EDIT);
    CHECK_EQ(w->cur, 10);
    cw_type(")\n");
    CHECK_STR(cw_text("A1"), "=SUM(B2:C3)");
    cw_go("A2");
    cw_type("=1+*2\n");                 /* and where something else is wrong */
    CHECK_EQ(w->cur, 3);
    tk_type(SK_ESC);
    cw_type("=1)+2\n");
    CHECK_EQ(w->cur, 2);
    tk_type(SK_ESC);
    cw_type("=\"ab\n");
    CHECK_EQ(w->cur, 4);
    tk_type(SK_ESC);
    CHECK_EQ(app_setting_set("calc.helper", "0"), GE_OK);
    cw_type("=sum(");
    CHECK(w->fhelp == NULL);
    tk_type(SK_ESC);
    CHECK_EQ(app_setting_set("calc.helper", NULL), GE_OK);
    cw_type("=sum(");
    CHECK(w->fhelp != NULL);
    tk_resize(60, 20);
    cw_drain();
    CHECK(w->fhelp != NULL && tk_consistent());
    cw_type("1)");
    end();
}

#define LATE 60000U             /* ms: no pause of this test is so long */
#define KEY (SK_ALT | SK_DOWN)

/* Who types without a pause sees nothing of it, and his Esc leaves the entry. */
static void t_typing(void)
{
    CaWin *w;
    const char *s;

    begin();
    w = cw_win();
    ca_fhelp_ms = LATE;
    for (s = "=pm"; *s; s++) {
        tk_type((u8)*s);
        CHECK(w->fhelp == NULL && !w->fh_on);
    }
    dt_gold("calc_typing");
    for (s = "t(5%/12,12,abs(9))"; *s; s++) {
        tk_type((u8)*s);
        CHECK(w->fhelp == NULL);
    }
    tk_type(SK_ENTER);
    CHECK_EQ(w->mode, CM_READY);
    CHECK_STR(cw_text("A1"), "=PMT(5%/12,12,ABS(9))");
    cw_type("=su");
    tk_type(SK_ESC);
    CHECK_EQ(w->mode, CM_READY);
    CHECK_STR(cw_text("A2"), "");
    /* A pause where there is nothing to show is none. */
    cw_type("=1+");
    ca_fhelp_ms = 0;
    cw_drain();
    CHECK(w->fhelp == NULL && !w->fh_due);
    ca_fhelp_ms = LATE;
    cw_type("su");
    CHECK(w->fhelp == NULL);
    /* One with something: it is there, and follows what is typed. */
    ca_fhelp_ms = 0;
    cw_drain();
    CHECK(shown("SUM(number, ...)"));
    ca_fhelp_ms = LATE;
    cw_type("m(");
    CHECK(shown("number: a number, or cells"));
    cw_type("2)");
    CHECK(w->fhelp == NULL);
    cw_type("+p");
    CHECK(shown("PI()"));
    cw_type("i()\n");
    CHECK_EQ(w->mode, CM_READY);
    /* until the formula is entered */
    cw_type("=p");
    CHECK(w->fhelp == NULL);
    tk_type(SK_ESC);
    ca_fhelp_ms = 0;
    end();
}

static void t_key(void)
{
    CaWin *w;

    begin();
    w = cw_win();
    ca_fhelp_ms = LATE;
    cw_type("=pm");
    tk_type(KEY);
    CHECK(shown("PMT(") && shown("The payment for each period of a loan"));
    CHECK_STR(w->text, "=pm");
    tk_type(SK_TAB);                    /* and it follows from then on */
    CHECK_STR(w->text, "=PMT(");
    CHECK(shown("rate: the interest for one period"));
    tk_type(SK_ESC);
    CHECK_EQ(w->mode, CM_READY);
    /* Esc closes the list and leaves the entry; the key shows it again. */
    cw_type("=s");
    tk_type(SK_ALT | 'j');
    CHECK(w->fhelp != NULL);
    tk_type(SK_ESC);
    CHECK(w->fhelp == NULL && w->mode == CM_ENTER);
    cw_type("u");
    CHECK(w->fhelp == NULL);
    tk_type(KEY);
    CHECK(shown("SUM(number, ...)"));
    tk_type(SK_ESC);
    tk_type(SK_ESC);
    CHECK_EQ(w->mode, CM_READY);
    /* Nothing to show: the entry stays. What is no formula ends with the key. */
    cw_type("=1+");
    tk_type(KEY);
    CHECK(w->fhelp == NULL && w->mode == CM_ENTER);
    CHECK_STR(w->text, "=1+");
    tk_type(SK_ESC);
    cw_type("abc");
    tk_type(KEY);
    CHECK_EQ(w->mode, CM_READY);
    CHECK_STR(cw_text("A1"), "abc");
    ca_fhelp_ms = 0;
    end();
}

/* The time as it is for the user: not before half a second, and then by itself. */
static void t_clock(void)
{
    CaWin *w;
    u32 from;

    begin();
    w = cw_win();
    ca_fhelp_ms = CA_FHELP_MS;
    from = os_ticks();
    cw_type("=pm");
    while (w->fhelp == NULL && os_ticks() - from < 20000)
        (void)tui_step(50);
    CHECK(os_ticks() - from >= CA_FHELP_MS);
    cw_drain();
#ifdef GUS_FULL
    dt_gold("calc_functions");          /* as ever */
#endif
    CHECK(shown("PMT(") && w->mode == CM_ENTER);
    ca_fhelp_ms = 0;
    tk_type(SK_ESC);
    tk_type(SK_ESC);
    end();
}

int main(int argc, char **argv)
{
    cw_main(argc, argv);
    cw_open_mem();
    t_texts();
    cw_close();
    ca_fhelp_ms = 0;                    /* each key is a pause */
    GT_RUN(t_list);
    GT_RUN(t_keys);
    GT_RUN(t_more);
    GT_RUN(t_names);
    GT_RUN(t_other);
    GT_RUN(t_typing);
    GT_RUN(t_key);
    GT_RUN(t_clock);
    tk_end();
    return GT_END();
}

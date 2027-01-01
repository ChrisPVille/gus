/* tui_dread.c -- dates as users type them, for every field that takes one. */
#include "gus.h"
#include "gusdate.h"
#include "gustui.h"
#include "gusres.h"
#include <string.h>

u8 tui_date_dmy;

/* Up to four digits; returns how many, 0 also for more. */
static int digits(const char **s, int *v)
{
    int n = 0;

    for (*v = 0; gus_isdigit((u8)**s); (*s)++)
        if (++n <= 4)
            *v = *v * 10 + (**s - '0');
    return n > 4 ? 0 : n;
}

/* 80 is 1980, 26 is 2026: 30 to 99 are in the last century. */
static int year(int y, int n)
{
    return n != 2 && n != 1 ? y : y < 30 ? 2000 + y : 1900 + y;
}

static void blanks(const char **s)
{
    while (**s == ' ')
        (*s)++;
}

/* A month by three letters or more of its name; 0: it is none. */
static int month(const char **s)
{
    const char *names = tui_str(STR_MONTH_NAMES);
    u16 n = 0;
    int m;

    while (gus_isalpha((u8)(*s)[n]))
        n++;
    for (m = 1; n >= 3 && *names; m++) {
        if (gus_strnicmp(names, *s, n) == 0) {
            *s += n;
            return m;
        }
        while (*names && *names++ != '\n')
            ;
    }
    return 0;
}

/* The year at the end, or this one. Returns 0 for anything else. */
static int last_year(const char *s, i32 today, int *y)
{
    int n, m, d;

    if (*s == 0) {
        gus_civil_from_days(today, y, &m, &d);
        return 1;
    }
    n = digits(&s, y);
    *y = year(*y, n);
    return n > 0 && n != 3 && *s == 0;
}

/* "March 12, 1980" and "12 March 1980", with any of " -.," between the parts. */
static int with_name(const char *s, i32 today, int *y, int *m, int *d)
{
    int n;

    *m = month(&s);
    if (*m) {
        while (*s == ' ' || *s == '.' || *s == '-')
            s++;
        n = digits(&s, d);
    } else {
        n = digits(&s, d);
        while (*s == ' ' || *s == '.' || *s == '-')
            s++;
        *m = month(&s);
    }
    if (n < 1 || n > 2 || *m == 0)
        return 0;
    while (*s == ' ' || *s == '.' || *s == ',' || *s == '-')
        s++;
    return last_year(s, today, y);
}

/* "1980-03-12", "12/3/1980", "12.3.1980", and without the year. */
static int with_numbers(const char *s, i32 today, int *y, int *m, int *d)
{
    int a, b, n, sep;

    n = digits(&s, &a);
    sep = *s;
    if (n == 0 || (sep != '-' && sep != '/' && sep != '.'))
        return 0;
    s++;
    blanks(&s);
    if (digits(&s, &b) == 0)
        return 0;
    if (n > 2 || (sep == '-' && *s)) {          /* the year is first */
        *y = year(a, n);
        *m = b;
        if (n == 3 || *s++ != sep)
            return 0;
        n = digits(&s, d);
        return n > 0 && n < 3 && *s == 0;
    }
    if (sep == '.' || (sep == '/' && tui_date_dmy)) {
        *d = a;
        *m = b;
    } else {
        *m = a;
        *d = b;
    }
    if (*s == sep) {
        s++;
        blanks(&s);
        return (*s || sep == '.') && last_year(s, today, y);
    }
    return last_year(s, today, y) && *s == 0;
}

int tui_date_read(const char *s, i32 today, i32 *day)
{
    char buf[40];
    const char *p = buf;
    int y = 0, m = 0, d = 0;
    u16 n;
    i32 v;

    blanks(&s);
    n = gus_strlcpy(buf, s, sizeof buf);
    if (n >= sizeof buf)
        return 0;
    while (n > 0 && buf[n - 1] == ' ')
        buf[--n] = 0;
    if (gus_stricmp(p, "today") == 0 || gus_stricmp(p, "tomorrow") == 0) {
        *day = today + (p[2] == 'm' || p[2] == 'M');
        return 1;
    }
    if (*p == '+') {
        n = (u16)gus_atoi(p + 1, &v);
        if (!gus_isdigit((u8)p[1]) || p[n + 1] || v < 0 || v >= 100000L)
            return 0;
        *day = today + v;
        return 1;
    }
    if (!with_numbers(p, today, &y, &m, &d) && !with_name(p, today, &y, &m, &d))
        return 0;
    if (y < 1 || m < 1 || m > 12 || d < 1 || d > gus_days_in_month(y, m))
        return 0;
    *day = gus_days_from_civil(y, m, d);
    return 1;
}

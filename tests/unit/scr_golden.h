/* scr_golden.h -- for tests: compares a screen with a stored one (see
 * tests/screens/README.md). Include after gtest.h. */
#ifndef SCR_GOLDEN_H
#define SCR_GOLDEN_H

#include "gusos.h"
#include "guscore.h"
#include "gusscr.h"
#include "scr_int.h"

typedef const ScrCell *(*GoldenCell)(int x, int y);

static char golden_buf[6000];       /* the screen as text */
static char golden_file[6000];      /* the stored one */
static u16 golden_len;

static void golden_line(const char *s)
{
    golden_len = (u16)(golden_len + gus_strlcpy(golden_buf + golden_len, s,
                       (u16)(sizeof golden_buf - golden_len)));
}

/* Letter for a cell's attributes, adding it to the legend. */
static char golden_key(const ScrCell *c, u32 *legend, int *n)
{
    u32 k = ((u32)(c->ch < 32) << 16) | ((u32)c->mono << 8) | c->color;
    int i;

    if (k == 0x07)
        return '.';
    for (i = 0; i < *n; i++)
        if (legend[i] == k)
            return (char)('a' + i);
    if (*n == 26)
        return '?';
    legend[(*n)++] = k;
    return (char)('a' + i);
}

static void golden_render(GoldenCell cell, int cols, int rows,
                          int cx, int cy, int cursor_on)
{
    u32 legend[26];
    char line[260];
    const ScrCell *c;
    int n = 0, x, y, plane;

    golden_len = 0;
    gus_fmt(line, sizeof line, "gus-screen 1\nsize %d %d\n", cols, rows);
    golden_line(line);
    if (cursor_on)
        gus_fmt(line, sizeof line, "cursor %d %d\n", cx, cy);
    else
        gus_strlcpy(line, "cursor off\n", sizeof line);
    golden_line(line);
    for (plane = 0; plane < 2; plane++) {
        golden_line(plane ? "attr\n" : "text\n");
        for (y = 0; y < rows; y++) {
            line[0] = '|';
            for (x = 0; x < cols; x++) {
                c = cell(x, y);
                if (plane)
                    line[x + 1] = golden_key(c, legend, &n);
                else if (c->ch < 32)
                    line[x + 1] = scr_sg_ascii[c->ch];
                else
                    line[x + 1] = (char)(c->ch < 127 ? c->ch : '?');
            }
            gus_strlcpy(line + cols + 1, "|\n", 3);
            golden_line(line);
        }
    }
    golden_line("legend\n");
    for (x = 0; x < n; x++) {
        gus_fmt(line, sizeof line, "%c mono=%02x color=%02x%s\n", 'a' + x,
                (unsigned)(legend[x] >> 8) & 0xFF,
                (unsigned)legend[x] & 0xFF, legend[x] >> 16 ? " sg" : "");
        golden_line(line);
    }
    CHECK(golden_len < sizeof golden_buf - 1);
}

/* Prints the lines in which the two texts differ. */
static void golden_diff(const char *want, const char *got)
{
    int a, b;

    while (*want || *got) {
        for (a = 0; want[a] && want[a] != '\n'; a++)
            ;
        for (b = 0; got[b] && got[b] != '\n'; b++)
            ;
        if (a != b || memcmp(want, got, a) != 0)
            printf("  want %.*s\n  got  %.*s\n", a, want, b, got);
        want += a + (want[a] != 0);
        got += b + (got[b] != 0);
    }
}

/* Compares a screen with tests/screens/<name>.scr. */
static void golden_check(const char *name, GoldenCell cell, int cols,
                         int rows, int cx, int cy, int cursor_on)
{
    const char *top = os_getenv("GUS_TOP");
    char path[GUS_PATH_MAX];
    OsFile f;
    i16 n;
    int same;

    if (top == NULL || *top == 0) {
        printf("golden screen %s skipped: GUS_TOP is not set\n", name);
        return;
    }
    golden_render(cell, cols, rows, cx, cy, cursor_on);
    gus_fmt(path, sizeof path, "%s/tests/screens/%s.scr", top, name);
#ifdef GUS_HOST
    if (os_getenv("GUS_GOLDEN_UPDATE") != NULL) {
        f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
        CHECK(f >= 0 && os_write(f, golden_buf, golden_len) ==
              (i16)golden_len);
        if (f >= 0)
            os_close(f);
        printf("golden screen %s rewritten\n", name);
        return;
    }
#endif
    f = os_open(path, OS_RD);
    if (f < 0) {
        printf("cannot open %s\n", path);
        CHECK(f >= 0);
        return;
    }
    n = os_read(f, golden_file, (u16)(sizeof golden_file - 1));
    os_close(f);
    golden_file[n > 0 ? n : 0] = '\0';
    same = strcmp(golden_file, golden_buf) == 0;
    CHECK(same);
    if (!same) {
        printf("golden screen %s:\n", name);
        golden_diff(golden_file, golden_buf);
    }
}

#endif

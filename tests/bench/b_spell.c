/* b_spell.c -- cost of checking spelling on the CMMC-68, in cycles at 8 MHz,
 * with the words of tests/data/print/report.gw and the real dictionary.
 *
 *     make build/cmmc/bench/b_spell build/gen/english.gsd
 * stage the program, english.gsd and report.gw in one directory and run, with
 * tools/rig/simrun.py: cd /mnt; GUSLIB=/mnt HOME=/tmp ./b_spell */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "gusos.h"
#include "sp_int.h"
#include <stdio.h>
#include <string.h>

#define MAX_WORDS 7000
#define PART 16384

static u16 area[3][PART / 2];       /* the text, in three parts */
static u16 part_len[3];
static u16 at[MAX_WORDS];           /* offset in its part */
static u8 len[MAX_WORDS], part[MAX_WORDS];
static u16 nwords;
static u32 t0;

static const u8 *word(u16 i)
{
    return (const u8 *)area[part[i]] + at[i];
}

static void start(void)
{
    t0 = os_ticks();
}

static void stop(const char *what, u32 times)
{
    u32 ms = os_ticks() - t0;

    printf("  %-44s %8lu cycles\n", what, (unsigned long)(ms * 8000 / times));
}

/* Reads the text and finds its words. */
static int read_words(void)
{
    OsFile f = os_open("report.gw", OS_RD);
    u16 from, s, n;
    u32 bytes = 0;
    i16 got;
    u8 p;

    if (f < 0)
        return 0;
    for (p = 0; p < 3; p++) {
        got = os_read(f, area[p], PART);
        part_len[p] = (u16)(got > 0 ? got : 0);
        bytes += part_len[p];
    }
    os_close(f);
    start();
    for (p = 0; p < 3; p++)
        for (from = 0; nwords < MAX_WORDS &&
             sp_next_word((u8 *)area[p], part_len[p], from, &s, &n);
             from = (u16)(s + n)) {
            at[nwords] = s;
            len[nwords] = (u8)GUS_MIN(n, 255);
            part[nwords++] = p;
        }
    stop("sp_next_word, per word", nwords);
    printf("  %u words in %lu bytes\n", (unsigned)nwords,
           (unsigned long)bytes);
    return nwords > 0;
}

/* Checks the running text once. */
static void pass(const char *what)
{
    u32 reads;
    u16 i, wrong = 0;

    spd_forget();
    reads = spd_reads;
    start();
    for (i = 0; i < nwords; i++)
        wrong = (u16)(wrong + !sp_check(word(i), len[i]));
    stop(what, nwords);
    reads = spd_reads - reads;
    printf("    %lu reads per 1,000 words, %u words not found\n",
           (unsigned long)(reads * 1000 / nwords), (unsigned)wrong);
}

/* Every 20th word, looked up in the dictionary proper: with its block in the
 * cache, and with nothing in the cache. */
static void lookups(void)
{
    u32 warm = 0, cold = 0, t, worst = 0;
    u16 i, k, n = 0;
    SpWord w;

    for (i = 0; i < nwords; i += 20) {
        if (len[i] < 2 || !sp_prepare(&w, word(i), len[i]))
            continue;
        n++;
        spd_find(&w);
        t = os_ticks();
        for (k = 0; k < 20; k++)
            spd_find(&w);
        t = os_ticks() - t;
        warm += t;
        worst = GUS_MAX(worst, t);
        t = os_ticks();
        for (k = 0; k < 4; k++) {
            spd_forget();
            spd_find(&w);
        }
        cold += os_ticks() - t;
        t = os_ticks();
        for (k = 0; k < 4; k++)
            spd_forget();
        cold -= os_ticks() - t;
    }
    printf("  %-44s %8lu cycles\n", "look a word up, its block in the cache",
           (unsigned long)(warm * 400 / n));
    printf("  %-44s %8lu cycles\n", "the slowest of them",
           (unsigned long)(worst * 400));
    printf("  %-44s %8lu cycles\n", "with a block read",
           (unsigned long)(cold * 2000 / n));
}

static void recent(void)
{
    u16 i;

    sp_check((const u8 *)"bridge", 6);
    start();
    for (i = 0; i < 500; i++)
        sp_check((const u8 *)"bridge", 6);
    stop("sp_check of a word met lately", 500);
}

/* Lines of 65 characters of the text, words found and checked. */
static void screen_lines(void)
{
    const u8 *text = (const u8 *)area[1];
    u16 i, from, s, n, round;

    for (round = 0; round < 2; round++) {
        start();
        for (i = 0; i < 200; i++) {
            const u8 *p = text + (round ? 0 : i * 65);

            for (from = 0; sp_next_word(p, 65, from, &s, &n);
                 from = (u16)(s + n))
                sp_check(p + s, n);
        }
        stop(round ? "the same line again and again"
                   : "find and check the words of a line of 65", 200);
    }
}

static void suggestions(const char *w, int max)
{
    static char out[16][SP_WORD_MAX + 1];
    char what[60];
    u32 reads;
    int n, i;

    spd_forget();
    reads = spd_reads;
    gus_fmt(what, sizeof what, "suggest for \"%s\", at most %d", w, max);
    start();
    n = sp_suggest((const u8 *)w, (u16)strlen(w), out, max);
    stop(what, 1);
    printf("    %lu reads:", (unsigned long)(spd_reads - reads));
    for (i = 0; i < n; i++)
        printf(" [%s]", out[i]);
    printf("\n");
}

static void additions(void)
{
    char w[8];
    int i;

    start();
    sp_add((const u8 *)"zqzqzq", 6);
    stop("sp_add, first word", 1);
    for (i = 0; i < 100; i++) {
        gus_fmt(w, sizeof w, "zq%c%cq", 'a' + i * 7 % 26, 'a' + i * 3 % 25);
        sp_add((const u8 *)w, 5);
    }
    sp_close();
    start();
    sp_open("english");
    stop("sp_open with 100 personal words", 1);
}

int main(int argc, char **argv)
{
    int r;

    os_init(argc, argv);
    if (mem_init(60000UL, 40000UL, 0) != GE_OK || !read_words()) {
        printf("no memory or no report.gw\n");
        return 1;
    }
    start();
    r = sp_open("english");
    stop("sp_open", 1);
    if (r != GE_OK) {
        printf("english.gsd: error %d\n", r);
        return 1;
    }
    printf("  %lu bytes of memory\n", (unsigned long)mem_used());
    pass("running text, file not in memory, per word");
    pass("running text again, per word");
    lookups();
    recent();
    screen_lines();
    suggestions("recieve", 8);
    suggestions("brigde", 8);
    suggestions("bridxe", 16);
    suggestions("unnecesarily", 16);
    additions();
    sp_close();
    mem_shutdown();
    os_shutdown();
    return 0;
}

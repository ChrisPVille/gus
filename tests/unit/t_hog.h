/* t_hog.h -- for tests: takes the working memory, to see what happens without. */
#ifndef T_HOG_H
#define T_HOG_H

#include "gusmem.h"

static void *hogs[200];
static u16 nhogs;

/* Afterwards no block of `least` bytes can be had. */
static void hog(u16 least)
{
    u16 n;

    while ((n = mem_largest()) >= least && nhogs < GUS_COUNT(hogs)) {
        hogs[nhogs] = mem_palloc(n);
        if (hogs[nhogs] == NULL)
            break;
        nhogs++;
    }
    CHECK(mem_largest() < least);
}

static void unhog(void)
{
    while (nhogs > 0)
        mem_pfree(hogs[--nhogs]);
}

#endif

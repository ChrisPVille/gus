/* main.c -- the gus program and its table of modules. */
#include "gus.h"
#include "gusos.h"
#include "gustui.h"
#include "gusapp.h"
#include "guscal.h"
#include "guscards.h"
#include "gusdesk.h"
#include "guscalc.h"
#include "guswrite.h"
#include "gusnotes.h"
#include "gusplan.h"
#include "gusshow.h"
#include "gusterm.h"
#include "gussync.h"
#include "gusmaint.h"
#include "gusadmin.h"
#include "appparts.h"
#include "appman.h"
#include <string.h>

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};

/* A new module is one more line here. Desk comes first; the view module
 * takes every file no other one wants. */
const GusModule *const gus_modules[] = {
    &desk_module,
    &write_module,
    &calc_module,
    &notes_module,
    &cards_module,
    &cal_module,
    &show_module,
    &plan_module,
    &term_module,
#ifdef GUS_FULL
    &archive_module,
#endif
    &sync_module,
    &view_module,
    &dump_module,
#ifdef GUS_FULL
    &journal_module,
    &migrate_module,
    &admin_module,
    &index_module,
#endif
    &help_module,
    &keys_module,
    &last_module
};

#ifdef GUS_DOS
/* ---- overlays ----
 * The table of the overlay manager and the vectors, both made by the linker. */
typedef struct {
    u16 flags;                  /* the lower byte: called lately */
    u16 relocs, at, seg, paras, file;
    u32 pos;
} Ovl;
#define OVL_THERE 0x4000        /* in memory */
#define OVL_HEAD 10             /* bytes before the first entry */
#define VEC_SIZE 10
#define VEC_CALL 0xE8           /* the first byte while the section is away: */
#define VEC_SECTION 3           /* it calls the loader with this number; and */
#define VEC_JUMP 5              /* then the jump to the function */
#define OP_JMPF 0xEA
#define OP_RETF 0xCB
#define OVLS 320

extern u8 __far _OVLTAB__[];
extern u8 __far _OVLTABEND__[];
extern u8 __far _OVLSTARTVEC__[];
extern u8 __far _OVLENDVEC__[];
/* The ends as whole pointers: that is what tools/mk/ovl.py allows. */
static u8 __far *const ovl_end = _OVLTABEND__;
static u8 __far *const vec_end = _OVLENDVEC__;

/* Loads section i, and calls no function of it: a vector of the section returns
 * once instead of jumping. */
static void ovl_load(u16 i)
{
    u8 __far *v;

    for (v = _OVLSTARTVEC__; v < vec_end; v += VEC_SIZE)
        if (v[0] == VEC_CALL && v[VEC_JUMP] == OP_JMPF &&
            *(u16 __far *)(v + VEC_SECTION) == i + 1) {
            v[VEC_JUMP] = OP_RETF;
            ((void (__far *)(void))v)();
            v[VEC_JUMP] = OP_JMPF;
            break;
        }
}

/* For tui_rest_hook: notes what is in the overlay area, or brings back the next
 * section that was there. Those that were count as called lately, so that one does
 * not drive out another. */
static int ovl_rest(int back)
{
    static u8 was[OVLS / 8];
    static u16 next;
    Ovl __far *o = (Ovl __far *)(_OVLTAB__ + OVL_HEAD);
    const u16 n = (u16)((Ovl __far *)ovl_end - o);
    u16 i;

    if (n > OVLS)
        return 0;
    if (!back) {
        memset(was, 0, sizeof was);
        for (i = 0; i < n; i++)
            if (o[i].flags & OVL_THERE)
                was[i / 8] |= (u8)(1 << (i & 7));
        next = 0;
        return 0;
    }
    for (; next < n; next++)
        if ((was[next / 8] >> (next & 7) & 1) && !(o[next].flags & OVL_THERE))
            break;
    if (next == n) {
        next = 0;               /* there may be more such work before a key */
        return 0;
    }
    for (i = 0; i < n; i++)
        if (o[i].flags & OVL_THERE)
            o[i].flags = (u16)((o[i].flags & 0xFF00) |
                               (was[i / 8] >> (i & 7) & 1));
    ovl_load(next++);
    return 1;
}
#endif

int main(int argc, char **argv)
{
    if (os_init(argc, argv) != GE_OK)
        return 1;
#ifdef GUS_DOS
    tui_rest_hook = ovl_rest;
#endif
#ifdef GUS_SPLIT                /* tools/mk/dist.mk */
    app_parts_look();
#endif
    os_exit(app_main(argc, argv));
    return 0;
}

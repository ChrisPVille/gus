/* appacc.h -- the accessories (TK-14): calculator, characters, clipboard
 * history and dates, over every window and dialog.
 *
 * What an accessory gives goes where the keys go, with tui_type(): into the
 * document, or the field of the dialog that was open before. */
#ifndef APPACC_H
#define APPACC_H

#include "gusapp.h"

/* Registers the commands acc.*; from app_start(). */
void app_acc_init(void);
/* Runs one of them; GE_UNSUPPORTED: it is none, or one is open already. */
int app_acc_run(u16 cmd);
/* Frees what the calculator remembers. */
void app_acc_forget(void);

/* ---- one each: appaccal.c, appaccch.c, appaccli.c ---- */
void app_acc_calc(void);
void app_acc_calc_free(void);
void app_acc_chars(void);
void app_acc_clip(void);

/* ---- for tests ---- */
/* Calculates a formula; ans is the result before it, NULL: none. The text of
 * the result in buf. GE_FORMAT with the place of the mistake in *at. */
struct FmVal;
int app_acc_value(const char *src, char *buf, u16 size, u16 *at);

#endif

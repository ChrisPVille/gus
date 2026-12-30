/* cafile.h -- between casave.c and cafile.c: the lines with the contents of
 * cells for the program (docs/formats/gc.md). */
#ifndef CAFILE_H
#define CAFILE_H

#include "ca_int.h"

#define CA_DIGIT '0'            /* the digits are the 64 characters from here */
#define CA_CHECK(sum) ((u16)((sum) ^ ((sum) >> 16)))

/* The first digit of a cell: the type of its value, and what else is there. */
#define CA_T_CODE 0x08
#define CA_T_LOOK 0x10          /* another look than the one before */
#define CA_T_PLACE 0x20         /* it is not just right of the one before */
#define CA_ESCAPED 0x8000U      /* with the length of a text: \ in the line */
/* In place of a length of the code: the text of the formula follows as a
 * place in the lines and a length; or the length in three digits. */
#define CA_SRC_THERE 62
#define CA_CODE_LONG 63

/* The cell before in the same column, or one 32 columns away. */
#define CA_BACKS 32
#define CA_BACK_CODE 28
typedef struct CaBack {
    u16 look;
    u8 clen;                    /* 0: there is no code, or a longer one */
    u8 code[CA_BACK_CODE + 1];
} CaBack;

#endif

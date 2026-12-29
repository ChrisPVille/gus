/* guscalc.h -- Calc, the spreadsheet, as the rest of the program sees it. */
#ifndef GUSCALC_H
#define GUSCALC_H

#include "gusapp.h"

/* "calc": .gc workbooks (docs/formats/gc.md), and .csv and .tsv files, which
 * are read into a new workbook. */
extern const GusModule calc_module;

#endif

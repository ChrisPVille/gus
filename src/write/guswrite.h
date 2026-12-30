/* guswrite.h -- Write, the word processor (WR-1 to WR-11). */
#ifndef GUSWRITE_H
#define GUSWRITE_H

#include "gusapp.h"

/* For the module table in src/main/main.c. */
extern const GusModule write_module;

/* Asks how to print the .gw file at path, as Write's Print command does, and
 * prints it in the background. GE_OK too when the user does not want to; an
 * error, which the user has not seen, if the file cannot be opened. */
/* On DOS MATH.OVL is not there (appparts.c): formulas in tables show as text. */
extern u8 wr_without_math;
int wr_print_file(const char *path);

#endif

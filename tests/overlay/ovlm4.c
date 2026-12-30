/* ovlm4.c -- a section of 800 functions: see ovlmany.h. */
#include "ovlmany.h"

#define FUNCTION(n) int f##n(int x) { return x + n; }
SECTION(4, FUNCTION)

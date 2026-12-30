/* t_noted.h -- whether a job that has ended is in the notification centre. */
#ifndef T_NOTED_H
#define T_NOTED_H

#include "app_int.h"
#include <string.h>

static int noted(const char *text)
{
    int i;

    for (i = 0; i < APP_NOTES && app_note(i) != NULL; i++)
        if (strstr(app_note(i), text) != NULL)
            return 1;
    return 0;
}

#endif

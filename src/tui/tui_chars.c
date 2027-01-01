/* tui_chars.c -- what the user is told of characters that are not ASCII. */
#include "gus.h"
#include "tui_int.h"
#include "gusres.h"

/* One was typed or pasted that GUS has not (u: its Unicode number,
 * from 0xFFFF0000 on if that is not known), or the terminal sends bytes that it should not (0). That is said once. */
void tui_no_char(u32 u)
{
    static u8 said;

    if (u >= 0xFFFF0000UL)
        tui_status_msg(tui_str(STR_CH_NOT));
    else if (u != 0)
        tui_status_msgf(tui_str(STR_CH_NONE), (unsigned long)u);
    else if (!said)
        tui_status_msg(tui_str(STR_CH_BYTES));
    if (u == 0)
        said = 1;
}

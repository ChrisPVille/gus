/* os_irq_dos.c -- the interrupt of the serial line on a PC: the part of
 * os_ser_dos.c that must always be in memory, as an interrupt cannot wait for
 * an overlay. About 700 bytes; the room for the data is the caller's. */
#include "gusos.h"
#include "guscore.h"

#include <conio.h>
#include <i86.h>

#define UA_IN(port) inp(port)
#define UA_OUT(port, v) outp(port, v)
#define UA_CLI() _disable()
#define UA_STI() _enable()
#define UA_LINK
#define UA_INTERRUPT

/* It runs on the stack of whoever was interrupted. */
#pragma off(check_stack)
#include "os_uart.h"

u8 os_ser_irq;                  /* 2 to 15 */

void __interrupt __far os_ser_on_line(void);

void __interrupt __far os_ser_on_line(void)
{
    ua_serve();
    if (os_ser_irq > 7)
        outp(0xA0, 0x20);
    outp(0x20, 0x20);
}

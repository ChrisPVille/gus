/* os_prn_dos.h -- private to os_dos.c and os_prn_dos.c. */
#ifndef OS_PRN_DOS_H
#define OS_PRN_DOS_H

/* The "file" that os_spool_open() returns for a port: no handle of DOS. */
#define OS_PRN 250
/* GE_NOTFOUND: the name is not that of a port of this machine. */
int os_prn_open(const char *name);
i16 os_prn_write(const void *buf, u16 n);
int os_prn_close(void);

#endif

/* gusos.h -- ICD-1, the OS layer. The only code with per-platform
 * conditionals lives behind this header: os_unix.c (NetBSD on the CMMC-68,
 * and the Linux build host) and os_dos.c (DOS 3.3+, Open Watcom, 8086).
 *
 * All functions return GE_OK or a negative GE_* code unless stated.
 * Paths are NUL-terminated, at most GUS_PATH_MAX bytes with the NUL. Shared
 * code always writes '/' as the separator; os_dos.c accepts '/' and '\\'.
 */
#ifndef GUSOS_H
#define GUSOS_H

#include "gus.h"

/* ---- start-up ---- */
/* Call first in main(). Records argv[0] and reads the environment. */
int os_init(int argc, char **argv);
/* Call before exit: restores the terminal if still open, closes files. */
void os_shutdown(void);
/* Ends the process with this exit status after os_shutdown(). */
void os_exit(int status);
/* Value of an environment variable, or NULL. */
const char *os_getenv(const char *name);
/* DOS: the active code page (437, 850 ...). 0 elsewhere: text goes out as
 * UTF-8. */
u16 os_codepage(void);

/* ---- files ---- */
typedef int OsFile;         /* >= 0 when open */

#define OS_RD 0x01
#define OS_WR 0x02
#define OS_RDWR 0x03
#define OS_CREATE 0x04      /* create if missing (mode rw-rw-r-- less umask) */
#define OS_TRUNC 0x08
#define OS_APPEND 0x10      /* every write goes to the end */
#define OS_EXCL 0x20        /* with OS_CREATE: fail with GE_EXISTS if present */
#define OS_PLAIN 0x40       /* known not to be a directory (os_stat said so):
                             * spares a system call on Unix */

#define OS_SEEK_SET 0
#define OS_SEEK_CUR 1
#define OS_SEEK_END 2

/* Standard streams, always open: for batch mode (design rule 12). */
#define OS_STDIN 0
#define OS_STDOUT 1
#define OS_STDERR 2

/* Returns a handle >= 0, or GE_NOTFOUND, GE_EXISTS, GE_PERM, GE_IO.
 * Files are binary: no CR/LF translation on any platform. */
OsFile os_open(const char *path, int mode);
/* Reads up to n bytes (n <= 32767). Returns the count, 0 at end of file, or
 * a negative GE_* code. Short reads happen only at EOF or on a pipe/tty. */
i16 os_read(OsFile f, void *buf, u16 n);
/* Writes n bytes (n <= 32767). Returns n, or a negative GE_* code (a short
 * write, e.g. disk full, is GE_IO). */
i16 os_write(OsFile f, const void *buf, u16 n);
/* Returns the new offset from the start, or a negative GE_* code. */
i32 os_seek(OsFile f, i32 off, int whence);
/* Forces written data to the disk (fsync; DOS: commit/dup-close). */
int os_sync(OsFile f);
/* Both of them for a file the user is about to be told of: what was written
 * is on the disk, or the first error. */
int os_close_sync(OsFile f);
/* Cuts an open file to this size. The file position afterwards is
 * unspecified. */
int os_truncate(OsFile f, u32 size);
int os_close(OsFile f);

typedef struct OsStat {
    u32 size;
    u32 mtime;      /* seconds since 1970, UTC on Unix, local on DOS */
    u8 is_dir;
    u8 read_only;   /* the permissions do not let the calling user write it;
                     * a disk that is read-only as a whole does not show */
    u32 perm, group;    /* for os_create_like (DOS: 0) */
} OsStat;

int os_stat(const char *path, OsStat *st);
int os_remove(const char *path);
/* Renames, replacing an existing target (atomic on Unix; on DOS the target
 * is removed first). */
int os_rename(const char *from, const char *to);
int os_mkdir(const char *path);     /* GE_EXISTS if present */
int os_rmdir(const char *path);

/* ---- directories ---- */
#define OS_NAME_MAX 64
typedef struct OsDirEnt {
    char name[OS_NAME_MAX];  /* longer names are skipped on Unix */
    u32 size;
    u32 mtime;
    u8 is_dir;
    u8 partial;             /* see os_readdir_quick */
    u8 is_link;             /* a symbolic link; the rest is about its target */
} OsDirEnt;

typedef struct OsDir {
    void *impl;             /* owned by gusos */
    char path[GUS_PATH_MAX];
} OsDir;

int os_opendir(OsDir *d, const char *path);
/* Fills *e and returns GE_OK, or GE_EOF after the last entry. "." and ".."
 * are never returned. Order is whatever the system gives. */
int os_readdir(OsDir *d, OsDirEnt *e);
/* The same, but where size and time would take a system call for each entry
 * (Unix) they may be 0 and partial 1: os_stat has them. is_dir is right. */
int os_readdir_quick(OsDir *d, OsDirEnt *e);
/* os_stat for an entry of an open directory: without the way to it, which
 * is most of the work on Unix. */
int os_dir_stat(OsDir *d, const char *name, OsStat *st);
void os_closedir(OsDir *d);

/* ---- paths ---- */
/* Joins dir and name with exactly one '/'. GE_TOOBIG if it does not fit. */
int os_path_join(char *buf, u16 size, const char *dir, const char *name);
/* Pointer to the file-name part of a path (after the last '/' or '\\'). */
const char *os_path_base(const char *path);
/* Pointer to the extension without the dot, or to the terminating NUL. */
const char *os_path_ext(const char *path);
/* The path as the user is to see it: in place, on DOS with '\\' for every '/'.
 * What he types may have either. Returns path. */
#ifdef GUS_DOS
char *os_path_show(char *path);
#else
#define os_path_show(path) (path)
#endif
/* Absolute form of a path relative to the current directory. */
int os_path_abs(char *buf, u16 size, const char *path);
int os_getcwd(char *buf, u16 size);
int os_chdir(const char *path);
/* The user's home directory ($HOME; DOS: %GUSHOME% or the program's
 * directory). */
int os_dir_home(char *buf, u16 size);
/* Nonzero if that is the current directory, or if there is none that can be used. */
int os_in_home(void);
/* Settings directory: ~/.gus on Unix, <home>/GUSCFG on DOS. Created on
 * first request. */
int os_dir_config(char *buf, u16 size);
/* Personal data directory: ~/gus on Unix, <home>/GUSDATA on DOS. Created on
 * first request. */
int os_dir_data(char *buf, u16 size);
/* Read-only shared files of the installation (help, dictionaries,
 * templates): $GUSLIB, else on Unix ../share/gus beside the directory of the
 * program if gus.hlp is there, else /usr/share/gus; on DOS the program's directory
 * on DOS. */
int os_dir_lib(char *buf, u16 size);
/* DOS: a file beside GUS.EXE, where os_dir_lib() may be elsewhere: %GUSLIB% can
 * name another disk (LT-7). GE_UNSUPPORTED on Unix. */
int os_prog_path(char *buf, u16 size, const char *name);
/* A fresh temporary file name in the temp directory (file not created). */
int os_tmp_name(char *buf, u16 size);
/* The companion ("sidecar") file of a document: kind is 'j' for its journal
 * or 'l' for its lock, or 'k' for the link file of a shared document (docrem.h).
 * Unix: dir/.name.ext.gj, dir/.name.ext.lk and dir/.name.ext.gk.
 * DOS: the extension's first two characters plus J, L or K (REPORT.GW ->
 * REPORT.GWJ, REPORT.GWL, REPORT.GWK). */
int os_path_sidecar(char *buf, u16 size, const char *doc, int kind);
/* Nonzero if file names are 8.3 and case-insensitive on this system. */
int os_names_83(void);
/* Nonzero if a name in this directory can be longer, with blanks: on Unix, and
 * where the DOS has long file names for its drive. */
#ifdef GUS_DOS
int os_names_long(const char *dir);
#else
#define os_names_long(dir) 1
#endif

/* ---- time ---- */
/* Milliseconds from a monotonic clock, wrapping at 2^32. */
u32 os_ticks(void);
/* Wall-clock seconds since 1970 UTC (DOS: local time taken as UTC). */
u32 os_time(void);
/* Seconds to add to UTC for local time at instant t (DOS: 0). */
i32 os_tz_offset(u32 t);
/* Gives up the CPU for up to ms milliseconds (DOS: INT 28h/idle loop). */
void os_sleep(u16 ms);

/* ---- added: random bytes (os_rnd_unix.c, os_rnd_dos.c) ----
 * Fills n bytes (at most 256). Returns 1 if they come from the generator of the
 * system and nobody can guess them; 0 on DOS, which has none: samples of its clocks
 * and of the last keys, different at each call but to be guessed by who knows the
 * time, and not evenly spread: for a number that must not come twice, after a hash.
 * GE_IO if the generator of the system gives nothing: there is no second choice. */
int os_random(u8 *buf, u16 n);

/* ---- identity and processes ---- */
/* Login name (DOS: %GUSUSER%, or what os_user_given() has, or "user"). */
int os_user_name(char *buf, u16 size);
/* The name typed in the settings, "" for none. */
void os_user_given(const char *name);
/* Who signs what he changes, as in the history of a document: that name, or
 * else the login name. Locks and the print queue have the login name. */
int os_author_name(char *buf, u16 size);
/* Name of this machine (DOS: %GUSHOST% or "dos"; PCs that share a drive need
 * different names, or each takes the others' locks for stale ones). */
int os_host_name(char *buf, u16 size);
/* Process id (DOS: 1). */
u32 os_pid(void);
/* 1 if a process with this id exists on this machine, 0 if not, GE_* when
 * it cannot be told (DOS: always 0). */
int os_pid_alive(u32 pid);
/* Runs a command line through the shell with standard input and output
 * redirected from and to the named files (either may be NULL), and waits.
 * Returns the exit status (>= 0) or a GE_* code. GE_UNSUPPORTED on DOS. */
int os_run(const char *cmdline, const char *in_path, const char *out_path);
/* Opens a write-only stream to a printer. name is a spooler queue on Unix
 * (NULL = default; the data is piped to "lpr [-P name]") and a device on
 * DOS (NULL = "PRN"). Use os_write and then os_spool_close, which waits for
 * the spooler and returns its status.
 * DOS: "LPT1" to "LPT3", "COM1" to "COM4" as MODE has set them, or with the
 * settings: "COM2:9600,N,8,1", and ",X" at the end if the cable has no lines for
 * DSR and CTS, so that only XOFF stops us. Any other name is a file. A printer
 * that takes nothing for 10 s because it is off or has no paper, or for 60 s for
 * no reason it tells, gives GE_NOTREADY; Esc ends the waiting with
 * GE_CANCEL. */
OsFile os_spool_open(const char *name);
int os_spool_close(OsFile f);
/* For printing in the background, on DOS: os_write() puts what is for a port
 * into buf, and os_spool_idle() sends it, for some 25 ms and without waiting.
 * It returns 1 while there is more, 0 when all is sent, an error, or
 * GE_UNSUPPORTED if f needs none of this (a spooler or a file). buf NULL: what
 * waits there is forgotten, which is how a job is cancelled. */
int os_spool_idle(OsFile f);
void os_spool_buffer(OsFile f, u8 *buf, u16 size);

/* ---- memory ---- */
/* Obtains a segment of raw memory for gusmem: at most 32768 bytes. Unix:
 * from malloc; the pages are reserved but need not be resident (a first
 * touch of a page costs about 12 ms on the CMMC-68, see DR-15). DOS: from
 * the far heap. Contents are undefined. Returns NULL when there is no
 * more. Never called on the keystroke path. */
void *os_seg_alloc(u16 size);
void os_seg_free(void *seg);
/* Makes the pages under n bytes at p resident without changing what they
 * hold. Does nothing on DOS. */
void os_seg_touch(void *p, u16 n);
/* Makes the next 16 KB of the program itself resident (idle work: from the
 * disk they take 50 ms on the CMMC-68) or, after those, the next 4 KB of its
 * variables. Returns nonzero while there is more; always 0 on DOS. */
int os_prog_touch(void);
/* Bytes of working memory the suite may take on this machine: on Unix the
 * session heap budget (2.5 MB by default, $GUSMEM in KB overrides); on DOS
 * the free conventional memory less a 24 KB reserve. */
u32 os_mem_budget(void);

/* ---- floating-point unit ----
 * 1 if the CMMC-68's FPU card (MC68881 or MC68882), or on DOS an 8087, is there
 * and works, else 0, also on the build host. The first call tries it (about 10
 * ms); without the card the address is never touched again. */
int os_fpu_probe(void);
/* Its arithmetic for the formula core (fm_arith_set, gusform.h), or NULL. */
struct FmArith;
const struct FmArith *os_fpu_arith(void);

/* ---- serial terminal (Unix; on DOS these return GE_UNSUPPORTED) ---- */
/* Puts the controlling terminal into raw mode (no echo, no signals from
 * keys, 8-bit clean), which a signal that ends the program undoes, too. */
int os_tty_open(void);
void os_tty_close(void);
/* Output flow control of the open terminal: on, off, or on only on a real line,
 * not on a pseudo-terminal (so it is when opened). While it is on, Ctrl+S stops
 * the output and Ctrl+Q starts it again, whether the user or the terminal sends
 * them: os_tty_read() obeys them and does not return them, and os_tty_write()
 * waits while the output is stopped. Returns 1 if it is on now. */
#define OS_FLOW_OFF 0
#define OS_FLOW_ON 1
#define OS_FLOW_LINE 2
#ifdef GUS_DOS
#define os_tty_flow(mode) ((void)(mode), 0)
#define os_tty_stopped() 0
#else
int os_tty_flow(int mode);
/* 1 while the output is stopped by Ctrl+S, and OS_TTY_RESUMED once when it has
 * gone on after a second or more: a terminal with a full buffer takes less. Costs
 * no system call. */
int os_tty_stopped(void);
#define OS_TTY_RESUMED 2
#endif
/* Size in character cells: from the kernel, else $COLUMNS/$LINES, else
 * 80x24. */
void os_tty_size(int *cols, int *rows);
/* Line speed in bits per second, 0 if unknown (a pty). */
u32 os_tty_baud(void);
/* $TERM, or "vt100". */
const char *os_tty_type(void);
/* 1 if the system says that the terminal takes and sends UTF-8 (the locale). */
int os_tty_utf8(void);
/* Reads up to n bytes of input, waiting at most timeout_ms (0 = poll,
 * 0xFFFF = wait for ever). Returns the count, 0 on timeout, at a signal and
 * when only Ctrl+S or Ctrl+Q of flow control came, GE_EOF when the line hung
 * up. */
i16 os_tty_read(u8 *buf, u16 n, u16 timeout_ms);
/* The time a session waits for the next key before it begins background work
 * (DR-19): os_tty_read() does it in one system call on Unix. */
#define OS_TTY_QUIET 300
/* What else ends the wait of os_tty_read(): a descriptor on which something
 * comes in that the user is to see soon, such as the line of Term or a
 * connection to another machine. The owner, a file os_*_unix.c, adds it, and
 * removes it before it closes it, when it has come to its end and while
 * somebody else reads from it. As long as it is there the idle() of some window
 * must fetch what comes: the wait ends at once while anything is left.
 * A call that waits for ever (0xFFFF) or not at all is not affected, nor is any
 * call while nothing is added.
 * On DOS there is nothing to add: who expects something looks by itself, with
 * tui_idle_in(). */
#ifdef GUS_DOS
#define os_woke() 0
#else
#define OS_WAKES 4
int os_wake_add(int fd);        /* GE_TOOBIG if there are OS_WAKES already */
void os_wake_remove(int fd);    /* nothing happens if it was not added */
/* 1 if the last os_tty_read() returned 0 because of one of them: neither a key
 * nor a pause in typing. */
int os_woke(void);
#endif
/* 1 if others have used more than a fifth of the processor since the last
 * call. Always 0 where nobody shares it. */
#ifdef GUS_DOS
#define os_crowded() 0
#else
int os_crowded(void);
#endif
/* Writes n bytes, blocking until all are accepted. */
int os_tty_write(const u8 *buf, u16 n);
/* Nonzero once after the terminal was resized (SIGWINCH). */
int os_tty_resized(void);

/* ---- PC console (DOS; on Unix these return GE_UNSUPPORTED/NULL) ---- */
typedef struct OsVideo {
    u8 cols, rows;
    u8 mono;        /* MDA/Hercules: attributes are mono */
    u8 snow;        /* CGA: wait for retrace when writing */
    u8 has_mouse;
} OsVideo;

int os_vid_open(OsVideo *v);        /* saves the mode and cursor */
void os_vid_close(void);            /* restores them */
/* Copies n cells (char byte, attribute byte pairs) from src to the screen
 * starting at column x of row y. Handles CGA snow if needed. */
void os_vid_put(int x, int y, const u8 *src, u16 ncells);
/* Moves the hardware cursor; visible 0 hides it, 1 underline, 2 block. */
void os_vid_cursor(int x, int y, int visible);
/* Key event: returns 0 on timeout, else (scan << 8) | ascii as BIOS INT 16h
 * gives it (extended keys have ascii 0 or 0xE0). */
u16 os_kbd_read(u16 timeout_ms);
/* BIOS shift flags (bit 0/1 shift, 2 ctrl, 3 alt). */
u8 os_kbd_shift(void);
/* Mouse state in cells; buttons bit 0 left, 1 right. Returns 0 if no mouse. */
int os_mouse_get(int *x, int *y, int *buttons);

/* ---- added: for the document service only ---- */
/* Gives file `to` the permission bits of file `from` (DOS: the read-only,
 * hidden, system and archive attributes). */
int os_copy_mode(const char *from, const char *to);
/* Creates a file that must not exist (GE_EXISTS) for reading and writing,
 * with the permissions and the group of the file described by like (NULL: as
 * os_open does). If it cannot have that group, the group gets no more rights
 * than everybody has: nobody can read it who cannot read the other file. */
OsFile os_create_like(const char *path, const OsStat *like);
/* Takes the lock of an open file, without waiting: exclusive, or shared with
 * others who want it shared. GE_LOCKED if that conflicts with another
 * opening of the file, in this process or any other. The system drops the
 * lock when the handle is closed or the process ends, however it ends. Only
 * programs that ask for the lock heed it. GE_UNSUPPORTED on DOS and on file
 * systems without locks. */
int os_lock_try(OsFile f, int exclusive);
int os_unlock(OsFile f);
/* Opens a file for reading and writing and takes its exclusive lock, without
 * waiting; creates it, as os_create_like does, if it does not exist. An
 * existing file gets the permissions of like too, if the user may give them.
 * *size is its size: 0 for one just created. Errors as os_open and
 * os_lock_try; then no file is left that was not there before. */
OsFile os_open_locked(const char *path, const OsStat *like, u32 *size);
/* Nonzero if path (still) names the open file f. DOS: always, as an open file
 * can be neither removed nor renamed there. */
int os_is_file(OsFile f, const char *path);
/* Closes f and removes path if it names that file. A lock on f is held until
 * the file is gone (DOS has to close it first). */
int os_close_remove(OsFile f, const char *path);

/* ---- added: memory beyond 640 KB, DOS (os_xmem_dos.c) ----
 * Expanded memory (EMS 3.2 or later, through its page frame) if there is any,
 * else extended memory (XMS). Used by gusmem only. The environment can say
 * GUSXMEM=off, =ems or =xms. */
/* Takes up to max_kb and returns how many KB it got: 0 if there is none, and
 * always on Unix. */
u16 os_xmem_open(u16 max_kb);
/* Copies n bytes from p to the place `off` (write), or back. */
int os_xmem_move(u32 off, void *p, u16 n, int write);
/* Gives it back. os_shutdown() does that, too: nobody else would, and the
 * memory would be gone until the machine is started again. */
void os_xmem_close(void);

/* ---- added: a serial line (os_ser_unix.c, os_ser_dos.c) ----
 * One at a time, for Term: a modem or a cable to another machine; on Unix also
 * a command that runs on a pseudo-terminal instead. No call waits for the line.
 * On DOS bytes come and go by interrupt, through the UART itself. */
#define OS_SER_XON 0x01     /* flow control by XON and XOFF */
#define OS_SER_RTS 0x02     /* by the lines RTS and CTS */
typedef struct OsSerSet {
    u32 baud;               /* 300 to 115,200 */
    u8 bits;                /* 7 or 8 */
    u8 parity;              /* 'N', 'E' or 'O' */
    u8 stop;                /* 1 or 2 */
    u8 flow;                /* OS_SER_* */
} OsSerSet;
/* name: a device ("/dev/tty01"; DOS: "COM1" to "COM4", or "COM3/3E8/5" with
 * the address and the interrupt of the port). buf is room for what comes in and
 * goes out until it is fetched, `size` bytes that stay where they are until
 * os_ser_close(): only DOS uses it, where 9,600 bits/s fill 1 KB a second.
 * GE_NOTFOUND: there is no such port; GE_LOCKED: it is in use; GE_BUSY: a line
 * is open; GE_RANGE: the port cannot do that. */
int os_ser_open(const char *name, const OsSerSet *set, u8 *buf, u16 size);
/* Runs a command (NULL: the user's shell) on a pseudo-terminal of this size.
 * GE_UNSUPPORTED on DOS. */
int os_ser_run(const char *cmd, int cols, int rows);
/* The pseudo-terminal has another size now; its command is told. */
void os_ser_size(int cols, int rows);
/* Gives the port back as it was, or hangs up on the command. Without an open
 * line it does nothing. os_shutdown() calls it. */
void os_ser_close(void);
/* Another speed and so on for the open line. */
int os_ser_set(const OsSerSet *set);
/* Fetches up to n bytes that have come in: their number, 0 for none, GE_EOF
 * when the command has ended or the device is gone. */
i16 os_ser_read(u8 *buf, u16 n);
/* Gives up to n bytes to the line. Returns how many it took, 0 if it cannot
 * take any now. */
i16 os_ser_write(const u8 *buf, u16 n);
/* A break: 0.3 s of zero. Hanging up: DTR off for 1 s. Both wait so long. */
void os_ser_break(void);
void os_ser_hangup(void);
typedef struct OsSerInfo {
    u8 open;                /* 0 no, 1 a line, 2 a command */
    u8 carrier, cts;        /* what the modem says; 1 where that is not known */
    u16 uart;               /* DOS: 8250, 16450 or 16550 */
    u32 lost;               /* times that bytes were lost since it was opened */
    u16 waiting;            /* bytes that have not been sent yet */
} OsSerInfo;
void os_ser_info(OsSerInfo *i);
/* For who fetches what comes in as soon as the event loop asks: until the line
 * is closed it ends the wait of os_tty_read() (os_wake_add()), but not while
 * a helper has it. Returns 0 if it does not, as on DOS: then the caller has to
 * look by itself. */
#ifdef GUS_DOS
#define os_ser_wakes() 0
#else
int os_ser_wakes(void);
int os_ser_fd(void);        /* of the open line, for os_net_unix.c; or -1 */
#endif
/* Unix: starts a shell command that has the line as its standard input and
 * output (rz, sz) and writes its messages to a file. GE_UNSUPPORTED on DOS.
 * Do not read or write the line until os_ser_helped() says that it has ended:
 * 0 it runs, 1 it has, with *status, or a GE_* code. With stop it is asked to
 * end. */
int os_ser_help(const char *cmd, const char *messages);
int os_ser_helped(int *status, int stop);

/* ---- added: room on a disk (os_disk_unix.c, os_disk_dos.c) ----
 * How much of the disk with this file or directory the calling user can still
 * fill, in KB and in thousandths of the disk. */
int os_disk_free(const char *path, u32 *kb, u16 *permille);

/* ---- added: connections (os_net_unix.c, os_net_dos.c) ----
 * To the server and to its clients (docs/phase3/server.md). An address is
 *   unix:PATH              a Unix socket; PATH has at most 103 bytes
 *   tcp:ADDRESS[:PORT]     four numbers, no name: looking one up would wait
 *   tty:DEVICE:SPEED       the serial line of os_ser_open(), 8 bits, no parity
 * All carry a stream of bytes, and only os_net_wait() waits. On DOS everything
 * gives GE_UNSUPPORTED. os_shutdown() does not close them. */
typedef int OsNet;          /* >= 0 when open */
#define OS_NET_PORT 4870
/* Waits for others to connect. A Unix socket has the mode 0666, whatever the
 * umask: the directory decides who can reach it; the name of one whose program was killed is taken over. GE_RANGE:
 * no such address; GE_LOCKED: somebody listens there; GE_EXISTS: PATH is a file
 * of another kind; GE_NOTFOUND: no such directory or device, or this machine
 * does not have that address; GE_BUSY: the serial line is in use here. */
OsNet os_net_listen(const char *addr);
/* The next one who has connected. GE_NOTFOUND: nobody now. GE_NOMEM: no room for
 * him; he goes on waiting, and os_net_wait() goes on telling of him, so leave it
 * out there until something was closed. A serial line has one connection at a
 * time: it begins when bytes come and none is open. GE_EOF: the line is gone. */
OsNet os_net_accept(OsNet at);
/* Connects. TCP may still be at it afterwards: until then reading and writing
 * give 0, and os_net_wait() tells of OS_NET_WRITE when it is done or has failed.
 * GE_NOTFOUND: nobody listens there; GE_BUSY: too many are connecting. */
OsNet os_net_connect(const char *addr);
/* Who is at the other end of a unix: connection that was accepted: the number of
 * the account his program ran under when it connected, and its name. The system
 * says so, not he. GE_NOTFOUND: *uid is right, but no account has that number;
 * GE_TOOBIG: nor does a name that does not fit come in part. GE_UNSUPPORTED for
 * every other net: nothing is known. */
int os_net_peer(OsNet net, u32 *uid, char *name, u16 size);
/* Fetch and give up to n bytes, as os_ser_read() and os_ser_write(): how many, 0
 * for none now. Less than 0: the connection is of no more use. GE_EOF: the other
 * side has closed it or is gone; GE_NOTFOUND: there is no way to it. After
 * that from os_net_write() there may still be something to read. */
i16 os_net_read(OsNet net, u8 *buf, u16 n);
i16 os_net_write(OsNet net, const u8 *buf, u16 n);
/* Also for what os_net_listen() gave: the name of a Unix socket goes then. What
 * was written still arrives, but not over a serial line, and over TCP not surely
 * if something that came was not read. Less than 0: nothing happens. */
void os_net_close(OsNet net);
#define OS_NET_READ 0x01    /* something to read, somebody to accept, or an end */
#define OS_NET_WRITE 0x02   /* room to write, or an end */
typedef struct OsNetWait {
    OsNet net;              /* less than 0: passed over */
    u8 want;                /* OS_NET_*; 0: passed over */
    u8 got;
} OsNetWait;
#define OS_NET_WAITS 64
#define OS_NET_EVER 0xFFFFFFFFUL
/* Waits until one of n connections has what is wanted, and sets got of each.
 * Returns how many have something, 0 when the time is over and at a signal;
 * GE_TOOBIG for more than OS_NET_WAITS. The time may be short by 0.1 s on the
 * CMMC-68, whose kernel counts what passed before the call as well: who has
 * something to do at a time looks at os_ticks() and waits again. */
int os_net_wait(OsNetWait *w, u16 n, u32 timeout_ms);
/* For os_wake_add(): remove it there before os_net_close(). */
#ifndef GUS_DOS
int os_net_fd(OsNet net);
#endif

/* ---- added: a program without a terminal (os_srv_unix.c) ----
 * For gusd; there is nothing of it on DOS. */
#ifndef GUS_DOS
#define OS_SRV_STOP 0x01    /* TERM, INT */
#define OS_SRV_AGAIN 0x02   /* HUP: read the settings again */
/* From now on these signals end nothing. What is returned goes into the list of
 * os_net_wait() with OS_NET_READ: so none is missed that comes just before the wait.
 * os_srv_caught() then says which there were. A full disk and a peer that is gone end
 * nothing either. */
OsNet os_srv_signals(void);
int os_srv_caught(void);
/* Goes on in the background: 1 in the process that was called, which is to end, 0
 * in the one that goes on, without a terminal. Before any lock is taken. */
int os_srv_background(void);
/* Files and directories made from now on are for this account alone; this directory
 * can be gone through by all (a socket in it reached), but not listed. */
void os_srv_private(void);
int os_srv_searchable(const char *dir);
/* Forces to the disk which names a directory has: a file that was renamed has its new
 * name after a power failure, too. */
int os_srv_dir_sync(const char *dir);
u32 os_srv_uid(void);       /* the account this program runs under */
/* A line from standard input, without showing it if that is a terminal. Its length,
 * GE_EOF, or GE_TOOBIG. */
int os_srv_secret(const char *prompt, char *buf, u16 size);
#endif

#endif

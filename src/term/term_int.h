/* term_int.h -- private to Term and its tests. */
#ifndef TERM_INT_H
#define TERM_INT_H

#include "gusterm.h"
#include "gusio.h"
#include "gusmem.h"
#include "guscore.h"
#include "gusos.h"
#include "app_int.h"
#include "teemu.h"
#include "tmxfer.h"

/* ================= connections (tmconn.c) ================= */

/* One of the user's connections. They are kept in <config>/term.ini:
 *     [Name]
 *     line=/dev/tty01          (COM1; or !command, Unix only)
 *     speed=9600
 *     form=8N1
 *     flow=xon                 (none, xon, rts, both)
 *     back=127                 what the backspace key sends, or 8
 *     echo=1  modem=1  phone=555-1234  init=ATZ
 * Lines that are not known are lost when Term writes the file. */
typedef struct TmConn {
    char name[24];
    char line[64];
    char phone[40];
    char init[40];
    OsSerSet set;
    u8 back;
    u8 echo;
    u8 modem;
} TmConn;

#define TM_CONNS 24

typedef struct TmList {
    u16 n;
    TmConn c[TM_CONNS];
} TmList;
/* NULL if there is no memory. Without a file it holds what most will need.
 * mem_pfree() it. */
TmList *tm_list_load(void);
int tm_list_save(const TmList *l);
void tm_conn_default(TmConn *c);
/* "9600 8N1" and so on. */
void tm_conn_text(const TmConn *c, char *buf, u16 size);
/* The list as a box. Returns 1 with the connection chosen. */
int tm_choose(TmConn *c);
/* Whether a line exists; for tests, which know nothing of the devices. */
extern int (*tm_line_there)(const char *line);
/* The connection of this name (NULL: the first that is a modem,
 * before others one whose line is there). */
int tm_find(const char *name, TmConn *c);

/* ================= what has scrolled off (tmback.c) ================= */

#define TM_BLOCK 2048           /* may go to the swap file (gusmem.h) */
#define TM_BLOCKS 64

typedef struct TmBack {
    MemH h[TM_BLOCKS];
    u16 lines[TM_BLOCKS];
    u16 used;                   /* bytes of the last one */
    u8 first, n, most;          /* a ring of blocks */
    u16 total;                  /* lines */
} TmBack;
void tm_back_init(TmBack *b);
void tm_back_free(TmBack *b);
/* Without memory the oldest lines go, or then the new one is not kept. */
void tm_back_add(TmBack *b, const ScrCell *row, u16 cols);
/* Line i, 0 = the oldest, into cols cells. */
void tm_back_get(const TmBack *b, u16 i, ScrCell *out, u16 cols);

/* ================= the window (tmwin.c) ================= */

#define TM_OFF 0
#define TM_ON 1
#define TM_ENDED 2              /* the other side has gone */

#define TM_RING 4096            /* room for the interrupt on DOS */
#define TM_SLICE 256            /* bytes for one slice of idle work */
#define TM_SHOW_MS 150          /* how long text may pour in unseen */

typedef struct Term {
    TuiWin *win;
    TuiWin *full;               /* covers all of the screen, or NULL */
    TeEmu emu;
    TmBack back;
    TmConn conn;
    u8 online;                  /* TM_* */
    u8 carrier;
    u8 echo;
    u8 voff;                    /* the first row of it in the window */
    u16 sb;                     /* lines scrolled back */
    /* linear mode: lines that have gone off the top; 1 + the number of the
     * last line told, counted with them; what sb was */
    u32 gone, told;
    u16 told_sb;
    u32 dirty_at;               /* since when there is something to show, */
    u8 dirty;                   /* if there is */
    u32 in_at;                  /* when something came or was typed last */
    u8 pours;                   /* the last look at the line found some */
    u8 wakes;                   /* the line wakes the event loop */
    u32 lost;
    u8 *ring;
    u8 out[128];                /* typed, not yet taken by the line */
    u8 nout;
    /* capture */
    OsFile log;                 /* -1: none */
    u8 log_all, log_state;
    u8 log_dirty;
    IoWr logw;
    u8 *log_buf;
    /* a text that is being sent */
    OsFile text;                /* -1: none */
    u32 text_size, text_at;
    u16 text_pause;             /* after each line, ms */
    u32 text_wait;              /* no more before */
    u8 text_waits, text_cr;
    u8 text_n, text_pos;
    u8 text_buf[64];
    OsFile printer;             /* -1: none */
    u8 print_bad;
} Term;
extern Term *tm;                /* the window, NULL if there is none */

/* Shows the window, without a connection if there was none. */
int tm_show_window(void);
/* Ends the connection there is, after asking (ask), and makes this one. The
 * user is told of errors. */
int tm_connect(const TmConn *c, int ask);
void tm_disconnect(void);
/* To the other side. */
void tm_send(const u8 *s, u16 n);
/* From it: shows and captures. */
void tm_take(const u8 *s, u16 n);
/* Fetches a slice of what has come. Returns its length. */
i16 tm_fetch(void);
/* After n bytes were fetched: 1 if what has changed is to be shown now. */
int tm_show_due(i16 n, u32 now);
/* Has what changed painted. */
void tm_show(void);
void tm_status(void);
int tm_full(int on);
void tm_say(u16 text);          /* a message of STR_* on the status line */

/* ================= capture and sending text (tmtext.c) ================= */
void tm_log_begin(void);
void tm_log_end(void);
void tm_log_put(const u8 *s, u16 n);
void tm_log_flush(void);
void tm_text_begin(void);
void tm_text_end(void);
/* Sends some more of it. Returns 1 if there is more to do at once. */
int tm_text_slice(void);
/* The printer of the other side is ours. */
void tm_print(const u8 *s, u16 n);

/* ================= files and modems ================= */
void tm_xfer(int send);                 /* tmxfui.c: asks for all */
/* CONTRACT: the caller has the line for itself. Says what the modem answers
 * to `cmd` within ms: GE_OK with the line in buf, GE_CANCEL, GE_IO (nothing). */
int tm_modem_ask(const char *cmd, char *buf, u16 size, u32 ms);
/* 1 if this is an answer that ends a command, else 0. */
int tm_modem_final(const char *line);
/* The digits of a number as a modem wants them. Returns how many. */
int tm_number(const char *number, char *buf, u16 size);
void tm_dial_connection(void);          /* the phone number of conn */
void tm_hangup(void);

#endif

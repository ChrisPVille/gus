/* app_int.h -- private to the session (src/app), Desk and their tests. */
#ifndef APP_INT_H
#define APP_INT_H

#include "gusapp.h"
#include "gusio.h"

#define APP_KEYS 64             /* settings */
#define APP_KEY_MAX 40          /* bytes of a key with its NUL */
#define APP_VALUE_MAX 128       /* bytes of a value with its NUL */
#define APP_RECENT_MAX 16

/* ---- files of the session (appfile.c) ---- */

/* For tui_file_names(): GE_UNSUPPORTED if `typed` can stay as it is. */
int app_make_name(char *path, u16 size, const char *dir, const char *typed,
                  const char *ext);

/* Gives back what app_kept() gave. */
void app_kept_free(void);

/* The session was started without a file: see app_start_dir(). */
extern u8 app_no_file;

/* Path of a file in the settings directory. */
int app_config_path(char *buf, u16 size, const char *name);
/* The first `len` characters of a path as the user is shown it: the home
 * directory is ~ (not on DOS), a '/' at the end goes, and of what does not fit
 * the beginning is left out, with > in its place. */
void app_dir_text(char *buf, u16 size, const char *path, u16 len);

/* Writing a file in the settings directory so that a crash leaves the old
 * one: into gus.tmp, which then takes its name. */
typedef struct AppSave {
    IoWr w;
    OsFile f;
    char path[GUS_PATH_MAX];
    char tmp[GUS_PATH_MAX];
    u8 buf[256];
} AppSave;
/* NULL with *status set if it cannot be written. */
AppSave *app_save_begin(const char *name, int *status);
int app_save_end(AppSave *s);           /* frees s */

/* Copies a file with its permission bits; an existing target is replaced
 * once the copy is complete. fn (may be NULL) is told how far it is, 0 to
 * 1000, and may return an error to stop the copy. */
typedef int (*AppProgressFn)(void *ctx, u16 permille);
int app_copy_file(const char *from, const char *to, AppProgressFn fn,
                  void *ctx);

/* ---- reading and writing a file with a progress box (apptell.c) ----
 * Between begin and end the streams whose `tell` is app_tell show how far they
 * are, and fail with GE_CANCEL once the user pressed Esc. Otherwise app_tell
 * does nothing, so functions that batch mode uses, too, may always set it.
 * size: bytes there will be, a guess for what is written. */
void app_tell_begin(const char *title, const char *text, u32 size);
void app_tell_end(void);
int app_tell(u32 at);
int app_tell_only(u32 at);      /* the same, but nothing stops */
void app_tell_from(u32 at);     /* the next stream begins here */
/* A RecStepFn: after every 16th record. ctx: the IoRd. */
int app_tell_step(void *rd, u16 added);
u32 app_file_size(const char *path);    /* 0 if there is none */
u32 app_open_size(OsFile f);            /* and back to its beginning */

/* The trash directory; created if missing. */
int app_trash_dir(char *buf, u16 size);

/* ---- modules (appmod.c) ---- */

/* Calls a module's init the first time. */
int app_module_use(const GusModule *m);
/* The type of a document by its extension and, for record files, its schema;
 * NULL: no document of GUS (apptitdo.c). Its module must be in use. */
const DocType *app_doc_type(const char *path);
/* 1 if the module has files of its own and so can create documents. */
int app_module_creates(const GusModule *m);
/* 1 if documents are worked on in it: not the viewer, not the archives. */
int app_module_works(const GusModule *m);
/* Opens a file in this module. If documents are worked on in it, the file enters
 * the recent list. */
int app_open_in(const GusModule *m, const char *path);

/* ---- documents (appdoc.c) ---- */
/* What the document service has to say to the user and asks of the session;
 * begins to complete what the last session left. */
void app_docs_start(void);
void app_docs_end(void);
/* In batch mode this is enough: it finds the types of all modules. */
void app_docs_types(void);
/* Completes the file of a document in idle time (doc_settle_slice), and tells
 * the user. GE_BUSY: not now, it is at another. With NULL it only tells that. */
int app_doc_complete(const char *path);
int app_doc_progress(int what, u16 permille);       /* appmain.c */

/* ---- documents that were never saved (appunsav.c) ---- */
/* How many a crash has left, as far as is known. */
extern u8 app_unsaved_n;
void app_unsaved_look(void);        /* counts them again */
/* At the start: the same, and a line for who does not see the home window. */
void app_unsaved_say(void);
/* The list of them. 1: the user has opened one. */
int app_unsaved(void);
/* The same if there are some of this module. */
int app_unsaved_offer(const GusModule *m);

/* ---- notifications (appmain.c) ---- */
#define APP_NOTES 24
/* The i-th latest line given to app_notify, NULL if there is none. */
const char *app_note(int i);
/* Into the list only: for what the user is looking at anyway. */
void app_note_keep(const char *text);
u32 app_note_time(int i);           /* when that was, UTC */
u32 app_note_count(void);           /* changes with every line, and by clearing */
void app_notes_clear(void);

/* ---- reminders (appremind.c) ---- */
/* Idle work: shows what is due. The first call reads the file. */
void app_remind_look(void);
void app_remind_reset(void);
/* app_agenda_each() for n sources at once, k being the index of the one a line
 * is of: the file is read only once. */
typedef void (*AppAgendaAllFn)(void *ctx, int k, i32 day, u32 id,
                               const char *text);
int app_agenda_all(const char *const *sources, int n, i32 to,
                   AppAgendaAllFn fn, void *ctx);
/* A number that changes with every app_agenda_set() that changed something. */
u16 app_agenda_changes(void);

/* ---- the command line and the session (appmain.c) ---- */
#define APP_RUN 0               /* interactive: mod, or files, or neither */
#define APP_BATCH 1
#define APP_HELP 2
#define APP_VERSION 3
#define APP_BAD 4               /* bad: the argument not understood */
#define APP_NOBATCH 5           /* the module has no batch mode */

typedef struct AppArgs {
    int mode;
    const GusModule *mod;       /* NULL if none was named */
    int first;                  /* argv[first..]: its files or arguments */
    const char *bad;
} AppArgs;
/* The rules: a program name "gusNAME" or a first argument that is the name
 * of a module chooses that module. Of what remains, any argument that
 * starts with "--" means batch mode, and all of it goes to the module; so
 * does a first word for Cal that asks for a list (`gus cal today`).
 * Without a module only "--help" and "--version" are known. */
void app_parse(AppArgs *a, int argc, char **argv);

/* Starts the screen (drv as for tui_init) and shows Desk's home window. */
int app_start(const ScrDriver *drv);
/* Applies the settings "theme" and "keymap" to the running kit. */
void app_apply_look(void);
/* Says on the last line, once and never again, what Esc and the PF keys are on
 * a terminal without Alt, or that Ctrl+W closes the window and what Save is. */
#define APP_NOTE_ESC 0
#define APP_NOTE_CLOSE 1
#define APP_NOTE_LINES 2        /* linear mode, at each start */
void app_key_note(int what);            /* appkeys.c */
/* Lets the formula core use the FPU card, if there is one, as the settings
 * "fpu" and "fpu.functions" say. The core calls it (fm_arith_find) when it
 * is about to calculate for the first time. */
void app_find_fpu(void);
/* Forgets everything: settings, recent files, initialised modules. */
void app_reset(void);

void app_settings_free(void);
void app_recent_free(void);         /* flushes first */
/* app_recent_add() for a file opened in this module. */
void app_recent_add_in(const char *path, const GusModule *m);
/* Writes what app_recent_add has noted to the file: idle work. */
void app_recent_flush(void);
int app_recent_due(void);               /* 0: that has nothing to do */
void app_modules_reset(void);

#endif

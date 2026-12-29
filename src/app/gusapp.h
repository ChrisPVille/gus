/* gusapp.h -- ICD-4 part 2: the session. Module entry points, settings,
 * recent documents and opening things by name. Linked into the one `gus`
 * program (and GUS.EXE); src/main/main.c holds the module table.
 *
 * The session process holds every module (decision 8). `gus` with no
 * arguments starts Desk; `gus FILE...` opens the files in their modules;
 * `gus MODULE [args]` and the link names `guswrite`, `guscalc` ... start
 * one module; `gus MODULE --export FMT` etc. run in batch with no screen
 * (design rule 12, FF-7).
 */
#ifndef GUSAPP_H
#define GUSAPP_H

#include "gus.h"
#include "gustui.h"

/* ---- modules ---- */
typedef struct GusModule {
    const char *name;       /* "write": the batch word and command prefix */
    const char *title;      /* "Write" */
    const char *exts;       /* extensions it opens, "gw;txt;md"; the first
                             * is its native one. NULL if it opens no files */
    /* Called once, the first time the module is used in a session (rule
     * 14: nothing before that). Registers command handlers. */
    int (*init)(void);
    /* Opens a document window on path, or a new untitled document when
     * path is NULL. Reports its own errors to the user. */
    int (*open)(const char *path);
    /* Batch mode: argv[0] is the module name. Uses OS_STDIN/OS_STDOUT and
     * returns the process exit status. No screen is open. NULL if the
     * module has no batch mode. */
    int (*batch)(int argc, char **argv);
    /* Fills buf with a one-line description of a file for quick view and
     * the file manager ("Write document, 12 KB, 'Third-quarter report'").
     * May be NULL. */
    int (*describe)(const char *path, char *buf, u16 size);
} GusModule;

/* The table in src/main/main.c, ended by an entry with name == NULL. */
extern const GusModule *const gus_modules[];

const GusModule *app_module(const char *name);          /* NULL if none */
const GusModule *app_module_for(const char *path);      /* by extension */
/* Opens a file in the module for its extension (initialising it first);
 * unknown extensions open in the first module that lists "*" or, if none,
 * give GE_UNSUPPORTED. Adds the file to the recent list on success. */
int app_open(const char *path);
/* A new untitled document in the named module. */
int app_new(const char *module);
/* The session's main function: parses the command line as described above
 * and runs batch mode or the interactive session. Returns the exit
 * status. */
int app_main(int argc, char **argv);

/* ---- settings (DK-5) ----
 * Text file <config>/gus.ini: "key=value" lines, '#' comments, unknown
 * keys kept. Known keys: term (auto, vt100, vt102, vt220, ansi, xterm,
 * linear), theme, keymap, printer (spool queue or device), print.driver
 * (ps, pcl, text), paper, user.name, user.initials, autosave (seconds),
 * marks (show paragraph marks), home.dir (start directory of file
 * dialogs), fpu (auto, off: whether formulas use the FPU card),
 * fpu.functions (on, off: the card also does SIN, LN, ^ ..., whose last
 * digits then depend on the machine; see formula.md). Loaded at start; saved when changed. */
const char *app_setting(const char *key, const char *fallback);
i32 app_setting_num(const char *key, i32 fallback);
int app_setting_set(const char *key, const char *value);    /* and saves */

/* ---- recent documents (DK-1) ----
 * <config>/recent: one path per line, newest first, at most 16. */
int app_recent_count(void);
const char *app_recent(int i);
void app_recent_add(const char *path);

/* ---- notifications (DK-10, minimal in Phase 1) ----
 * A line shown on the status line and kept in the session's list (the
 * notification centre arrives in Phase 2). */
void app_notify(const char *text);
/* Reminders to come, for modules that need not be in use then: each line of
 * `lines` is "MINUTE TEXT", the minute counted since 1970 in local time. They
 * replace all that `source`, the name of the module, gave before, and are kept
 * in <config>/remind; when one is due this session or a later one gives its
 * text to app_notify() and rings the bell. The past is ignored. Together at
 * most 12,000 bytes; what does not fit is left out. */
int app_remind_set(const char *source, const char *lines);
/* What Desk's home window shows of the days to come, also when the module is
 * not used in the session: each line is "DAY ID TEXT", the day counted since
 * 1970, in the order in which they are to be shown. They replace all that
 * `source` gave before and are kept in <config>/agenda. A module gives those
 * of the next weeks, and calls desk_home_changed(). */
int app_agenda_set(const char *source, const char *lines);
/* Calls fn for each line of `source` up to day `to`. */
typedef void (*AppAgendaFn)(void *ctx, i32 day, u32 id, const char *text);
int app_agenda_each(const char *source, i32 to, AppAgendaFn fn, void *ctx);

/* ---- trash (DK-3) ----
 * Moves a file or an empty directory into <data>/trash/ under a unique
 * name and records its origin in <data>/trash/index (one "name<TAB>
 * original path<TAB>time" line each). */
int app_trash(const char *path);

#endif

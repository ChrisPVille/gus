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
#include "gusdoc.h"

/* ---- modules ---- */
typedef struct GusModule {
    const char *name;       /* "write": the batch word and command prefix */
    const char *title;      /* "Write" */
    const char *exts;       /* extensions it opens, "gw;txt;md"; the first
                             * is its native one, none if it begins with
                             * ';' (it makes no documents). NULL if it opens
                             * no files */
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
 * give GE_UNSUPPORTED. On success the file enters the recent list, unless
 * it is only looked at. */
int app_open(const char *path);
/* A new untitled document in the named module. */
int app_new(const char *module);
/* The session's main function: parses the command line as described above
 * and runs batch mode or the interactive session. Returns the exit
 * status. */
int app_main(int argc, char **argv);

/* ---- documents (appdoc.c) ----
 * What all modules tell the user in the same words. That a file or a journal
 * cannot be written is told by the session itself (doc_trouble_set). */
/* A change was refused (what as for tui_error). If that is because the journal
 * cannot be written the user knows, and what he types meanwhile must not end up
 * in a box: a line of text and the bell. */
void app_doc_error(const Doc *d, const char *what, int status);
/* '+' while the file of a save is still to be written, '!' if that has failed,
 * else a space. */
int app_doc_sign(const Doc *d);
/* The last field of the last line, in up to 9 letters: Saved, Changed, Saving,
 * Not saved, Read only; "" for a new document in which nothing was typed. Of a
 * shared document how its link is (doc_share()). sign
 * is what rec_book_sign() says, 0 for other documents. */
const char *app_state(const Doc *d, int sign);
/* 1: it has changes that the user is asked about before it closes. Of a shared document
 * never: its copy is saved then, and the server has the changes, or gets them. */
int app_doc_asks(const Doc *d);
/* Another one when app_state(d, 0) says another word. Who shows it after each
 * key keeps the word: on DOS that text may have to be loaded. */
#define APP_STATE_KEY(d) doc_state(d)
/* The field for the colleagues in a shared document, with the line end before it and
 * its rank: "BK" in 6 cells. "" for a document that is not shared. */
#define APP_MARKS 12
#define app_marks(d, buf) \
    (doc_share(d) != 0 ? app_marks_of(d, buf) : (void)(*(buf) = '\0'))
void app_marks_of(const Doc *d, char *buf);
/* A box: "Cannot <what>:" and who has the document open, since when. If that is
 * this session it offers to go to the window: 1 if the user went there. */
int app_doc_in_use(const char *what, const char *path, const DocLockInfo *who);
/* After opening one that can only be read since a window of this session has it:
 * says so and offers to go there. 1: the user did. notes: it is Notes that asks. */
int app_doc_mine(const char *name, const char *path, int notes);
/* 1 if the path is that of a note. */
int app_is_note(const char *path);
/* Before saving: 1, and that box, if the document is only to be read because
 * another session has it. verb: "save %s". */
int app_doc_held(const Doc *d, u16 verb);
/* Before a document is closed whose file cannot be written though it was
 * saved: tries once more, then explains and asks. 0: stay. */
int app_doc_leave(Doc *d, const char *name);
/* After an import: tells of the characters that GUS has not (io_tags). */
void app_import_tags(void);
/* After opening: says that the last session ended while it wrote the file and
 * what was restored. 0: that was not so. */
int app_doc_completed(const char *name, const DocOpenInfo *info);

/* ---- settings (DK-5) ----
 * Text file <config>/gus.ini: "key=value" lines, '#' comments, unknown
 * keys kept. Known keys: term (auto, vt100, vt102, vt220, ansi, xterm,
 * linear: lines of text for screen readers), screen.charset (auto, ascii,
 * latin1, dec, dec7, utf8, on DOS 437, 850, 858: what the screen shows beyond
 * ASCII), screen.marks (1, 0: stand-ins are marked), theme, keymap (auto, cua, vt100,
 * wordstar, lotus), printer (spool queue or device), print.driver
 * (ps, pcl, text), paper, user.name, user.initials, autosave (seconds),
 * marks (show paragraph marks), home.dir (start directory of file
 * dialogs), print.compress (on, off: PDF files are compressed), print.charset
 * (auto, ascii, latin1, cp437, cp850, utf8: see PR_CS_* in gusprint.h),
 * export.charset (utf8, 1252, 437, 850, ascii: CSV, text and Markdown that are
 * written for other programs), fpu (auto, off: whether formulas use the FPU card or 8087),
 * fpu.functions (on, off: the card also does SIN, LN, ^ ..., whose last
 * digits then depend on the machine; see formula.md), date.insert (iso, long:
 * how the calendar of the accessories writes a date), cards.book1 to 4 (address
 * books of others), cards.me (id of the user's own contact), cal.zone,
 * cal.hours (9:00-17:00), cal.workdays (12345, 0 is Sunday). Loaded at start;
 * desk.days (tasks on the home window, so many days ahead: 7);
 * saved when changed. */
const char *app_setting(const char *key, const char *fallback);
i32 app_setting_num(const char *key, i32 fallback);
int app_setting_set(const char *key, const char *value);    /* and saves */
/* Where a file dialog begins for a document that has no place yet: in the
 * directory used last in this session; else in that of the setting home.dir;
 * else in the current one; but if GUS was started in the user's home directory
 * and without the name of a file, in that of his data (~/gus, GUSDATA). Good until
 * the next call. */
const char *app_start_dir(void);
/* What a dialog was left with, for the next time: `size` bytes, zeros at first, that
 * are there from the first use to the end of the session. `title` heads the message if
 * there is no memory; then NULL. */
enum {
    KEPT_CARDS_IN, KEPT_CARDS_OUT, KEPT_PLAN_IN, KEPT_PLAN_OUT, KEPT_CAL_IN,
    KEPT_CAL_OUT, KEPT_CAL_INVITE, KEPT_TERM_LOG, KEPT_TERM_TEXT, KEPT_RUN,
    KEPT_SEARCH, KEPT_WRITE_FIND, KEPT_CALC_FIND, KEPT_COUNT
};
void *app_kept(int which, u16 size, const char *title);

/* ---- recent documents (DK-1) ----
 * <config>/recent: one path per line, newest first, at most 16; behind a tab
 * the title that the document had, and behind another one the module it was opened
 * in if that is not the one for its extension (`gus write README`). */
int app_recent_count(void);
const char *app_recent(int i);
const char *app_recent_title(int i);        /* "" if there is none */
void app_recent_add(const char *path);
/* Opens entry i, in the module that it was opened in before. */
int app_recent_open(int i);

/* ---- titles (FF-5, LT-4) ----
 * File names may have eight letters only; the title of a document is a line in
 * its header, "%title The Garden in Its First Year", and goes wherever the file
 * goes. */
#define APP_TITLE_MAX 120
/* The title in a file of GUS, read from its first lines. Returns 0, and "" in
 * buf, if it has none. */
int app_title(const char *path, char *buf, u16 size);
/* "REPORT.GW - The Garden in Its First Year"; title may be NULL or "". */
void app_caption(char *buf, u16 size, const char *name, const char *title);
/* Makes buf the path, or, if a message `fmt` with it is wider than the status
 * line, "/home/.../2026/report.gw": without some of its directories. Its first
 * one stays and as many of the last ones as there is room for, and always all
 * of its last part. On DOS it has '\\' for '/'. Returns buf. */
const char *app_path_fit(char *buf, u16 size, const char *path,
                         const char *fmt);
/* A path in dir for a document of this title: at most eight letters of it, and
 * a number if a file has that name. Small letters on Unix. */
int app_name_83(char *path, u16 size, const char *dir, const char *title,
                const char *ext);
/* Nonzero if DOS takes this as the name of a file. */
int app_is_83(const char *name);
/* The title of an open document; changing it is an operation (undo). */
void app_doc_title(Doc *d, char *buf, u16 size);
int app_doc_title_set(Doc *d, const char *title);
int app_doc_title_ask(Doc *d);              /* with a dialog */
/* The same for a file that is not open: GE_LOCKED if it is, GE_BUSY if it has
 * work that was not saved, GE_UNSUPPORTED if it can have no title. */
int app_title_set(const char *path, const char *title);

/* ---- notifications (DK-10) ----
 * A line shown on the status line and kept in the session's list, which the
 * notification centre of Desk shows: reminders, and every job that has ended
 * -- printing, importing and exporting, searching, packing, sending files, a
 * command of the system -- whether the user waited for it or not. A job that
 * failed while he waited has told him with a box. New mail is for Post (Phase
 * 3) to report here, with the same call. */
void app_notify(const char *text);
/* The same with a format, as gus_fmt(); at most 159 characters. */
void app_notifyf(const char *fmt, ...);
/* Says that something was done which Undo takes back in the active window:
 * "Deleted Anna Berg   Ctrl+Z Undo". A text that is too long for that is cut. */
void app_undo_msgf(const char *fmt, ...);
/* After view.newwindow: that the window in front is another view of the
 * document, unless it is still `was`. */
void app_view_msg(const Doc *d, const TuiWin *was);
/* A hint made of a STR_* and the keys of up to 6 commands, ended by 0. */
void app_hint(u16 fmt, int context, const u16 *cmds);
/* Reminders to come, for modules that need not be in use then: each line of
 * `lines` is "MINUTE TEXT", the minute counted since 1970 in local time. They
 * replace all that `source`, the name of the module, gave before, and are kept
 * in <config>/remind; when one is due this session or a later one rings the
 * bell and shows its text until it can have been read. The past is ignored. Together at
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

/* ==== links to any object (NT-8, applink.c) ==== begin
 * docs/formats/links.md. A link is text like any other, so it works in every
 * document, in a note, and in the source field of a task:
 *
 *     [[gus:report.gw#Third Quarter]]             a heading in a document
 *     [[gus:budget.gc#Sheet1!B3:D9|the budget]]   cells, and a text to show
 *     [[gus:cards.grf#17|Ada Lovelace]]           the record with this id
 *
 * PATH is relative to the directory of the document with the link, else to
 * that of the user's data (~/gus), or absolute. POSITION, which may be missing,
 * is made and understood by the module alone. '%', '#', '|', '[' and ']' in
 * either are written %25 and so on. */
#define APP_POS_MAX 80          /* bytes with the NUL */
#define APP_LABEL_MAX 64
#define APP_LINK_MAX 360        /* of a whole link with its brackets */
typedef struct AppLink {
    char path[GUS_PATH_MAX];
    char pos[APP_POS_MAX];
    char label[APP_LABEL_MAX];
} AppLink;
/* Takes n bytes "gus:PATH#POSITION|LABEL", with or without [[ ]], apart.
 * Returns 0 if they are no such link. */
int app_link_parse(AppLink *l, const char *text, u16 n);
/* Writes [[gus:...]]. from: the document it will stand in, NULL if that is not
 * known. pos and label may be NULL. GE_TOOBIG. */
int app_link_make(char *buf, u16 size, const char *path, const char *pos,
                  const char *label, const char *from);
/* The link in a line of n bytes that `at` is in, or the next one after it.
 * Returns its length with the brackets, 0: there is none. */
u16 app_link_find(const char *line, u16 n, u16 at, u16 *start);
/* Where it leads: the absolute path. from: the document it stands in or NULL.
 * GE_NOTFOUND: there is no such file; path has where it was expected. */
int app_link_path(const AppLink *l, const char *from, char *path, u16 size);
/* Follows it; tells the user what fails. */
int app_link_go(const AppLink *l, const char *from);
/* Opens a document in its module, at a position ("" or NULL: anywhere). */
int app_open_at(const char *path, const char *pos);
/* A module's way to a position. Called after app_open() with the window of the
 * document active; GE_NOTFOUND if there is no such place (the document stays
 * open, the user is told by the caller). Call app_go_set() from the module's
 * init, with the module's name, which is also that of its window class. */
typedef int (*AppGoFn)(const char *pos);
#ifdef GUS_FULL
int app_go_set(const char *module, AppGoFn go);
#else
#define app_go_set(module, go) ((void)(go))
#endif
/* For the command link.copy, which every module handles for what is selected or
 * highlighted in its window: a link to it goes to the clipboard. */
int app_link_copy(const char *path, const char *pos, const char *label);
/* ==== links ==== end */

/* ---- trash (DK-3) ----
 * Moves a file or an empty directory into <data>/trash/ under a unique
 * name and records its origin in <data>/trash/index (one "name<TAB>
 * original path<TAB>time" line each). */
int app_trash(const char *path);

#endif

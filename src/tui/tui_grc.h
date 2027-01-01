/* tui_grc.h -- the compiled resources: between the C files written by
 * tools/grc.py and src/tui/tui_res.c and tui_keys.c, for nobody else.
 *
 * Every src/res/NAME.grc becomes two C files. gr_NAME.c has the strings, then the
 * names of key contexts. gr_NAME_m.c has what is needed when the user chooses
 * something: of each command the name, title, help line and "1" if it takes
 * an argument; then menus; then dialogs. Texts end with a NUL. A function of
 * each file hands out one item. On Unix it returns where the item is. On DOS
 * the data lie in the code segment of the file, which is an overlay section
 * of GUS.EXE: they are in memory only while the function runs, and it copies
 * the item.
 *
 * A MENU is a blob of big-endian u16 followed by its texts. Texts and popups
 * are given by their offset in the blob, 0 is the empty text:
 *   count, then for each popup of the bar: label, offset of the popup
 * and a popup is
 *   count, then for each line three values:
 *     label, command, argument text
 *     label, 0, offset of the nested popup
 *     0, 0, 0                  separator
 *
 * A DIALOG is a blob of the same kind:
 *   title, width << 8 | height (outer size), number of controls,
 *   then for each control six values:
 *     page << 12 | kind << 8 | flags   RC_*, RCF_* of tui_int.h; page 0 is
 *                              shown with every page of the tabs
 *     id                       0 for "-"
 *     x << 8 | y               in the client area
 *     width << 8 | height
 *     max                      of edit and combo, else 0
 *     label
 */
#ifndef TUI_GRC_H
#define TUI_GRC_H

#include "gus.h"

#ifdef GUS_DOS
/* Tables of the resident part. The compiler puts small ones into DGROUP, and
 * would take a table of unknown size for one. */
#define GR_FAR __far
#define GR_CODE __based(__segname("_CODE"))
#define GR_BYTES(to, len, data, from, end) \
    u16 i = (from), n = (u16)((end) - i), k; \
    *(len) = n; \
    if ((to) == NULL) \
        return NULL; \
    for (k = 0; k < n; k++) \
        (to)[k] = data[i++]; \
    return (to)
#define GR_WORDS(to, data, from, end) \
    u16 i = (from), n = (end), k; \
    for (k = 0; i < n; k++) \
        (to)[k] = data[i++]; \
    return (to)
#else
#define GR_FAR
#define GR_CODE
#define GR_BYTES(to, len, data, from, end) \
    (void)(to); \
    *(len) = (u16)((end) - (from)); \
    return data + (from)
#define GR_WORDS(to, data, from, end) \
    (void)(to); \
    return data + (from)
#endif

/* Kinds of items, for GrFile.first[]. */
#define GR_STRING 0
#define GR_CMD 1
#define GR_MENU 2
#define GR_DLG 3
#define GR_CONTEXT 4
#define GR_KINDS 5
#define GR_CMD_PARTS 4          /* items of a command */

typedef struct GrFile {
    /* Item `item` of gr_NAME.c [0] or gr_NAME_m.c [1]; *len gets its length.
     * On DOS it is copied to `to`; with that NULL only the length is told. */
    const u8 *(*get[2])(u16 item, u8 *to, u16 *len);
    u16 first[GR_KINDS];        /* numbers of its first items */
    u16 name;                   /* a sum of its name, "calc" */
} GrFile;

/* One more than gr_nfile: the last one says where the numbers end. */
extern const GrFile GR_FAR gr_files[];
extern const u16 gr_nfile;
/* Command numbers in the order of their names. */
extern const u16 GR_FAR gr_cmd_sorted[];
/* A sum of the name of each command, so that looking for one reads one name:
 * the names of the modules are in overlays on DOS. */
extern const u16 GR_FAR gr_cmd_sum[];
extern const u16 gr_ncmd;       /* of them: some are left out on DOS */

/* A key map: bindings with inheritance resolved, sorted by context and key.
 * gr_map() gives all of it, native u16 values (on DOS copied to `to`):
 *   [contexts + np + 1] range of bindings of a context: [kc] .. [kc + 1].
 *                      Behind the contexts of the resources there is one for
 *                      each key that begins a sequence, with the second keys
 *   [2 * n]            key code (SK_*), then the command; or 0x8000 | j for a
 *                      command with an argument: gr_key_args[2 * j] is the
 *                      command, [2 * j + 1] the argument's place in
 *                      gr_key_text
 *   [n]                the bindings sorted by command, those to be shown in
 *                      menus first
 *   [2 * np]           context and first key of the sequences */
typedef struct GrMap {
    char name[10];
    u16 n;                      /* bindings */
    u16 np;                     /* first keys of sequences */
} GrMap;

/* For each context the one that has the rest of its keys, or 0. */
extern const u8 GR_FAR gr_inside[];
extern const GrMap GR_FAR gr_maps[];
extern const u16 gr_nmap;
extern const u16 GR_FAR gr_key_args[];
extern const u8 GR_FAR gr_key_text[];
const u16 *gr_map(u16 map, u16 *to);

#endif

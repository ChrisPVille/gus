/* dkkeep.c -- taking over the lock of a document (DK-12), and how long its
 * versions are kept (SY-19).
 *
 * Settings: history.hourly and history.daily, the age in days from which only
 * the first version of an hour, or of a day, is kept (0: never thinned), and
 * history.kb, how much a document's journal may have if the document does not
 * say it itself. */
#include "gus.h"
#include "guscore.h"
#include "gusdoc.h"
#include "app_int.h"
#include "desk_int.h"
#include "gusres.h"
#include <string.h>

#define HOUR 3600UL
#define DAY 86400UL
#define DAYS_MAX 3650
#define KB_MAX 9999

/* ================= locks ================= */

int dk_unlock(const char *path)
{
    DocLockInfo who;
    char day[11], hm[6];
    GusDate d;
    int rc = doc_lock_query(path, &who);

    if (rc == GE_NOTFOUND) {
        tui_msgboxf(tui_str(STR_DL_TITLE), TUI_MB_OK, tui_str(STR_DL_FREE),
                    os_path_base(path));
        return GE_OK;
    }
    if (rc != GE_OK) {
        tui_error(tui_str(STR_DL_CANNOT), rc);
        return rc;
    }
    gus_date_from_time(who.time + (u32)os_tz_offset(who.time), &d);
    gus_fmt_date(day, &d);
    gus_fmt_hm(hm, &d);
    if (who.mine) {
        tui_msgboxf(tui_str(STR_DL_TITLE), TUI_MB_OK, tui_str(STR_DL_MINE),
                    os_path_base(path));
        return GE_LOCKED;
    }
    /* On Unix the lock ends with its session: there is a living one. */
    if (!os_names_83() && !who.stale) {
        tui_msgboxf(tui_str(STR_DL_TITLE), TUI_MB_OK, tui_str(STR_DL_ALIVE),
                    os_path_base(path), who.user, who.host, day, hm,
                    (unsigned long)who.pid);
        return GE_LOCKED;
    }
    if (tui_msgboxf(tui_str(STR_DL_TITLE), TUI_MB_YESNO,
                    tui_str((u16)(who.stale ? STR_DL_STALE : STR_DL_ASK)),
                    os_path_base(path), who.user, who.host, day, hm) != IDYES)
        return GE_CANCEL;
    /* It may have changed hands while the question was there. */
    {
        DocLockInfo now;

        rc = doc_lock_query(path, &now);
        if (rc == GE_OK && (now.time != who.time || now.pid != who.pid ||
                            strcmp(now.user, who.user) != 0 ||
                            strcmp(now.host, who.host) != 0))
            rc = GE_LOCKED;
        else if (rc == GE_OK)
            rc = doc_lock_break(path);
        else if (rc == GE_NOTFOUND)
            rc = GE_OK;
    }
    if (rc != GE_OK)
        tui_error(tui_str(STR_DL_CANNOT), rc);
    else
        tui_status_msgf(tui_str(STR_DL_DONE), os_path_base(path));
    return rc;
}

/* ================= versions ================= */

static u32 setting_days(const char *key, i32 usual)
{
    const i32 n = app_setting_num(key, usual);

    return n > 0 && n <= DAYS_MAX ? (u32)n * DAY : 0;
}

int dk_keep_version(u32 now, u32 kept, u32 time)
{
    const u32 hourly = setting_days("history.hourly", 7);
    const u32 daily = setting_days("history.daily", 30);
    const u32 age = now > time ? now - time : 0;
    u32 step = 0, zone;

    if (daily != 0 && age > daily)
        step = DAY;
    else if (hourly != 0 && age > hourly)
        step = HOUR;
    if (step == 0 || kept == 0)
        return 1;
    zone = (u32)os_tz_offset(time);     /* days are those of the user */
    return (kept + zone) / step != (time + zone) / step;
}

u32 dk_keep_bytes(void)
{
    const i32 kb = app_setting_num("history.kb", 64);

    return (u32)(kb >= 0 && kb <= KB_MAX ? kb : 64) * 1024;
}

void dk_keep_apply(void)
{
#ifdef DOC_HISTORY_POLICY       /* gusdoc.h has it: see docs/formats/gj.md */
    doc_history_policy(dk_keep_bytes(), dk_keep_version);
#endif
}

static const struct {
    u16 id;
    const char *key;
    i32 usual, most;
} fields[] = {
    { ID_DK_HOURLY, "history.hourly", 7, DAYS_MAX },
    { ID_DK_DAILY, "history.daily", 30, DAYS_MAX },
    { ID_DK_KB, "history.kb", 64, KB_MAX }
};

static int keep_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    char num[12];
    i32 v;
    u16 i;
    int rc;

    (void)ctx;
    if (msg == TUI_DM_INIT)
        for (i = 0; i < GUS_COUNT(fields); i++)
            tui_dlg_set_num(d, fields[i].id,
                            app_setting_num(fields[i].key, fields[i].usual));
    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    for (i = 0; i < GUS_COUNT(fields); i++)
        if (!tui_dlg_get_num(d, fields[i].id, &v) || v < 0 ||
            v > fields[i].most) {
            tui_msgboxf(tui_str(STR_DK_TITLE), TUI_MB_OK,
                        tui_str(STR_DK_RANGE), (long)fields[i].most);
            tui_dlg_focus(d, fields[i].id);
            return 1;
        }
    for (i = 0; i < GUS_COUNT(fields); i++) {
        (void)tui_dlg_get_num(d, fields[i].id, &v);
        if (v == app_setting_num(fields[i].key, fields[i].usual))
            continue;
        gus_itoa(v, num);
        rc = app_setting_set(fields[i].key, num);
        if (rc != GE_OK) {
            tui_error(tui_str(STR_CANNOT_SAVE), rc);
            break;
        }
    }
    dk_keep_apply();
    return 0;
}

void dk_keep_settings(void)
{
    (void)dk_dialog(DLG_KEEP, keep_proc, NULL, "keep");
}

/* ================= the commands of src/res/deskx.grc ================= */

/* The tagged files, two at most, else the highlighted one. Their number. */
static int targets(const DkPane *p, char path[2][GUS_PATH_MAX])
{
    DkEnt e;
    u16 i;
    int n = 0;

    for (i = 0; i < p->count && p->ntag > 0; i++) {
        dk_pane_get(p, i, &e);
        if (!(e.flags & DKF_TAG) || (e.flags & DKF_DIR))
            continue;
        if (n == 2)
            return 3;
        if (dk_pane_path(p, i, path[n], GUS_PATH_MAX) == GE_OK)
            n++;
    }
    if (n == 0 && p->count > 0 &&
        dk_pane_path(p, p->cur, path[0], GUS_PATH_MAX) == GE_OK)
        n = 1;
    return n;
}

static int on_files(u16 cmd, const DkPane *p, int *changed)
{
    char path[2][GUS_PATH_MAX];
    const int n = targets(p, path);
    OsStat st;

    if (n == 0)
        return GE_NOTFOUND;
#ifdef GUS_FULL
    if (cmd == CMD_FILES_ACTIVITY)
        return dk_activity(path[0]);
#endif
    if (n > 2 || os_stat(path[0], &st) != GE_OK || st.is_dir) {
        tui_msgbox(tui_str(STR_DC_TITLE), tui_str(STR_DX_FILES), TUI_MB_OK);
        return GE_RANGE;
    }
#ifdef GUS_FULL
    if (cmd == CMD_FILES_COMPARE)
        return dk_compare(path[0], n == 2 ? path[1] : NULL);
    if (cmd == CMD_FILES_VERSIONS)
        return dk_compare_version(path[0]);
#endif
    if (changed != NULL)
        *changed = 1;
    return dk_unlock(path[0]);
}

int dk_more_command(u16 cmd, const char *arg, DkPane *p, int *changed)
{
#ifdef GUS_FULL
    char a[GUS_PATH_MAX];
#else
    (void)arg;
#endif

    switch (cmd) {
    case CMD_DESK_QUEUE:
        return dk_queue();
    case CMD_DESK_NOTICES:
        return dk_notices();
    case CMD_DESK_KEEP:
        dk_keep_settings();
        return GE_OK;
#ifdef GUS_FULL
    case CMD_DESK_ACTIVITY:
        return dk_activity(arg);
    case CMD_DESK_INDEX:
        return dk_index();
    case CMD_DESK_COMPARE:
        gus_strlcpy(a, app_setting("home.dir", "."), sizeof a);
        if (tui_file_dialog(tui_str(STR_DC_FIRST), a, sizeof a, NULL,
                            TUI_FD_OPEN) != IDOK)
            return GE_CANCEL;
        return dk_compare(a, NULL);
    case CMD_FILES_COMPARE:
    case CMD_FILES_VERSIONS:
    case CMD_FILES_ACTIVITY:
#endif
    case CMD_FILES_UNLOCK:
        if (p != NULL)
            return on_files(cmd, p, changed);
        break;
    }
    return GE_UNSUPPORTED;
}

u8 dk_more_state(u16 cmd, const DkPane *p)
{
    switch (cmd) {
    case CMD_DESK_QUEUE:
    case CMD_DESK_NOTICES:
    case CMD_DESK_KEEP:
#ifdef GUS_FULL
    case CMD_DESK_ACTIVITY:
    case CMD_DESK_INDEX:
    case CMD_DESK_COMPARE:
#endif
        return TUI_CS_ENABLED;
    case CMD_FILES_COMPARE:
    case CMD_FILES_VERSIONS:
    case CMD_FILES_UNLOCK:
        if (p != NULL)
            return (u8)(p->tree || p->count == 0 ? 0 : TUI_CS_ENABLED);
        break;
    case CMD_FILES_ACTIVITY:
        if (p != NULL)
            return (u8)(p->count == 0 ? 0 : TUI_CS_ENABLED);
        break;
    }
    return TUI_CS_UNKNOWN;
}

/* mtjrnl.c -- checking and repairing journals (AD-3; docs/formats/gj.md). */
#include "mt_int.h"
#include <string.h>

/* The first four bytes of a file. */
static int begins(const char *path, const char *magic)
{
    char b[4];
    OsFile f = os_open(path, OS_RD);
    int r;

    if (f < 0)
        return 0;
    r = os_read(f, b, 4) == 4 && memcmp(b, magic, 4) == 0;
    os_close(f);
    return r;
}

/* The name of a journal, except for its contents: .report.gw.gj, REPORT.GWJ. */
static int named(const char *path)
{
    const char *base = os_path_base(path), *ext = os_path_ext(path);

    if (os_names_83())
        return strlen(ext) == 3 && gus_toupper(ext[2]) == 'J';
    return *base == '.' && strcmp(ext, "gj") == 0;
}

int mt_is_journal(const char *path)
{
    OsStat st;

    return named(path) && os_stat(path, &st) == GE_OK &&
           (st.size == 0 || begins(path, "GUSJ") || !os_names_83());
}

#ifdef GUS_FULL
/* The document of a journal; the reverse of os_path_sidecar. On DOS the last
 * letter of the extension is lost: the file that is there and has this
 * journal. */
int mt_doc_of(char *buf, u16 size, const char *jpath)
{
    static const char *const exts[] = { "gw", "gc", "gs", "grf", "gss" };
    const char *base = os_path_base(jpath);
    u16 i, dir = (u16)(base - jpath), n;
    char j[GUS_PATH_MAX];
    OsStat st;

    if (gus_strlcpy(buf, jpath, size) >= size)
        return GE_TOOBIG;
    n = (u16)strlen(buf);
    if (!os_names_83()) {
        memmove(buf + dir, buf + dir + 1, (u16)(n - dir));
        buf[n - 4] = 0;                         /* the dot and ".gj" */
        return os_stat(buf, &st);
    }
    for (i = 0; i < GUS_COUNT(exts); i++) {
        gus_strlcpy(buf + n - 3, exts[i], (u16)(size - n + 3));
        if (os_stat(buf, &st) == GE_OK && !st.is_dir &&
            os_path_sidecar(j, sizeof j, buf, 'j') == GE_OK &&
            gus_stricmp(j, jpath) == 0)
            return GE_OK;
    }
    return GE_NOTFOUND;
}

/* Cuts the damaged end off. The journal is ours until f is closed. */
static int cut(const char *path, MtJournal *j)
{
    u32 n;
    int r = mt_beside(j->kept, sizeof j->kept, path,
                      os_names_83() ? "XYZ" : "xyz");

    if (r != GE_OK)
        return r;
    r = mt_copy(path, j->kept);
    if (r != GE_OK)
        return r;
    r = doc_journal_check(path, 1, &n);
    if (r == GE_FORMAT)
        r = doc_journal_check(path, 0, &n);     /* what is left now */
    if (r == GE_OK && n == j->entries)
        j->state = MT_J_FIXED;
    return r;
}

int mt_journal(const char *path, int repair, MtJournal *j)
{
    char jpath[GUS_PATH_MAX], doc[GUS_PATH_MAX];
    DocLockInfo who;
    OsStat st;
    OsFile f;
    int r, has_doc;

    memset(j, 0, sizeof *j);
    if (named(path)) {
        gus_strlcpy(jpath, path, sizeof jpath);
        has_doc = mt_doc_of(doc, sizeof doc, jpath) == GE_OK;
    } else {
        r = os_stat(path, &st);
        if (r == GE_OK)
            r = os_path_sidecar(jpath, sizeof jpath, path, 'j');
        if (r != GE_OK)
            return r;
        gus_strlcpy(doc, path, sizeof doc);
        has_doc = 1;
    }
    r = os_stat(jpath, &st);
    if (r == GE_NOTFOUND && has_doc)
        return GE_OK;
    if (r != GE_OK)
        return r;
    if (has_doc && doc_lock_query(doc, &who) == GE_OK && !who.stale) {
        j->state = MT_J_BUSY;
        return GE_OK;
    }
    if (st.size == 0) {                 /* a crash left it: as good as none */
        j->state = MT_J_GOOD;
        return GE_OK;
    }
    r = doc_journal_check(jpath, 0, &j->entries);
    if (r == GE_OK) {
        r = has_doc ? doc_check(doc) : GE_OK;
        j->state = r == GE_LOCKED ? MT_J_BUSY
                 : r == GE_BUSY ? MT_J_WORK : MT_J_GOOD;
        return GE_OK;
    }
    if (r != GE_FORMAT && r != GE_VERSION)
        return r;
    j->state = j->entries > 0 ? MT_J_TAIL : MT_J_HEAD;
    if (j->state != MT_J_TAIL || !repair)
        return GE_OK;
    /* Nobody may open the document meanwhile. DOS has one user. */
    f = os_open(jpath, OS_RDWR);
    if (f < 0)
        return f;
    r = os_lock_try(f, 1);
    if (r == GE_LOCKED) {
        os_close(f);
        j->state = MT_J_BUSY;
        return GE_OK;
    }
    if (os_names_83()) {
        os_close(f);                    /* SHARE would keep us out */
        return cut(jpath, j);
    }
    r = cut(jpath, j);
    os_close(f);
    return r;
}
#endif

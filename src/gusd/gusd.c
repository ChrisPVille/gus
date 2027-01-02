/* gusd.c -- the workgroup server of GUS: its commands (docs/phase3/server.md, 4.8).
 *     gusd init [-d STORE]        makes an empty store
 *     gusd run [-d STORE] [-f]    the server; -f: in the foreground
 *     gusd passwd NAME [-d STORE] a new password for a user
 * It stops at the signal TERM; HUP has it read the users again. */
#include "gusd.h"
#include "guscore.h"
#include "gusmem.h"
#include <string.h>

#define STORE "/var/gus"

static void say(int f, const char *fmt, ...)
{
    static char line[GUS_PATH_MAX + 200];
    va_list ap;

    va_start(ap, fmt);
    (void)gus_vfmt(line, sizeof line, fmt, ap);
    va_end(ap);
    (void)os_write(f, line, (u16)strlen(line));
}

static int usage(void)
{
    say(OS_STDERR, "usage: gusd init [-d STORE]\n"
                   "       gusd run [-d STORE] [-f]\n"
                   "       gusd passwd NAME [-d STORE]\n"
                   "STORE is %s if it is not given.\n", STORE);
    return 2;
}

/* A new password, typed twice. Its length, or an error that was told. */
static int ask(const char *name, char *pass, u16 size)
{
    char more[LK_PASS_MAX + 2], prompt[64];
    int n, k;

    (void)gus_fmt(prompt, sizeof prompt, "Password for %s: ", name);
    n = os_srv_secret(prompt, pass, size);
    if (n == GE_TOOBIG || n > LK_PASS_MAX) {
        say(OS_STDERR, "gusd: a password has at most %d characters\n", LK_PASS_MAX);
        return GE_TOOBIG;
    }
    if (n <= 0) {
        say(OS_STDERR, "gusd: no password was given\n");
        return GE_CANCEL;
    }
    k = os_srv_secret("Once more: ", more, sizeof more);
    if (k != n || memcmp(pass, more, (u16)n) != 0) {
        say(OS_STDERR, "gusd: the two are not the same\n");
        n = GE_CANCEL;
    }
    lk_wipe(more, sizeof more);
    return n;
}

static int init(void)
{
    char pass[LK_PASS_MAX + 2];
    int rc = ask("admin", pass, sizeof pass), n = rc;

    if (rc < 0)
        return 1;
    rc = mem_init(262144UL, 131072UL, 0);
    if (rc == GE_OK)
        rc = gd_store_make(pass, (u16)n);
    lk_wipe(pass, sizeof pass);
    if (rc == GE_OK)
        say(OS_STDOUT, "%s is ready. Documents go into %s/lib.\n", gd.dir, gd.dir);
    else
        say(OS_STDERR, "gusd: %s: %s\n", gd.dir,
            rc == GE_EXISTS ? "there is a store already" : gd_why(rc));
    return rc == GE_OK ? 0 : 1;
}

/* Settings, memory and lock, for the other two. */
static int begin(void)
{
    char why[GUS_PATH_MAX + 100];
    int rc = gd_store_read(why, sizeof why);

    if (rc != GE_OK) {
        say(OS_STDERR, "gusd: %s\n", why);
        return rc;
    }
    rc = mem_init(gd.set.memory * 1024, 262144UL, 0);
    if (rc != GE_OK)
        say(OS_STDERR, "gusd: %s\n", gd_why(rc));
    else
        rc = gd_store_lock();
    if (rc != GE_OK)
        return rc;
    rc = gd_users_read();
    if (rc != GE_OK) {
        say(OS_STDERR, "gusd: %s/users, line %u: %s\n", gd.dir, gd.users.line,
            gd_why(rc));
        gd_store_unlock();
    }
    return rc;
}

static int passwd(const char *name)
{
    char pass[LK_PASS_MAX + 2];
    LkUser u;
    const LkUser *old;
    int rc = begin(), n;

    if (rc == GE_LOCKED)
        /* Its message to the running server is step L16's. */
        say(OS_STDERR, "gusd: a server runs on %s: stop it first\n", gd.dir);
    if (rc != GE_OK)
        return 1;
    old = lk_users_find(&gd.users, name, (u16)strlen(name));
    if (old == NULL) {
        say(OS_STDERR, "gusd: there is no user %s\n", name);
        rc = GE_NOTFOUND;
    } else {
        u = *old;
        n = ask(name, pass, sizeof pass);
        rc = n < 0 ? n : gd_form(name, pass, (u16)n, &u.form);
        lk_wipe(pass, sizeof pass);
        /* It is the one he is to have. */
        u.flags &= (u8)~LK_AUTH_CHANGE;
        if (rc == GE_OK)
            rc = lk_users_put(&gd.users, &u);
        if (rc == GE_OK)
            rc = gd_users_write();
        if (rc != GE_OK && n >= 0)
            say(OS_STDERR, "gusd: the password cannot be stored: %s\n", gd_why(rc));
    }
    gd_store_unlock();
    return rc == GE_OK ? 0 : 1;
}

static int run(int front)
{
    int rc;

    /* Before the lock, which belongs to who takes it. */
    if (!front) {
        rc = os_srv_background();
        if (rc == 1)
            return 0;
        if (rc < 0) {
            say(OS_STDERR, "gusd: no memory\n");
            return 1;
        }
    }
    rc = begin();
    if (rc != GE_OK) {
        if (rc == GE_LOCKED)
            say(OS_STDERR, "gusd: a server runs on %s already\n", gd.dir);
        if (!front) {               /* nobody sees standard error */
            gd_log_open(0);
            gd_log("not started: %s", gd_why(rc));
            gd_log_close();
        }
        return 1;
    }
    rc = gd_serve(front);
    gd_store_unlock();
    return rc == GE_OK ? 0 : 1;
}

int main(int argc, char **argv)
{
    const char *dir = STORE, *word = NULL, *name = NULL;
    int i, front = 0, rc;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-d") == 0 && i + 1 < argc)
            dir = argv[++i];
        else if (strcmp(argv[i], "-f") == 0)
            front = 1;
        else if (argv[i][0] == '-' || name != NULL)
            return usage();
        else if (word == NULL)
            word = argv[i];
        else
            name = argv[i];
    }
    if (word == NULL || (strcmp(word, "passwd") == 0) != (name != NULL) ||
        (front && strcmp(word, "run") != 0))
        return usage();
    (void)os_init(argc, argv);
    os_srv_private();
    gd.lock = -1;
    rc = os_path_abs(gd.dir, sizeof gd.dir, dir);
    if (rc != GE_OK) {
        say(OS_STDERR, "gusd: %s: %s\n", dir, gd_why(rc));
        return 1;
    }
    if (strcmp(word, "init") == 0)
        rc = init();
    else if (strcmp(word, "passwd") == 0)
        rc = passwd(name);
    else if (strcmp(word, "run") == 0)
        rc = run(front);
    else
        rc = usage();
    mem_shutdown();
    os_shutdown();
    return rc;
}

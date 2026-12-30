/* install.c -- INSTALL.EXE: puts GUS for DOS on a hard disk from floppies, or
 * makes floppies that Write runs from (LT-7).
 *
 *   INSTALL                    asks for everything
 *   INSTALL /Y [DIR]           all of it, without questions (C:\GUS)
 *   INSTALL /M:CALC,CAL [DIR]  Desk and Write and these, without questions
 *   INSTALL /F                 a floppy for Write, in the drive it asks for
 *   INSTALL /F:B:              one disk of 1.44 MB with all that Write needs
 *   INSTALL /F:A:,B:           two disks of 720 KB, program and data, if the
 *                              program fits on one (0.2.0-alpha1 does not)
 *           /2:B:              the next disks are in this drive
 *
 * There may be any number of disks. INSTALL.LST on the first one begins with a line
 * "GUSDISKS" and their number. Then a line for each file, in the order in which
 * they are installed:
 *   disk, name there, name in the end, its size in bytes, part, uses
 * A file that goes over several disks has a line for each piece, with "+" in
 * front of the disk from the second piece on. The part is "base" (always), the
 * name of a part, or such names with a plus between: for any of them. Uses are the
 * letters H (hard disk), P and D (program and data disk of Write), W (the one disk
 * of Write). At the end "*PART QUESTION" for the parts, in this order.
 *
 * It uses DOS and the C library only. */
#include <ctype.h>
#include <direct.h>
#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "unlz.h"

#define PARTS 32

typedef struct File {
    int disk;
    char more;                          /* a further piece of the one before */
    char from[13], to[30], part[64], uses[6];
    unsigned long size;
} File;
static File *file;
static int nfile;
static struct {
    char name[10], text[60];
    int want;
} part[PARTS];
static int nparts;

static char here[80];                   /* directory of INSTALL.EXE */
static char source[80];                 /* where the disk in use is */
static int quiet, ndisks;
static const File *piece;               /* that `in` reads */
static Lz lz;
static FILE *in, *out;

static void open_from(const File *p);

/* A drive that is empty or cannot be read is a file that is not there. */
static int __far no_disk(unsigned dev, unsigned err, unsigned __far *header)
{
    (void)dev;
    (void)err;
    (void)header;
    return _HARDERR_FAIL;
}

static int lz_get(void *ctx)
{
    int c;

    (void)ctx;
    while ((c = getc(in)) == EOF && piece + 1 < file + nfile && piece[1].more) {
        fclose(in);
        open_from(++piece);
    }
    return c;
}

static int lz_put(void *ctx, const unsigned char *p, unsigned n)
{
    (void)ctx;
    return fwrite(p, 1, n, out) != n;
}

static void quit(const char *why)
{
    fprintf(stderr, "\nINSTALL: %s.\n", why);
    exit(1);
}

/* A line that is typed, without blanks at its ends; `usual` for an empty one. */
static char *ask(const char *text, const char *usual)
{
    static char line[80];
    char *p, *e;

    printf("%s [%s] ", text, usual);
    fflush(stdout);
    if (fgets(line, sizeof line, stdin) == NULL)
        quit("stopped");
    for (p = line; isspace((unsigned char)*p); p++)
        ;
    for (e = p + strlen(p); e > p && isspace((unsigned char)e[-1]); e--)
        ;
    *e = 0;
    return *p ? p : strcpy(line, usual);
}

static int yes(const char *text)
{
    char c;

    do
        c = (char)toupper((unsigned char)*ask(text, "Y"));
    while (c != 'Y' && c != 'N');
    return c == 'Y';
}

/* ================= the list ================= */

static void read_list(void)
{
    char path[100], line[200], what[8];
    int most = 0;
    FILE *f;
    File *p;

    sprintf(path, "%sINSTALL.LST", here);
    f = fopen(path, "r");
    if (f == NULL)
        quit("INSTALL.LST is missing: start INSTALL from the first disk");
    while (fgets(line, sizeof line, f) != NULL)
        most++;
    file = (File *)calloc(most + 1, sizeof(File));
    if (file == NULL)
        quit("there is not enough memory");
    rewind(f);
    if (fgets(line, sizeof line, f) == NULL || sscanf(line, "GUSDISKS %d", &ndisks) != 1)
        quit("INSTALL.LST is damaged");
    while (fgets(line, sizeof line, f) != NULL) {
        if (line[0] == '*' && nparts < PARTS) {
            if (sscanf(line, "*%9s %59[^\n]", part[nparts].name, part[nparts].text) == 2)
                nparts++;
        } else {
            p = &file[nfile];
            if (sscanf(line, "%7s %12s %29s %lu %63s %5s", what, p->from, p->to, &p->size,
                       p->part, p->uses) != 6)
                continue;
            p->more = what[0] == '+';
            p->disk = atoi(what + p->more);
            nfile++;
        }
    }
    fclose(f);
    if (nfile == 0)
        quit("INSTALL.LST is damaged");
}

/* Whether a file belongs to what was chosen, for this use. */
static int wanted(const File *p, int use)
{
    char name[64], *s;
    int i;

    if (p->more || strchr(p->uses, use) == NULL)
        return 0;
    if (use != 'H' || strcmp(p->part, "base") == 0)
        return 1;
    strcpy(name, p->part);
    for (s = strtok(name, "+"); s != NULL; s = strtok(NULL, "+"))
        for (i = 0; i < nparts; i++)
            if (part[i].want && strcmp(part[i].name, s) == 0)
                return 1;
    return 0;
}

static void choose(char *names)
{
    char *s;
    int i;

    for (s = strtok(names, ","); s != NULL; s = strtok(NULL, ",")) {
        for (i = 0; i < nparts && stricmp(part[i].name, s) != 0; i++)
            ;
        if (i == nparts) {
            fprintf(stderr, "INSTALL: there is no part %s. There are:", s);
            for (i = 0; i < nparts; i++)
                fprintf(stderr, " %s", part[i].name);
            fprintf(stderr, "\n");
            exit(1);
        }
        part[i].want = 1;
    }
}

/* ================= files ================= */

/* Opens a file of a disk, which is asked for if it is not there. The user can
 * have it in another drive than the last one. */
static void open_from(const File *p)
{
    char path[100], text[100], *s;

    for (;;) {
        sprintf(path, "%s%s", source, p->from);
        in = fopen(path, "rb");
        if (in == NULL && strcmp(source, here) != 0) {
            sprintf(path, "%s%s", here, p->from);
            in = fopen(path, "rb");
        }
        if (in != NULL)
            break;
        sprintf(text, "Insert GUS disk %d of %d and press Enter, or type its drive",
                p->disk, ndisks);
        s = ask(text, source);
        if (isalpha((unsigned char)s[0]) && (s[1] == 0 || strcmp(s + 1, ":") == 0))
            sprintf(source, "%c:\\", toupper((unsigned char)s[0]));
    }
    setvbuf(in, NULL, _IOFBF, 8192);
}

static void unpack(const File *p, const char *dir)
{
    char path[120], text[160];
    int r;

    piece = p;
    open_from(p);
    sprintf(path, "%s%s%s", dir, dir[strlen(dir) - 1] == '\\' ? "" : "\\", p->to);
    printf("  %s\n", path);
    out = fopen(path, "wb");
    if (out == NULL) {
        sprintf(text, "cannot write %s", path);
        quit(text);
    }
    r = lz_unpack(&lz);
    fclose(in);
    if (fclose(out) != 0 && r == 0)
        r = 2;
    if (r != 0) {
        remove(path);
        sprintf(text, r == 1 ? "%s on disk %d is damaged; copy it again" :
                "cannot write %s: is the disk full?", r == 1 ? piece->from : path, piece->disk);
        quit(text);
    }
}

/* Bytes free where a path is; what cannot be told is plenty. */
static unsigned long room(const char *dir)
{
    struct diskfree_t d;
    unsigned drive = 0;

    if (dir[0] && dir[1] == ':')
        drive = (unsigned)(toupper((unsigned char)dir[0]) - 'A' + 1);
    if (_dos_getdiskfree(drive, &d) != 0)
        return 0xFFFFFFFFUL;
    return (unsigned long)d.avail_clusters * d.sectors_per_cluster * d.bytes_per_sector;
}

static void check_room(const char *dir, unsigned long need)
{
    unsigned long have = room(dir);

    printf("%lu KB are needed in %s, %lu KB are free.\n", need / 1024 + 1, dir, have / 1024);
    if (have < need)
        quit("there is not enough room");
}

/* All directories of a path. */
static void make_dirs(const char *dir)
{
    char d[100];
    int i;

    strcpy(d, dir);
    for (i = d[0] && d[1] == ':' ? 3 : 1; d[i]; i++)
        if (d[i] == '\\') {
            d[i] = 0;
            mkdir(d);
            d[i] = '\\';
        }
    if (strlen(d) > 3)
        mkdir(d);
}

/* ================= what it does ================= */

static void copy_all(const char *dir, int use)
{
    int i;

    for (i = 0; i < nfile; i++)
        if (wanted(&file[i], use))
            unpack(&file[i], dir);
}

static unsigned long size_of(int use)
{
    unsigned long n = 0;
    int i;

    for (i = 0; i < nfile; i++)
        if (wanted(&file[i], use))
            n += (file[i].size + 1023) / 1024 * 1024;
    return n;
}

static void to_hard_disk(char *dir)
{
    char samples[110];

    if (dir[0] == 0)
        strcpy(dir, quiet ? "C:\\GUS" : ask("Directory for GUS", "C:\\GUS"));
    while (strlen(dir) > 3 && dir[strlen(dir) - 1] == '\\')
        dir[strlen(dir) - 1] = 0;
    if (strlen(dir) > 60)
        quit("the name of the directory is too long");
    check_room(dir, size_of('H'));
    make_dirs(dir);
    sprintf(samples, "%s\\SAMPLES", dir);
    mkdir(samples);
    strcat(samples, "\\NOTES");
    mkdir(samples);
    sprintf(samples, "%s\\TMPL", dir);
    mkdir(samples);
    copy_all(dir, 'H');
    printf("\nGUS is installed. To start it:\n  %.2s\n  CD %s\n  GUS\n", dir,
           dir[1] == ':' ? dir + 2 : dir);
    printf("Start INSTALL again to add parts. To remove GUS delete the directory.\n");
}

#define SMALL_DISK 730112UL     /* room on a floppy of 720 KB */

/* `drives` is "", or one drive for all, or two for program and data. */
static void to_floppies(char *drives)
{
    char first[8], other[8] = "", usual[4], *s;
    const int two = size_of('P') <= SMALL_DISK;

    if (drives[0] == 0) {
        if (two)
            printf("This makes floppies that Write runs from: one disk of 1.44 MB with all it needs,\n"
                   "or two of 720 KB for a PC with two drives, program and data. They must be\n"
                   "empty and formatted, and in another drive than the GUS disks. With one drive\n");
        else
            printf("This makes a floppy of 1.44 MB that Write runs from. The program is too large\n"
                   "for disks of 720 KB. The disk must be empty and formatted, and in another\n"
                   "drive than the GUS disks. With one drive\n");
        printf("copy the GUS disks into a directory of a hard disk first and start\n"
               "INSTALL there.\n\n");
        /* The other drive, if INSTALL runs from a floppy. */
        strcpy(usual, toupper((unsigned char)here[0]) == 'A' ? "B:" : "A:");
        first[0] = 0;
        strncat(first, ask("Drive to make the disk in", usual), 2);
        ask("Insert the empty disk there and press Enter", "Enter");
        if (two && room(first) < size_of('W')) {
            printf("This will be the program disk.\n");
            strcpy(other, first);
        }
    } else {
        s = strchr(drives, ',');
        if (s != NULL)
            *s++ = 0;
        if (strlen(drives) > 7 || (s != NULL && strlen(s) > 7))
            quit("say /F:B: or /F:A:,B: with the drives");
        strcpy(first, drives);
        if (s != NULL)
            strcpy(other, s);
    }
    if (other[0] == 0) {
        check_room(first, size_of('W'));
        copy_all(first, 'W');
        printf("\nReady. With this disk in A:\n  A:\n  WRITE\n");
        return;
    }
    check_room(first, size_of('P'));
    copy_all(first, 'P');
    if (drives[0] == 0)
        ask("Insert the empty disk for the data there and press Enter", "Enter");
    check_room(other, size_of('D'));
    copy_all(other, 'D');
    printf("\nReady. With the program disk in A: and the data disk in B:\n"
           "  A:\n  WRITE\n");
}

int main(int argc, char **argv)
{
    char dir[100] = "", drives[20] = "", names[100] = "", *a;
    int i, floppies = 0, all = 0;

    strncpy(here, argv[0], sizeof here - 14);
    for (i = (int)strlen(here); i > 0 && here[i - 1] != '\\' && here[i - 1] != ':'; i--)
        ;
    here[i] = 0;
    strcpy(source, here);
    _harderr(no_disk);
    for (i = 1; i < argc; i++) {
        a = argv[i];
        if (*a != '/' && *a != '-') {
            strncpy(dir, a, sizeof dir - 1);
        } else if (toupper((unsigned char)a[1]) == 'Y') {
            quiet = all = 1;
        } else if (toupper((unsigned char)a[1]) == 'M' && a[2] == ':') {
            strncpy(names, a + 3, sizeof names - 1);
            quiet = 1;
        } else if (toupper((unsigned char)a[1]) == 'F') {
            floppies = 1;
            if (a[2] == ':') {
                strncpy(drives, a + 3, sizeof drives - 1);
                quiet = 1;
            }
        } else if (a[1] == '2' && a[2] == ':') {
            sprintf(source, "%c:\\", toupper((unsigned char)a[3]));
        } else {
            printf("INSTALL                     asks for everything\n"
                   "INSTALL /Y [DIR]            installs all of GUS, in C:\\GUS\n"
                   "INSTALL /M:CALC,CAL [DIR]   Desk and Write with these parts\n"
                   "INSTALL /F                  makes a floppy that Write runs from\n"
                   "INSTALL /F:B:               the same: one of 1.44 MB, in this drive\n"
                   "INSTALL /F:A:,B:            two of 720 KB, if the program fits on one\n"
                   "        /2:B:               the next GUS disks are in this drive\n");
            return a[1] != '?';
        }
    }
    printf("GUS for DOS\n\n");
    lz.get = lz_get;
    lz.put = lz_put;
    read_list();
    choose(names);
    if (!floppies && !quiet)
        floppies = !yes("Install on a hard disk? (N: make floppies for Write)");
    if (floppies) {
        to_floppies(drives);
        return 0;
    }
    if (all || (!quiet && yes("Install all parts?")))
        for (i = 0; i < nparts; i++)
            part[i].want = 1;
    else if (!quiet)
        for (i = 0; i < nparts; i++)
            part[i].want = yes(part[i].text);
    to_hard_disk(dir);
    return 0;
}

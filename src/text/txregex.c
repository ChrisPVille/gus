/* txregex.c -- regular expressions: a compiler to byte code and a matcher
 * that backtracks with a stack of its own.
 *
 * The code is a sequence of instructions. Those that take a character:
 *   CHAR c           this one
 *   ANY              every one
 *   SET n (lo hi)*n  one in the ranges       NSET: one in none of them
 * and the others:
 *   BOL, EOL         at the start, at the end of a paragraph
 *   STAR, PLUS, OPT  repeat the character instruction that follows
 *   SPLIT d          go on; if that fails, d bytes after this instruction
 *   JUMP d           go to d bytes after this instruction
 *   BACK d           go to d bytes before this instruction
 *   MARK k           remember the position in register k
 *   MOVED k d        like JUMP d if the position is still that of MARK k
 *   END              matched
 * No character instruction takes a paragraph mark. */
#include "tx_re.h"
#include "guscore.h"
#include "guschar.h"
#include <string.h>

#ifdef __GNUC__             /* see txbuild.c */
#pragma GCC optimize ("no-ivopts", "no-tree-slsr", "no-tree-forwprop")
#endif

#define I_END 0
#define I_CHAR 1
#define I_ANY 2
#define I_SET 3
#define I_NSET 4
#define I_BOL 5
#define I_EOL 6
#define I_STAR 7
#define I_PLUS 8
#define I_OPT 9
#define I_SPLIT 10
#define I_JUMP 11
#define I_BACK 12
#define I_MARK 13
#define I_MOVED 14

#define NEST_MAX 8          /* parentheses inside each other */
#define REGS 8              /* repeated groups that can be empty */
#define STACK 200           /* places to come back to */
#define STEPS 8000U         /* work spent on one match */

/* ================= the compiler ================= */

/* What a piece of a pattern is. */
#define A_CHAR 0            /* takes exactly one character */
#define A_GROUP 1
#define A_EMPTY 2           /* a group that can match nothing */
#define A_ANCHOR 3

static struct {
    u8 *code;
    u16 cap, n;
    const u8 *s;            /* rest of the pattern */
    int nocase;
    int rc;
    u8 regs;
} co;

static void fail(int rc)
{
    if (co.rc == GE_OK)
        co.rc = rc;
}

static void emit(u8 v)
{
    if (co.n >= co.cap)
        fail(GE_TOOBIG);
    else
        co.code[co.n++] = v;
}

/* Makes room for an instruction of n bytes before the code at `where`.
 * Distances are relative, so the code that moves stays right. */
static void insert(u16 where, u8 a, u16 b, u16 n)
{
    if (co.n + n > co.cap) {
        fail(GE_TOOBIG);
        return;
    }
    memmove(co.code + where + n, co.code + where, (u16)(co.n - where));
    co.n = (u16)(co.n + n);
    co.code[where] = a;
    if (n > 1)
        co.code[where + 1] = (u8)b;
}

/* Adds the ranges of \d, \w or \s to a set; returns how many, 0 if c is
 * none of these. */
static u8 class_ranges(u8 c)
{
    static const char digit[] = "09", space[] = "  \t\r";
    static const char word[] = "azAZ09__\x80\xFF";
    const char *r;
    u8 n = 0;

    if (c == 'd')
        r = digit;
    else if (c == 'w')
        r = word;
    else if (c == 's')
        r = space;
    else
        return 0;
    for (; *r != '\0'; r++, n++)
        emit((u8)*r);
    return (u8)(n / 2);
}

/* A character of a set: *c. Returns the number of ranges if it was a class
 * instead, which has then been added. */
static u8 set_char(u8 *c)
{
    u8 n;

    *c = *co.s++;
    if (*c != '\\')
        return 0;
    if (*co.s == '\0') {
        fail(GE_FORMAT);
        return 0;
    }
    *c = *co.s++;
    n = class_ranges(*c);
    return n;
}

/* [set], after the bracket. */
static void compile_set(void)
{
    u16 head = co.n;
    u8 lo, hi, k, n = 0;
    int begin = 1;

    emit(I_SET);
    emit(0);
    if (*co.s == '^') {
        co.s++;
        if (co.rc == GE_OK)
            co.code[head] = I_NSET;
    }
    while (co.rc == GE_OK && (begin || *co.s != ']')) {
        begin = 0;
        if (*co.s == '\0') {
            fail(GE_FORMAT);
            return;
        }
        k = set_char(&lo);
        if (k > 0) {
            n = (u8)(n + k);
            continue;
        }
        hi = lo;
        if (co.s[0] == '-' && co.s[1] != ']' && co.s[1] != '\0') {
            co.s++;
            if (set_char(&hi) > 0 || hi < lo)
                fail(GE_FORMAT);
        }
        emit(lo);
        emit(hi);
        n++;
    }
    if (co.rc == GE_OK) {
        co.code[head + 1] = n;
        co.s++;
    }
}

static int compile_choice(int depth);

/* One atom; returns its A_ kind. */
static int compile_atom(int depth)
{
    u8 c = *co.s++, n;
    u16 head = co.n;
    int kind;
    u32 u;

    switch (c) {
    case '{':                   /* the tag {u+0141} is one character */
        kind = ch_tag(co.s - 1, (u16)strlen((const char *)co.s - 1), &u);
        if (kind == 0)
            break;
        for (co.s--; kind > 0; kind--) {
            emit(I_CHAR);
            emit(*co.s++);
        }
        return A_GROUP;
    case '(':
        if (depth == NEST_MAX) {
            fail(GE_TOOBIG);
            return A_GROUP;
        }
        kind = compile_choice(depth + 1);
        if (*co.s == ')')
            co.s++;
        else
            fail(GE_FORMAT);
        return kind;
    case '[':
        compile_set();
        return A_CHAR;
    case '.':
        emit(I_ANY);
        return A_CHAR;
    case '^':
        emit(I_BOL);
        return A_ANCHOR;
    case '$':
        emit(I_EOL);
        return A_ANCHOR;
    case '*':
    case '+':
    case '?':
        fail(GE_FORMAT);
        return A_CHAR;
    case '\\':
        c = *co.s;
        if (c == '\0') {
            fail(GE_FORMAT);
            return A_CHAR;
        }
        co.s++;
        if (c == 'd' || c == 'w' || c == 's') {
            emit(I_SET);
            emit(0);
            n = class_ranges(c);
            if (co.rc == GE_OK)
                co.code[head + 1] = n;
            return A_CHAR;
        }
        break;
    }
    emit(I_CHAR);
    emit((u8)(co.nocase ? gus_tolower(c) : c));
    return A_CHAR;
}

/* Turns the group at `head` into a repeated one. */
static void repeat_group(u16 head, u8 op, int can_be_empty)
{
    u8 reg = 0;
    u16 size, tail;

    if (can_be_empty && op != '?') {
        if (co.regs == REGS) {
            fail(GE_TOOBIG);
            return;
        }
        /* Going round without moving on would never end. */
        reg = co.regs++;
        insert(head, I_MARK, reg, 2);
        emit(I_MOVED);
        emit(reg);
        emit((u8)(op == '+' ? 4 : 2));
    }
    size = (u16)(co.n - head);
    tail = (u16)(op == '?' ? 0 : 2);
    if (op == '+') {
        emit(I_SPLIT);
        emit(2);
        emit(I_BACK);
        emit((u8)(size + 2));
    } else {
        insert(head, I_SPLIT, (u16)(size + tail), 2);
        if (op == '*') {
            emit(I_BACK);
            emit((u8)(size + 2));
        }
    }
}

/* A sequence of repeated atoms. Returns nonzero if it can match nothing. */
static int compile_sequence(int depth)
{
    int kind, empty = 1;
    u16 head;
    u8 op;

    while (co.rc == GE_OK && *co.s != '\0' && *co.s != '|' && *co.s != ')') {
        head = co.n;
        kind = compile_atom(depth);
        op = *co.s;
        if (op != '*' && op != '+' && op != '?') {
            if (kind == A_CHAR || kind == A_GROUP)
                empty = 0;
            continue;
        }
        co.s++;
        if (kind == A_ANCHOR || *co.s == '*' || *co.s == '+' ||
            *co.s == '?') {
            fail(GE_FORMAT);
            break;
        }
        if (kind == A_CHAR)
            insert(head, (u8)(op == '*' ? I_STAR : op == '+' ? I_PLUS :
                              I_OPT), 0, 1);
        else
            repeat_group(head, op, kind == A_EMPTY);
        if (op == '+' && kind != A_EMPTY)
            empty = 0;
    }
    return empty;
}

/* Alternatives. The recursion through atoms ends at NEST_MAX. */
static int compile_choice(int depth)
{
    u16 head = co.n, size;
    int empty = compile_sequence(depth);

    if (co.rc == GE_OK && *co.s == '|') {
        co.s++;
        /* SPLIT over the first and its JUMP over the others. */
        size = (u16)(co.n - head);
        insert(head, I_SPLIT, (u16)(size + 2), 2);
        emit(I_JUMP);
        emit(0);
        head = co.n;
        if (compile_choice(depth) == A_EMPTY)
            empty = 1;
        if (co.rc == GE_OK)
            co.code[head - 1] = (u8)(co.n - head);
    }
    return empty ? A_EMPTY : A_GROUP;
}

int tx_re_compile(u8 *code, u16 cap, const char *pattern, int nocase)
{
    memset(&co, 0, sizeof co);
    co.code = code;
    co.cap = cap;
    co.s = (const u8 *)pattern;
    co.nocase = nocase;
    (void)compile_choice(0);
    if (co.rc == GE_OK && *co.s != '\0')
        fail(GE_FORMAT);            /* a closing one without an opening */
    emit(I_END);
    return co.rc;
}

/* ================= the matcher ================= */

/* Length of the character instruction at p. */
static u16 char_size(const u8 *p)
{
    if (*p == I_CHAR)
        return 2;
    return (u16)(*p == I_ANY ? 1 : 2 + 2 * p[1]);
}

static int in_ranges(const u8 *p, u8 c)
{
    u8 n;

    for (n = p[1], p += 2; n > 0; n--, p += 2)
        if (c >= p[0] && c <= p[1])
            return 1;
    return 0;
}

/* Nonzero if the character instruction at p takes c. */
static int takes(const u8 *p, u8 c, int nocase)
{
    int in;

    if (c == '\n')
        return 0;
    switch (*p) {
    case I_ANY:
        return 1;
    case I_CHAR:
        return c == p[1] || (nocase && (u8)gus_tolower(c) == p[1]);
    }
    in = in_ranges(p, c);
    if (!in && nocase)
        in = in_ranges(p, (u8)gus_tolower(c)) ||
             in_ranges(p, (u8)gus_toupper(c));
    return *p == I_SET ? in : !in;
}

#define F_ALT 0             /* go on at pc, pos */
#define F_MANY 1            /* the same, or at one position less down to low */
#define F_REG 2             /* register pc had the value pos */

typedef struct Frame {
    u32 pos, low;
    u8 kind, pc;
} Frame;

/* What `work` holds. */
typedef struct Work {
    u32 reg[REGS];
    Frame stack[STACK];
} Work;
/* An array of -1 elements if it does not fit. */
typedef u8 work_fits[sizeof(Work) <= TX_RE_WORK ? 1 : -1];

int tx_re_match(const u8 *code, u16 flags, u32 pos, u32 limit, u32 *len,
                u16 *steps, u32 *work)
{
    u32 *const reg = ((Work *)(void *)work)->reg;
    Frame *const stack = ((Work *)(void *)work)->stack;
    const u32 start = pos;
    const int nocase = flags & TXF_NOCASE;
    const u8 *p = code, *q;
    Frame *f = stack;           /* one past the top */
    u32 low, most;
    u16 left = STEPS;
    u8 c;
    int ok, found = 0;

    while (left > 0) {
        left--;
        ok = 1;
        switch (*p) {
        case I_END:
            /* A whole word is not empty and does not go on. */
            if ((flags & TXF_WORD) && (pos == start || tx_win_word(pos))) {
                ok = 0;
                break;
            }
            found = 1;
            goto done;
        case I_CHAR:
            c = TX_WIN_AT(pos);
            ok = pos < limit && c != '\n' &&
                 (c == p[1] || (nocase && (u8)gus_tolower(c) == p[1]));
            pos++;
            p += 2;
            break;
        case I_BOL:
            ok = pos == 0 || TX_WIN_AT(pos - 1) == '\n';
            p++;
            break;
        case I_EOL:
            ok = TX_WIN_AT(pos) == '\n';
            p++;
            break;
        case I_STAR:
        case I_PLUS:
        case I_OPT:
            low = *p == I_PLUS ? pos + 1 : pos;
            most = *p == I_OPT ? GUS_MIN(limit, pos + 1) : limit;
            q = p + 1;
            if (*q == I_ANY) {
                most = tx_win_line(pos, most);
                if ((most - pos) / 8 >= left)
                    goto done;
                left = (u16)(left - (most - pos) / 8);
                pos = most;
            }
            for (; pos < most && takes(q, TX_WIN_AT(pos), nocase); pos++)
                if (--left == 0)
                    goto done;
            p = q + char_size(q);
            ok = pos >= low;
            if (ok && pos > low) {
                if (f == stack + STACK)
                    goto done;
                f->kind = F_MANY;
                f->pc = (u8)(p - code);
                f->pos = pos - 1;
                f->low = low;
                f++;
            }
            break;
        case I_SPLIT:
            if (f == stack + STACK)
                goto done;
            f->kind = F_ALT;
            f->pc = (u8)(p + 2 + p[1] - code);
            f->pos = pos;
            f++;
            p += 2;
            break;
        case I_JUMP:
            p += 2 + p[1];
            break;
        case I_BACK:
            p -= p[1];
            break;
        case I_MARK:
            if (f == stack + STACK)
                goto done;
            f->kind = F_REG;
            f->pc = p[1];
            f->pos = reg[p[1]];
            f++;
            reg[p[1]] = pos;
            p += 2;
            break;
        case I_MOVED:
            p += 3 + (reg[p[1]] == pos ? p[2] : 0);
            break;
        default:
            ok = pos < limit && takes(p, TX_WIN_AT(pos), nocase);
            pos++;
            p += char_size(p);
            break;
        }
        if (ok)
            continue;
        /* Back to the last place with something left to try. */
        for (;;) {
            if (f == stack)
                goto done;
            f--;
            if (f->kind != F_REG)
                break;
            reg[f->pc] = f->pos;
        }
        p = code + f->pc;
        pos = f->pos;
        if (f->kind == F_MANY && f->pos > f->low) {
            f->pos--;
            f++;
        }
    }
done:
    *len = pos - start;
    *steps = (u16)(STEPS - left);
    return found;
}

int tx_re_first(const u8 *code, u16 flags, u8 *set)
{
    u8 seen[256];
    u8 todo[256];               /* every place is put here once at most */
    const u8 *p;
    u16 n = 0, c;
    const int nocase = flags & TXF_NOCASE;

#define VISIT(q) \
    do { u8 to_ = (u8)((q) - code); \
        if (!seen[to_]) { seen[to_] = 1; todo[n++] = to_; } } while (0)

    memset(seen, 0, sizeof seen);
    memset(set, 0, 256);
    VISIT(code);
    while (n > 0) {
        p = code + todo[--n];
        switch (*p) {
        case I_END:
        case I_EOL:
            return 0;
        case I_BOL:
            VISIT(p + 1);
            continue;
        case I_STAR:
        case I_OPT:
            VISIT(p + 1 + char_size(p + 1));
            p++;
            break;
        case I_PLUS:
            p++;
            break;
        case I_SPLIT:
            VISIT(p + 2 + p[1]);
            VISIT(p + 2);
            continue;
        case I_JUMP:
            VISIT(p + 2 + p[1]);
            continue;
        case I_BACK:
            VISIT(p - p[1]);
            continue;
        case I_MARK:
            VISIT(p + 2);
            continue;
        case I_MOVED:
            VISIT(p + 3);
            VISIT(p + 3 + p[2]);
            continue;
        }
        for (c = 0; c < 256; c++)
            if (!set[c] && takes(p, (u8)c, nocase))
                set[c] = 1;
    }
    return 1;
}

/* ================= bytes in memory ================= */

int tx_regex_init(TxRegex *r, const char *pattern, u16 flags)
{
    int rc = tx_re_compile(r->code, sizeof r->code, pattern,
                           (flags & TXF_NOCASE) != 0);

    r->flags = (u8)(flags | TXF_REGEX);
    if (rc == GE_OK)
        r->any = (u8)!tx_re_first(r->code, r->flags, r->first);
    return rc;
}

const u8 *tx_regex_find(TxRegex *r, u8 *p, u16 n, u16 *len)
{
    const u8 *hit = NULL, *q = p;
    u8 *const end = p + n;
    const u8 kept = *end;
    u16 steps;
    u32 got;

    *end = '\n';
    tx_win.t = NULL;
    tx_win.base = 0;
    tx_win.p = p;
    tx_win.n = (u16)(n + 1);
    for (; q < end; q++) {
        if (!r->any) {
            while (q < end && r->first[*q] == 0)
                q++;
            if (q == end)
                break;
        }
        if ((r->flags & TXF_WORD) && q > p && tx_win_word((u32)(q - p) - 1))
            continue;
        if (tx_re_match(r->code, r->flags, (u32)(q - p), n, &got, &steps,
                        r->work) &&
            got > 0) {
            *len = (u16)got;
            hit = q;
            break;
        }
    }
    tx_win.n = 0;               /* the buffer is not the window's */
    *end = kept;
    return hit;
}

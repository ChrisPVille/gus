/* ovltest.h -- three overlay sections too large to be in memory together. */
#ifndef OVLTEST_H
#define OVLTEST_H

typedef int (*Fn)(int);
typedef struct Class {
    const char *name;
    Fn first, second;
} Class;

/* ovlb.c and ovlc.c: the same names for their static functions. */
extern const Class class_b, class_c;
const Class *local_b(void);
const Class *local_c(void);
Fn pointer_b(void);
Fn pointer_c(void);
int call_b(Fn f, int x);        /* 3 * f(x) */
int call_c(Fn f, int x);        /* 2 * f(x) */
void set_b(void);               /* keep(one static function, another) */
void set_c(void);
int hot_b(int x);               /* resident; calls a function that is not */

/* ovld.c */
int call_d(Fn f, int x);        /* f(x) 5 times, added */
int deep_d(Fn f, int x, int n); /* f(x) + n, from n calls deep */

/* ovlmain.c */
void keep(Fn f, Fn g);

/* About 20 KB of code: two sections do not fit into the area together. */
#define TEN(x) x x x x x x x x x x
#define FILL(name) \
    int name(int i) \
    { \
        static volatile int v; \
        TEN(TEN(TEN(v += i; v += i; v += i; v += i; v += i;))) \
        return v; \
    }

#endif

/* ovlmany.h -- 3,200 functions in four overlay sections, each with a vector:
 * more than wlink accepts as it is delivered (tools/wlinkfix.py). A function
 * adds its number, 1000 to 4799, to its argument. */
#ifndef OVLMANY_H
#define OVLMANY_H

/* M(n) for the 100 numbers that begin with the two digits n. */
#define TENS(n, M) M(n##0) M(n##1) M(n##2) M(n##3) M(n##4) \
    M(n##5) M(n##6) M(n##7) M(n##8) M(n##9)
#define HUNDRED(n, M) TENS(n##0, M) TENS(n##1, M) TENS(n##2, M) \
    TENS(n##3, M) TENS(n##4, M) TENS(n##5, M) TENS(n##6, M) TENS(n##7, M) \
    TENS(n##8, M) TENS(n##9, M)
/* The 800 of a section. */
#define SECTION(n, M) HUNDRED(n##0, M) HUNDRED(n##1, M) HUNDRED(n##2, M) \
    HUNDRED(n##3, M) HUNDRED(n##4, M) HUNDRED(n##5, M) HUNDRED(n##6, M) \
    HUNDRED(n##7, M)

#endif

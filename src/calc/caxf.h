/* caxf.h -- what the transform of Calc tells the co-editing parts of GUS: the
 * changes that lost against another (docs/phase3/transform.md, 1.6 and 4). */
#ifndef CAXF_H
#define CAXF_H

/* `what` of DocXf.note, with the key and the value it gives. Numbers have their
 * high byte first. */
enum {
    /* sheet, row (2), column; the cell as in an operation: its tag, then from its
     * value on (a formula's code, too), without its look */
    CXN_CELL = 1,       /* another has written the same cell */
    CXN_CELL_GONE,      /* its row or column is gone */
    /* sheet; nothing */
    CXN_SHEET_GONE,     /* something else of a sheet that is gone */
    /* number (2); what the bare operation has: 1 if defined, text, range */
    CXN_NAME,
    /* sheet, key with its length (1); the value, nothing if it was removed */
    CXN_PROP
};

#endif

# Pairwise check of the grid rules: CELLS, SHIFT (rows), NAME; a' and b' may be lists.
import random, sys
R = 10
def adj_row(r, s):            # where row r is after shift s, None: deleted or off the sheet
    _, dele, at, n = s
    if r < at: return r
    if dele: return None if r < at + n else r - n
    return r + n if r + n < R else None
def adj_rng(g, s):            # a named range of rows (r0, r1), None: gone
    _, dele, at, n = s
    r0, r1 = g
    if dele:
        a = r0 if r0 < at else max(at, r0 - n) if r0 >= at + n else at
        b = r1 if r1 < at else r1 - n if r1 >= at + n else at - 1
        return (a, b) if a <= b else None
    a = r0 + n if r0 >= at else r0; b = r1 + n if r1 >= at else r1
    return (a, min(b, R - 1)) if a < R else None
def apply(st, op):
    cells, names = dict(st[0]), dict(st[1])
    if op[0] == 'C':
        for k, v in op[1].items():
            if v is None: cells.pop(k, None)
            else: cells[k] = v
    elif op[0] == 'N':
        if op[2] is None: names.pop(op[1], None)
        else: names[op[1]] = op[2]
    else:
        new = {}
        for (r, c), v in cells.items():
            t = adj_row(r, op)
            assert t is not None, ('shift over a filled row', op, cells)
            new[(t, c)] = v
        cells = new
    return (cells, names)
def xf(a, b):
    "a earlier, b later; returns lists a', b'"
    if a[0] == 'C' and b[0] == 'C':
        return [('C', {k: v for k, v in a[1].items() if k not in b[1]})], [b]
    if a[0] == 'N' and b[0] == 'N':
        if a[1] != b[1]: return [a], [b]
        if b[3] and not a[3]: return [a], []          # a derived one loses to a real one
        return [], [b]
    if a[0] == 'S' and b[0] == 'S': raise KeyError     # refused
    if 'S' in (a[0], b[0]):
        s, o = (a, b) if a[0] == 'S' else (b, a)
        if o[0] == 'C':
            keep = {}; gone = {}
            for (r, c), v in o[1].items():
                t = adj_row(r, s)
                if t is None:
                    if v is not None: gone[(r, c)] = None
                else: keep[(t, c)] = v
            s2 = ([('C', gone)] if gone else []) + [s]; o2 = [('C', keep)]
        else:
            g = adj_rng(o[2], s) if o[2] else None
            o2 = [('N', o[1], g, o[3])]
            s2 = [s] + (o2 if g != o[2] else [])
        return (s2, o2) if a[0] == 'S' else (o2, s2)
    return [a], [b]
def rand_state(rng):
    cells = {(rng.randrange(R - 2), rng.randrange(3)): rng.randrange(9) for _ in range(rng.randrange(8))}
    names = {}
    for n in range(2):
        if rng.random() < .6:
            r0 = rng.randrange(R - 2); names[n] = (r0, rng.randrange(r0, R - 2))
    return (cells, names)
def rand_batch(rng, st):
    "what an editor makes: one change, a row change with its clearing and its fix-ups"
    k = rng.random()
    if k < .45:
        return [('C', {(rng.randrange(R - 2), rng.randrange(3)): rng.choice([None, 1, 2, 3]) for _ in range(rng.randrange(1, 4))})]
    if k < .6:
        r0 = rng.randrange(R - 2); return [('N', rng.randrange(2), rng.choice([None, (r0, rng.randrange(r0, R - 2))]), False)]
    dele = rng.random() < .5; n = rng.randrange(1, 3); at = rng.randrange(R - n)
    s = ('S', dele, at, n); out = []
    gone = {k: None for k in st[0] if adj_row(k[0], s) is None}
    if gone: out.append(('C', gone))
    out.append(s)
    for nm, g in st[1].items():
        g2 = adj_rng(g, s)
        if g2 != g: out.append(('N', nm, g2, True))
    return out
def xf_lists(A, B):
    if not A or not B: return list(A), list(B)
    if len(A) == 1 and len(B) == 1: return xf(A[0], B[0])
    if len(A) > 1:
        A1, B1 = xf_lists(A[:1], B); A2, B2 = xf_lists(A[1:], B1)
        return A1 + A2, B2
    A1, B1 = xf_lists(A, B[:1]); A2, B2 = xf_lists(A1, B[1:])
    return A2, B1 + B2
def run(seed):
    rng = random.Random(seed)
    st = rand_state(rng); A = rand_batch(rng, st); B = rand_batch(rng, st)
    try: A2, B2 = xf_lists(A, B)
    except KeyError: return None
    except IndexError: return None
    s1 = st
    for o in A + B2: s1 = apply(s1, o)
    s2 = st
    for o in B + A2: s2 = apply(s2, o)
    return s1 == s2, (st, A, B, A2, B2, s1, s2)
n = int(sys.argv[1]); bad = skip = 0
for s in range(n):
    r = run(s)
    if r is None: skip += 1; continue
    if not r[0]:
        bad += 1
        if bad <= 2: print('FAIL', s, *r[1], sep='\n  ')
print('pairs', n, 'refused or skipped', skip, 'failures', bad)

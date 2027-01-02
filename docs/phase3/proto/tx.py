# Throwaway model of the text transform for docs/phase3/transform.md.
import random, sys
EXPLICIT = True   # deletes carry explicit anchor sets
INCL = True       # touching is inclusive of both ends

def norm(cs):
    out = []
    for c in cs:
        if c[0] != 'i' and c[1] == 0: continue
        if out and out[-1][0] == c[0] and c[0] in 'rd': out[-1] = (c[0], out[-1][1] + c[1])
        elif out and c[0] == 'a' and out[-1][0] == 'a' and out[-1][2:] == c[2:]: out[-1] = ('a', out[-1][1] + c[1]) + c[2:]
        else: out.append(c)
    while out and out[-1][0] == 'r': out.pop()
    return out

def map_range(t, fr, to):
    pos = 0
    for c in t:
        if c[0] == 'i':
            n = len(c[1])
            if to > pos: to += n
            if fr >= pos: fr = min(fr + n, to)
            pos += n
        elif c[0] == 'd':
            n = c[1]
            mv = lambda x: x if x <= pos else (x - n if x - pos >= n else pos)
            fr, to = mv(fr), mv(to)
        else: pos += c[1]
    return fr, to

def apply(doc, op):
    text, anch = doc
    out = []; pos = 0
    for c in op['t']:
        if c[0] == 'r': out += text[pos:pos + c[1]]; pos += c[1]
        elif c[0] == 'i': out += [(ch, c[2]) for ch in c[1]]
        elif c[0] == 'd': pos += c[1]
        else:
            out += [(ch, (at & ~c[2]) | (c[3] & c[2])) for ch, at in text[pos:pos + c[1]]]; pos += c[1]
    assert pos <= len(text) - 1 or (pos == len(text) and op['t'] and op['t'][-1][0] != 'd'), (pos, len(text), op)
    out += text[pos:]
    assert out and out[-1][0] == '$', op
    na = {}
    for k, (f, t) in anch.items():
        f, t = map_range(op['t'], f, t)
        assert 0 <= f <= t <= len(out) - 1, (f, t, len(out))
        na[k] = (f, t)
    for k, f, t in op['k']:
        assert 0 <= f <= t <= len(out) - 1
        na[k] = (f, t)
    return (out, na)

def complete(doc, t):
    "bare wire form: add the ranges that deletions touch"
    text, anch = doc
    ks = []
    if EXPLICIT:
        pos = 0; rngs = []
        for c in t:
            if c[0] == 'd': rngs.append((pos, pos + c[1]))
            if c[0] != 'i': pos += c[1]
        for k, (f, to) in sorted(anch.items()):
            hit = any((s <= p <= e) if INCL else (s < p < e) for s, e in rngs for p in (f, to))
            if hit:
                nf, nt = map_range(t, f, to); ks.append((k, nf, nt))
    return {'t': norm(t), 'k': ks}

def xf_text(a, b, a_first):
    a = list(a); b = list(b); ra = []; rb = []
    ia = ib = 0
    ca = cb = None
    def nxt(l, i): return (l[i], i + 1) if i < len(l) else (('r', 1 << 30), i)
    ca, ia = nxt(a, ia); cb, ib = nxt(b, ib)
    while True:
        if ca[0] == 'i' and (cb[0] != 'i' or a_first):
            ra.append(ca); rb.append(('r', len(ca[1]))); ca, ia = nxt(a, ia); continue
        if cb[0] == 'i':
            rb.append(cb); ra.append(('r', len(cb[1]))); cb, ib = nxt(b, ib); continue
        if ca[1] >= (1 << 29) and cb[1] >= (1 << 29): break
        n = min(ca[1], cb[1])
        ka, kb = ca[0], cb[0]
        if ka == 'd' and kb == 'd': pass
        elif ka == 'd': ra.append(('d', n))
        elif kb == 'd': rb.append(('d', n))
        else:
            ma = ca[2] if ka == 'a' else 0; mb = cb[2] if kb == 'a' else 0
            if a_first: ma &= ~mb      # the later one wins the bits both set
            else: mb &= ~ma
            ra.append(('a', n, ma, ca[3] & ma) if ma else ('r', n))
            rb.append(('a', n, mb, cb[3] & mb) if mb else ('r', n))
        ca = (ca[0], ca[1] - n) + ca[2:]; cb = (cb[0], cb[1] - n) + cb[2:]
        if ca[1] == 0: ca, ia = nxt(a, ia)
        if cb[1] == 0: cb, ib = nxt(b, ib)
    return norm(ra), norm(rb)

def touches(t, fr, to):
    pos = 0
    for c in t:
        if c[0] == 'd':
            if (pos <= fr <= pos + c[1]) or (pos <= to <= pos + c[1]): return True
        if c[0] != 'i': pos += c[1]
    return False

def xf(a, b, a_first):
    "a and b on the same state; a_first: a is earlier in server order. Returns a', b'"
    ta, tb = xf_text(a['t'], b['t'], a_first)
    da = {k: (f, t) for k, f, t in a['k']}; db = {k: (f, t) for k, f, t in b['k']}
    ka = []; kb = []
    for k in sorted(set(da) | set(db)):
        if k in da and k in db:
            v = map_range(ta, *db[k]) if a_first else map_range(tb, *da[k])
            ka.append((k,) + v); kb.append((k,) + v)
        elif k in da:
            v = map_range(tb, *da[k]); ka.append((k,) + v)
            if touches(tb, *da[k]): kb.append((k,) + v)
        else:
            v = map_range(ta, *db[k]); kb.append((k,) + v)
            if touches(ta, *db[k]): ka.append((k,) + v)
    return {'t': ta, 'k': ka}, {'t': tb, 'k': kb}

def rand_op(rng, doc):
    text, anch = doc
    L = len(text)
    t = []; pos = 0
    for _ in range(rng.choice([1, 1, 1, 2, 3])):
        if pos >= L - 1 and rng.random() < .5: break
        gap = rng.randint(0, max(0, min(3, L - 1 - pos)))
        t.append(('r', gap)); pos += gap
        k = rng.random()
        rest = L - 1 - pos
        if k < .4 or rest == 0:
            t.append(('i', ''.join(rng.choice('abcxyz') for _ in range(rng.randint(1, 3))), rng.choice([0, 1, 2])))
        elif k < .75:
            n = rng.randint(1, min(4, rest)); t.append(('d', n)); pos += n
        else:
            n = rng.randint(1, min(4, rest)); m = rng.choice([1, 2, 3]); t.append(('a', n, m, rng.choice([0, 1, 2, 3]) & m)); pos += n
    op = complete(doc, t)
    if rng.random() < .15 and L > 1:
        f = rng.randint(0, L - 1); to = rng.randint(f, L - 1)
        k = rng.choice([1, 2, 3])
        op['k'] = [x for x in op['k'] if x[0] != k]
        f, to = map_range(op['t'], f, to) if False else (min(f, L - 1 + delta(op) ), min(to, L - 1 + delta(op)))
        f = max(0, f); to = max(f, to)
        op['k'].append((k, f, to))
    return op

def delta(op):
    return sum(len(c[1]) if c[0] == 'i' else -c[1] if c[0] == 'd' else 0 for c in op['t'])

def rand_doc(rng):
    n = rng.randint(0, 8)
    text = [(rng.choice('ABCDEF'), 0) for _ in range(n)] + [('$', 0)]
    anch = {}
    for k in (1, 2, 3):
        if rng.random() < .7:
            f = rng.randint(0, n); anch[k] = (f, rng.randint(f, n))
    return (text, anch)

def tp1(seed):
    rng = random.Random(seed)
    d = rand_doc(rng); a = rand_op(rng, d); b = rand_op(rng, d)
    a2, b2 = xf(a, b, True)
    s1 = apply(apply(d, a), b2); s2 = apply(apply(d, b), a2)
    return s1 == s2, (d, a, b, a2, b2, s1, s2)

if __name__ == '__main__':
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 200000
    bad = 0
    for s in range(n):
        ok, info = tp1(s)
        if not ok:
            bad += 1
            if bad <= 2: print('FAIL seed', s, *info, sep='\n  ')
    print('pairs', n, 'failures', bad, 'EXPLICIT', EXPLICIT, 'INCL', INCL)

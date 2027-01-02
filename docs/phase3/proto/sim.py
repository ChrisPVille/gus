# N clients, one server order, one batch in flight, random delays, undo list.
import random, sys
from tx import *

def xf_list(a, bs, a_first):
    "a over the list bs (all of bs come as one sequence). Returns a', bs'"
    out = []
    for b in bs:
        a, b = xf(a, b, a_first)
        out.append(b)
    return a, out

def invert(doc, op):
    "bare op that restores doc from apply(doc, op); text only, ranges as they were for touched ones"
    text, anch = doc
    t = []; pos = 0
    for c in op['t']:
        if c[0] == 'r': t.append(c); pos += c[1]
        elif c[0] == 'i': t.append(('d', len(c[1])))
        elif c[0] == 'd':
            for ch, at in text[pos:pos + c[1]]: t.append(('i', ch, at))
            pos += c[1]
        else:
            for ch, at in text[pos:pos + c[1]]: t.append(('a', 1, c[2], at & c[2]))
            pos += c[1]
    return {'t': norm(t), 'k': [(k,) + anch[k] for k, _, _ in op['k'] if k in anch]}

class Client:
    def __init__(s, i, doc):
        s.i = i; s.doc = doc; s.rev = 0; s.pend = None; s.buf = []; s.inbox = []; s.undo = []; s.seq = 0
    def local(s, op, is_undo=False):
        inv = invert(s.doc, op)
        s.doc = apply(s.doc, op)
        s.buf.append(op)
        if not is_undo: s.undo.append(('U', inv))
        if len(s.undo) > 12: s.undo = s.undo[-12:]
    def do_undo(s):
        for i in range(len(s.undo) - 1, -1, -1):
            if s.undo[i][0] == 'U': break
        else: return
        u = s.undo[i][1]; above = []
        for kind, r in s.undo[i + 1:]:
            u, r = xf(u, r, True)          # the change of the other one is the later: it wins
            above.append((kind, r))
        s.undo = s.undo[:i] + above
        if u['t'] or u['k']:
            # ranges that the deletions of the undo touch
            full = complete(s.doc, u['t']); ids = {k for k, _, _ in u['k']}
            u = {'t': u['t'], 'k': [x for x in full['k'] if x[0] not in ids] + u['k']}
            s.local(u, True)
    def send(s, srv):
        if s.pend is None and s.buf:
            s.pend = s.buf; s.buf = []; s.seq += 1
            srv.inbox.append((s.i, s.rev, s.pend))
    def recv(s, msg):
        if msg[0] == 'ack':
            s.rev = msg[1]; s.pend = None
        else:
            _, rev, ops = msg
            assert rev == s.rev + 1
            for x in ops:
                if s.pend: x, s.pend = xf_list(x, s.pend, True)
                x, s.buf = xf_list(x, s.buf, True)
                s.doc = apply(s.doc, x)
                if s.undo: s.undo.append(('R', x))
            s.rev = rev

class Server:
    def __init__(s, doc, n): s.doc = doc; s.hist = []; s.inbox = []
    def step(s, clients):
        who, base, ops = s.inbox.pop(0)
        for past in s.hist[base:]:
            new = []
            for o in ops:
                # o over the whole past batch; the past batch over o for the next op of ours
                nxt = []
                for p in past:
                    p2, o = xf(p, o, True)
                    nxt.append(p2)
                past = nxt; new.append(o)
            ops = new
        for o in ops: s.doc = apply(s.doc, o)
        s.hist.append(ops); rev = len(s.hist)
        for c in clients:
            c.inbox.append(('ack', rev) if c.i == who else ('rem', rev, ops))

def run(seed, nc=3, steps=60):
    rng = random.Random(seed)
    d = rand_doc(rng)
    srv = Server(d, nc); cl = [Client(i, d) for i in range(nc)]
    for _ in range(steps):
        c = rng.choice(cl); k = rng.random()
        if k < .40: c.local(rand_op(rng, c.doc))
        elif k < .50: c.do_undo()
        elif k < .65: c.send(srv)
        elif k < .80 and srv.inbox: srv.step(cl)
        elif c.inbox: c.recv(c.inbox.pop(0))
    while True:          # quiesce
        for c in cl:
            while c.inbox: c.recv(c.inbox.pop(0))
            c.send(srv)
        if not srv.inbox and all(not c.inbox and c.pend is None and not c.buf for c in cl): break
        while srv.inbox: srv.step(cl)
    return all(c.doc == srv.doc for c in cl), len(srv.hist)

if __name__ == '__main__':
    n = int(sys.argv[1]); bad = 0; revs = 0
    for s in range(n):
        try: ok, r = run(s, nc=2 + s % 4)
        except AssertionError as e: ok, r = False, 0; print('ASSERT seed', s, e) if bad < 3 else None
        revs += r
        if not ok:
            bad += 1
            if bad <= 3: print('DIVERGE seed', s)
    print('sessions', n, 'batches', revs, 'failures', bad)

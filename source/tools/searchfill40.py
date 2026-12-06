#!/usr/bin/env python3
"""Simulated-annealing search for 40-column frame templates (one per frame
parity) together with missile and ball placements that light the pixels the
players' copies leave dark, maximising the pixels lit across the 160.

Each frame has its two players' strobe plans (NUSIZ fixed at 3, so missiles
have copies at +16 and +32) and up to three objects (M0, M1, BL) parked at
fixed positions. An object's copy on a pixel no player copy draws (on either
frame) is lit per glyph line by an enable store before it; the GRP stores and
the enable stores must all fit the line around the strobes (search40's
scheduler). See fill40.py for the object rules.

    python3 searchfill40.py <iterations> <seeds> <first seed> <out.pkl>
"""
import random, sys, time, pickle, math
import search40 as s
import gen40 as g

s.MODE = 'frame'


def obj_copies(kind, pos):
    return [pos, pos + 16, pos + 32] if kind == 'M' else [pos]


def enable_writes(xs, active):
    out = []
    k = len(xs)
    for i in range(k):
        if k > 1 and not (xs[i] in active or xs[i - 1] in active):
            continue
        if k == 1 and xs[i] not in active:
            continue
        lo = 68 + xs[i - 1] + 1 - (228 if i == 0 else 0)
        out.append(dict(lo=lo, hi=68 + xs[i]))
    return out


def frame_drawn(plans, park):
    """per player the copies a frame's plan draws, steady state; a player
    with no strobes stays where it was parked"""
    out, pen = {}, 0
    for p, plan in plans.items():
        sP, sN = park.get(p), 3
        for _ in range(3):
            d, sP, sN, pend = s.simulate(sP, sN, plan)
        d, eP, eN, pend = s.simulate(sP, sN, plan)
        if (eP, eN) != (sP, sN): pen += 2
        out[p] = s.with_pending(d, pend, sN, plan)
        if len(out[p]) > 12: pen += 1
    return out, pen


_fits = {}
def fits(writes, fixed):
    key = (tuple((w['lo'], w['hi']) for w in writes), tuple(c for c, _, _ in fixed))
    if key not in _fits:
        cs = [c for c, _, _ in fixed]
        if len(cs) != len(set(cs)) or len(writes) * 3 + len(cs) * 3 > 73:
            _fits[key] = False
        else:
            try:
                _fits[key] = g.place(writes, fixed, 1, budget=BUDGET) is not None
            except (SystemExit, AssertionError):
                _fits[key] = False
    return _fits[key]
BUDGET = 3000


def evaluate(sol):
    """sol: {'plans': [ {0: plan, 1: plan}, {...} ], 'objs': [[(kind,pos)|None]*3]*2}"""
    pen = 0
    drawn = []
    pcov = 0
    for f in range(2):
        for p in (0, 1):
            if not s.valid(sol['plans'][f][p]): pen += 1
        d, pp = frame_drawn(sol['plans'][f], sol['park'][f])
        pen += pp
        drawn.append(d)
        for p in (0, 1):
            for x, _ in d[p]:
                for q in range(max(0, x), min(160, x + 8)): pcov |= 1 << q
    lit = 0
    for f in range(2):
        writes = g.copies_windows([drawn[f]])
        fixed = g.fixed_ops([sol['plans'][f]])
        for o in sol['objs'][f]:
            if o is None: continue
            xs = obj_copies(*o)
            active = [x for x in xs if not (pcov >> x) & 1 and not (lit >> x) & 1]
            for x in active: lit |= 1 << x
            writes += enable_writes(xs, active)
        if not fits(writes, fixed): pen += 1
    return pcov | lit, pen


GAPPOS = list(range(0, 128))
def random_obj(rng, k):
    if rng.random() < 0.3: return None
    return ('B', rng.randrange(160)) if k == 2 else ('M', rng.choice(GAPPOS))


def mutate_obj(o, rng, k):
    if o is None or rng.random() < 0.2: return random_obj(rng, k)
    kind, pos = o
    pos += rng.choice([-16, -8, -3, -2, -1, 1, 2, 3, 8, 16])
    hi = 159 if kind == 'B' else 127
    return (kind, max(0, min(hi, pos)))


def score_of(cov, pen): return s.popcount(cov) - 12 * pen


def search(seed, iters, start=None):
    rng = random.Random(seed)
    if start:
        sol = start
    else:
        sol = {'plans': [{0: s.random_plan(rng), 1: s.random_plan(rng)} for _ in range(2)],
               'objs': [[random_obj(rng, k) for k in range(3)] for _ in range(2)],
               'park': [{0: rng.randrange(160), 1: rng.randrange(160)} for _ in range(2)]}
    for f in range(2):
        for p in (0, 1):
            sol['plans'][f][p] = [e for e in sol['plans'][f][p] if e[0] != 'n']
    cov, pen = evaluate(sol); score = score_of(cov, pen)
    best = (sol, s.popcount(cov) if pen == 0 else -1, pen)
    for it in range(iters):
        T = 4.0 * (1 - it / iters) + 0.2
        cand = {'plans': [dict(x) for x in sol['plans']], 'objs': [list(x) for x in sol['objs']], 'park': list(sol['park'])}
        f = rng.randrange(2)
        if rng.random() < 0.5:
            p = rng.randrange(2)
            plan = s.mutate(cand['plans'][f][p], rng)
            cand['plans'][f][p] = [e for e in plan if e[0] != 'n']
        else:
            k = rng.randrange(3)
            cand['objs'][f][k] = mutate_obj(cand['objs'][f][k], rng, k)
        if rng.random() < 0.1:
            p = rng.randrange(2)
            v = cand['park'][f].get(p)
            v = rng.randrange(160) if v is None or rng.random() < 0.3 else max(0, min(159, v + rng.choice([-8, -3, -1, 1, 3, 8])))
            cand['park'][f] = dict(cand['park'][f]); cand['park'][f][p] = v
        c2, pen2 = evaluate(cand); s2 = score_of(c2, pen2)
        if s2 >= score or rng.random() < math.exp((s2 - score) / T):
            sol, cov, pen, score = cand, c2, pen2, s2
            if pen == 0 and s.popcount(cov) > best[1]:
                best = (sol, s.popcount(cov), pen)
                if best[1] >= 160: break
    return best


if __name__ == '__main__':
    iters = int(sys.argv[1]) if len(sys.argv) > 1 else 20000
    seeds = int(sys.argv[2]) if len(sys.argv) > 2 else 10
    seed0 = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    outname = sys.argv[4] if len(sys.argv) > 4 else 'fill_best.pkl'
    start = None
    if len(sys.argv) > 5 and sys.argv[5] == 'frame40':
        import gen40
        c = gen40.PRESETS['frame40']['cycles']
        start = {'plans': [{0: list(c[f][0][0]), 1: list(c[f][0][1])} for f in range(2)],
                 'objs': [[None, None, None], [None, None, None]],
                 'park': [{p: v[0] for p, v in gen40.PRESETS['frame40']['parked'][f].items()} for f in range(2)]}
    overall = None
    t0 = time.time()
    for seed in range(seed0, seed0 + seeds):
        st = None
        if start:
            st = {'plans': [dict(x) for x in start['plans']], 'objs': [list(x) for x in start['objs']], 'park': list(start['park'])}
        b = search(seed, iters, st)
        print(f'seed {seed}: lit {b[1]} pen {b[2]}  ({time.time() - t0:.0f}s)', flush=True)
        print('   ', b[0], flush=True)
        if overall is None or b[1] > overall[1]: overall = b
        if b[1] >= 160: break
    print('best', overall[1])
    print(overall[0])
    pickle.dump(overall, open(outname, 'wb'))

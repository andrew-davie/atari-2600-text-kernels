#!/usr/bin/env python3
"""Simulated-annealing search for text-screen scanline templates: a two-line
cycle (X, Y) alternating every scanline (mode line) or two independent
single-line templates (mode frame), maximising the run of fully covered
character columns. Paste a result into a preset in gen40.py.

    python3 search40.py <iterations> <seeds> <first seed> <out.pkl> [line|frame]

TIA rules measured in Gopher2600 with experiment.cpp: Rules (measured in Gopher2600):
 - position P set by a strobe completing c cycles in: P = 3c - 63
 - a strobe kills copies not yet started; a single strobe draws no main copy
   that line; two strobes 6 apart draw the main at the second (needs close
   copies enabled, NUSIZ 1 or 3, at that time)
 - copies decode 5 clocks before they draw: +16 if NUSIZ in {1,3}, +32 if in
   {2,3,6}, +64 if in {4,6}; a NUSIZ store completing <= draw-6 affects it
 - copies past 160 draw on the next line at -160, decoded there
 - a GRP store completing at clock t shows from t+1; stores and strobes take
   3 cycles; a line is 76 cycles
State between lines per player: (position, nusiz)."""
import random, sys, time, pickle

PERIOD = 76
CLOSE, MED, WIDE = 16, 32, 64
def has_close(n): return n in (1, 3)
def has_med(n): return n in (2, 3, 6)
def has_wide(n): return n in (4, 6)

def cyc(P): return (P + 63) // 3

def simulate(startP, startN, plan):
    """plan: list of ('s',P) | ('d',P) | ('n',value,cycle). Returns drawn
    [(x, startclk)], endP, endN, pend [(x, nusiz-at-decode-needed...)] ->
    we return pending copies as x values with the decode done next line."""
    # NUSIZ timeline
    nwrites = sorted((3 * c, v) for k, v, c in [(e[0], e[1], e[2]) for e in plan if e[0] == 'n'] for _ in [0])
    def nusiz_at(clock):
        v = startN
        for t, val in nwrites:
            if t <= clock: v = val
        return v
    strobes = []
    for e in plan:
        if e[0] == 'd':
            strobes.append((3 * (cyc(e[1]) - 6), 'first', e[1] - 18))
            strobes.append((3 * cyc(e[1]), 'second', e[1]))
        elif e[0] == 's':
            strobes.append((3 * cyc(e[1]), 'single', e[1]))
    strobes.sort()
    sclocks = [t for t, _, _ in strobes]
    # candidate copies: (draw_clock, x, created_clock, kind)
    cands = []
    def add_pos(P, created):
        for d, test in ((CLOSE, has_close), (MED, has_med), (WIDE, has_wide)):
            x = P + d
            cands.append((68 + x, x, created, test))
    if startP is not None:
        cands.append((68 + startP, startP, -1, None))  # carried main
        add_pos(startP, -1)
    for t, kind, P in strobes:
        add_pos(P, t)
        if kind == 'second':
            # main drawn if close copies were enabled for the first strobe's +16 decode
            first_t = t - 18
            if has_close(nusiz_at(first_t + 16 + 5 - 6 + 0)):
                cands.append((68 + P, P, t, None))
    drawn, pend = [], []
    for draw, x, created, test in sorted(cands):
        if x >= 160:
            # wraps to next line unless a later strobe (this line) kills it
            if any(s > created for s in sclocks): continue
            pend.append((x - 160, test))
            continue
        if any(created < s < draw for s in sclocks): continue
        if test is not None and not test(nusiz_at(draw - 6)): continue
        drawn.append((x, draw))
    endP = startP
    for t, kind, P in strobes: endP = P
    endN = nusiz_at(10 ** 6)
    return sorted(drawn), endP, endN, pend

def with_pending(drawn, pend, startN, plan):
    """pending copies from the previous line decode in this line with this
    line's NUSIZ timeline; killed by strobes before they start"""
    nwrites = sorted((3 * e[2], e[1]) for e in plan if e[0] == 'n')
    def nusiz_at(clock):
        v = startN
        for t, val in nwrites:
            if t <= clock: v = val
        return v
    sclocks = sorted(3 * cyc(e[1]) - (18 if e[0] == 'd' else 0) for e in plan if e[0] in 'sd')
    out = list(drawn)
    for x, test in pend:
        draw = 68 + x
        if any(s < draw for s in sclocks): continue
        if test is not None and not test(nusiz_at(draw - 6)): continue
        out.append((x, draw))
    return sorted(out)

def ops_of(plan):
    """fixed 3-cycle ops: strobes and nusiz writes, as completion cycles"""
    ops = []
    for e in plan:
        if e[0] == 'd': ops += [cyc(e[1]) - 6, cyc(e[1])]
        elif e[0] == 's': ops.append(cyc(e[1]))
        else: ops.append(e[2])
    return ops

def schedule3(writes, fixed):
    busy = set()
    for c in fixed:
        for k in (c - 3, c - 2, c - 1):
            if k in busy or k < 0 or k >= PERIOD: return None
            busy.add(k)
    cand = []
    for lo, hi in writes:
        loC = max(3, -((-lo) // 3)) if lo >= 0 else 3
        hiC = min(PERIOD - 1, hi // 3)  # a store may not end a line
        if hiC < loC: return None
        cand.append((loC, hiC))
    cand.sort(key=lambda w: w[1])
    strobe_starts = set(c - 3 for c in fixed)
    def gap_bad(x):
        if x in busy or x < 0 or x >= PERIOD: return False
        left = (x - 1) in busy or x == 0
        right = (x + 1) in busy or x + 1 == PERIOD
        return left and right and (x + 1) not in strobe_starts
    for loC, hiC in cand:
        for c in range(loC, hiC + 1):
            cells = (c - 3, c - 2, c - 1)
            if all(k not in busy for k in cells):
                busy.update(cells)
                if gap_bad(c - 4) or gap_bad(c):
                    busy.difference_update(cells); continue
                break
        else:
            return None
    return not any(gap_bad(x) for x in range(PERIOD))

def line_writes(drawn_by_player):
    w = []
    for p, drawn in drawn_by_player.items():
        prev_end = -1000
        for x, draw in drawn:
            w.append((prev_end, draw)); prev_end = draw + 7
    return w

def valid(plan):
    cs = []
    for e in plan:
        if e[0] == 'd':
            if cyc(e[1]) - 6 < 23 or cyc(e[1]) > 73: return False
            cs += [cyc(e[1]) - 6, cyc(e[1])]
        elif e[0] == 's':
            if cyc(e[1]) < 23 or cyc(e[1]) > 73: return False
            cs.append(cyc(e[1]))
        else:
            if e[2] < 3 or e[2] > 75: return False
            cs.append(e[2])
    cs.sort()
    return all(b - a >= 3 for a, b in zip(cs, cs[1:]))

def evaluate(sol):
    """sol: {p: (planX, planY)}. Two-line cycle per player: X starts where Y
    ends and vice versa. Returns (coverage bits, ok)"""
    cov = 0
    drawnX = {}; drawnY = {}
    pen = 0
    for p, (px, py) in sol.items():
        pen += (0 if valid(px) else 1) + (0 if valid(py) else 1)
    for p, (px, py) in sol.items():
        if MODE == 'frame':
            res = []
            for plan in (px, py):
                sP, sN = None, 3
                for _ in range(3):
                    d, sP, sN, pend = simulate(sP, sN, plan)
                d, eP, eN, pend = simulate(sP, sN, plan)
                if (eP, eN) != (sP, sN): pen += 2
                res.append(with_pending(d, pend, sN, plan))
            dX, dY = res
        else:
            sP, sN = None, 3
            for _ in range(3):
                dX, eP, eN, pendX = simulate(sP, sN, px)
                dY, eP2, eN2, pendY = simulate(eP, eN, py)
                sP, sN = eP2, eN2
            dX, eP, eN, pendX = simulate(sP, sN, px)
            dY, eP2, eN2, pendY = simulate(eP, eN, py)
            if (eP2, eN2) != (sP, sN): pen += 2
            dX = with_pending(dX, pendY, sN, px)
            dY = with_pending(dY, pendX, eN, py)
        if len(dX) > 12 or len(dY) > 12: pen += 1
        # a NUSIZ write while one of this player's copies is drawing stretches it
        for drawn, plan in ((dX, px), (dY, py)):
            for e in plan:
                if e[0] == 'n':
                    t = 3 * e[2]
                    if any(draw - 2 <= t < draw + 8 for x, draw in drawn): pen += 1
        drawnX[p] = dX; drawnY[p] = dY
        for x, _ in dX + dY:
            for q in range(max(0, x), min(160, x + 8)): cov |= 1 << q
    for drawn, plans in ((drawnX, 0), (drawnY, 1)):
        fixed = []
        for p, (px, py) in sol.items():
            fixed += ops_of(px if plans == 0 else py)
        if len(fixed) != len(set(fixed)): pen += 1; continue
        if not schedule3(line_writes(drawn), fixed): pen += 1
    return cov, pen

POS = list(range(6, 157, 3))
def random_plan(rng):
    plan = []
    n = rng.choice([1, 2, 2, 3])
    last = -40
    for _ in range(n):
        P = rng.choice([p for p in POS if p >= last + 37] or [POS[-1]])
        plan.append((rng.choice(['s', 's', 'd']), P)); last = P
    for _ in range(rng.choice([0, 1, 1, 2])):
        plan.append(('n', rng.choice([1, 2, 3, 4, 6]), rng.randint(3, 75)))
    return plan

def mutate(plan, rng):
    plan = list(plan)
    r = rng.random()
    strobes = [i for i, e in enumerate(plan) if e[0] in 'sd']
    nus = [i for i, e in enumerate(plan) if e[0] == 'n']
    if r < 0.3 and strobes:
        i = rng.choice(strobes); k, P = plan[i]
        P = max(6, min(156, P + 3 * rng.choice([-4, -2, -1, 1, 2, 4])))
        plan[i] = (k, P)
    elif r < 0.4 and strobes:
        i = rng.choice(strobes); k, P = plan[i]; plan[i] = ('d' if k == 's' else 's', P)
    elif r < 0.5 and len(strobes) < 5:
        plan.append((rng.choice(['s', 'd']), rng.choice(POS)))
    elif r < 0.58 and strobes:
        del plan[rng.choice(strobes)]
    elif r < 0.75 and nus:
        i = rng.choice(nus); _, v, c = plan[i]
        if rng.random() < 0.5: v = rng.choice([1, 2, 3, 4, 6])
        else: c = max(3, min(75, c + rng.choice([-3, -2, -1, 1, 2, 3])))
        plan[i] = ('n', v, c)
    elif r < 0.88 and len(nus) < 4:
        plan.append(('n', rng.choice([1, 2, 3, 4, 6]), rng.randint(3, 75)))
    elif nus:
        del plan[rng.choice(nus)]
    # keep strobes ordered by position and no self-kill spacing problems are left to evaluation
    s = sorted([e for e in plan if e[0] in 'sd'], key=lambda e: e[1])
    return s + [e for e in plan if e[0] == 'n']

def popcount(v): return bin(v).count('1')
def longest_run(v):
    """longest run of character columns whose 3 glyph pixels are covered, for
    the best origin: returns (columns, origin pixel)"""
    best = (0, 0)
    for o in range(4):
        cur = 0
        for c in range((160 - o) // 4):
            x = o + 4 * c + 1
            if x + 2 < 160 and all((v >> (x + k)) & 1 for k in range(3)):
                cur += 1
                if cur > best[0]: best = (cur, o + 4 * (c - cur + 1))
            else: cur = 0
    return best
OBJ = 'run'
MODE = 'line'
def measure(cov):
    return longest_run(cov)[0] if OBJ == 'run' else popcount(cov)

import math
def score_of(cov, pen): return measure(cov) - 12 * pen

def search(seed, iters, log):
    rng = random.Random(seed)
    sol = {0: (random_plan(rng), random_plan(rng)), 1: (random_plan(rng), random_plan(rng))}
    cov, pen = evaluate(sol); score = score_of(cov, pen)
    best = (dict(sol), measure(cov), pen, longest_run(cov)); bestscore = score if pen == 0 else -999
    for it in range(iters):
        T = 6.0 * (1 - it / iters) + 0.3
        p = rng.choice([0, 1]); which = rng.choice([0, 1])
        plans = list(sol[p]); plans[which] = mutate(plans[which], rng)
        cand = dict(sol); cand[p] = tuple(plans)
        c2, pen2 = evaluate(cand); s2 = score_of(c2, pen2)
        if s2 >= score or rng.random() < math.exp((s2 - score) / T):
            sol, cov, pen, score = cand, c2, pen2, s2
            if pen == 0 and measure(cov) > bestscore:
                bestscore = measure(cov); best = (dict(sol), measure(cov), pen, longest_run(cov))
                if measure(cov) >= 40: break
    return best

if __name__ == '__main__':
    iters = int(sys.argv[1]) if len(sys.argv) > 1 else 20000
    seeds = int(sys.argv[2]) if len(sys.argv) > 2 else 20
    seed0 = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    outname = sys.argv[4] if len(sys.argv) > 4 else 'nusearch_best.pkl'
    globals()['MODE'] = sys.argv[5] if len(sys.argv) > 5 else 'line'
    overall = None
    t0 = time.time()
    for seed in range(seed0, seed0 + seeds):
        b = search(seed, iters, False)
        print(f'seed {seed}: {OBJ} {b[1]} run {b[3]} pen {b[2]}  ({time.time() - t0:.0f}s)', flush=True)
        if b[1] >= 37: print('   ', b[0], flush=True)
        if overall is None or b[1] > overall[1]: overall = b
        if b[1] >= 40: break
    print('best', overall[1], 'run', overall[3], 'pen', overall[2])
    for p, (px, py) in overall[0].items():
        print(f'P{p} X: {px}')
        print(f'P{p} Y: {py}')
    pickle.dump(overall, open(outname, 'wb'))

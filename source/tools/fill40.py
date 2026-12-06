#!/usr/bin/env python3
"""Search for missile and ball placements that fill the 40-column kernel's
gaps (the pixels neither frame's template draws), with an enable write before
each copy that may differ from the one before it, scheduled into the
templates' free cycles alongside the GRP stores (gen40's scheduler).

Rules (missiles and ball measured in Gopher2600, the enable timing assumed the
same as a GRP store's):
 - a missile has the copies of its player's NUSIZ (3: +16 and +32); the ball
   has one; with all the players' NUSIZ 3 here, a missile at m draws m, m+16,
   m+32 (kept on the line: m <= 127)
 - the objects are parked in the setup lines (any position: strobe + HMOVE)
 - an ENAM/ENABL store completing at clock t affects the copies drawn after t

Each gap pixel is lit by one copy on one frame, so it flickers like the rest.

    cd tools && python3 fill40.py [preset]
"""
import sys, itertools
import gen40 as g

PRESET = sys.argv[1] if len(sys.argv) > 1 else g.PRESET
P = g.PRESETS[PRESET]
assert P['mode'] == 'frame'


def frame_state(ci):
    lines = P['cycles'][ci]
    drawn, st = g.run_cycle(lines, P['parked'][ci] if P['parked'] else None)
    return drawn, g.copies_windows(drawn), g.fixed_ops(lines)


BUDGET = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
frames = [frame_state(ci) for ci in range(2)]
cov = set()
for drawn, _, _ in frames:
    for p in (0, 1):
        for x, _ in drawn[0][p]:
            cov |= set(range(max(0, x), min(160, x + 8)))
GAPS = sorted(set(range(160)) - cov)
print('gaps', GAPS)


def object_copies(kind, pos):
    return [pos, pos + 16, pos + 32] if kind == 'M' else [pos]


def enable_windows(xs, active):
    """the enable writes an object needs: one before each copy whose value
    may differ from the previous copy's (cyclic over the line). Windows in
    gen40's copy format (clocks; lo may be negative: the previous line)"""
    out = []
    k = len(xs)
    for i in range(k):
        prev = xs[i - 1]
        if not (xs[i] in active or prev in active) and k > 1:
            continue
        if k == 1 and xs[i] not in active:
            continue
        lo = 68 + prev + 1 - (228 if i == 0 else 0)
        out.append(dict(lo=lo, hi=68 + xs[i], x=xs[i]))
    return out


def try_frame(ci, objs):
    """objs: [(name, kind, pos)] -> the scheduled solution or None"""
    drawn, copies, fixed = frames[ci]
    extra = []
    seen = set()
    for name, kind, pos in objs:
        xs = object_copies(kind, pos)
        active = [x for x in xs if x in GAPS and x not in seen]
        seen |= set(active)
        for w in enable_windows(xs, active):
            w['obj'] = name
            extra.append(w)
    try:
        sol = g.place(copies + extra, fixed, 1, budget=BUDGET)
    except SystemExit:
        sol = None
    return sol, seen


def candidates():
    ms = sorted({x - d for x in GAPS for d in (0, 16, 32) if 0 <= x - d <= 127})
    return ms, GAPS


ms, bs = candidates()
results = [[], []]
for ci in range(2):
    for m0 in [None] + ms:
        for m1 in [None] + ms:
            if m0 is not None and m1 is not None and m1 < m0:
                pass
            for b in [None] + bs:
                objs = []
                if m0 is not None: objs.append(('M0', 'M', m0))
                if m1 is not None: objs.append(('M1', 'M', m1))
                if b is not None: objs.append(('BL', 'B', b))
                if not objs: continue
                sol, lit = try_frame(ci, objs)
                if sol is not None and lit:
                    results[ci].append((frozenset(lit), tuple(objs)))
    best = max((len(l) for l, _ in results[ci]), default=0)
    print(f'frame {ci}: {len(results[ci])} feasible, best lights {best} gaps')

# best pair of frames with disjoint lit gaps
bestpair = None
by0 = {}
for lit, objs in results[0]: by0.setdefault(lit, objs)
by1 = {}
for lit, objs in results[1]: by1.setdefault(lit, objs)
for l0, o0 in by0.items():
    for l1, o1 in by1.items():
        if l0 & l1: continue
        n = len(l0 | l1)
        if bestpair is None or n > bestpair[0]:
            bestpair = (n, l0, o0, l1, o1)
for l, o in by0.items():
    if bestpair is None or len(l) > bestpair[0]: bestpair = (len(l), l, o, frozenset(), ())
for l, o in by1.items():
    if bestpair is None or len(l) > bestpair[0]: bestpair = (len(l), frozenset(), (), l, o)
n, l0, o0, l1, o1 = bestpair
print(f'best: {n} of {len(GAPS)} gaps')
print(' frame 0:', sorted(l0), o0)
print(' frame 1:', sorted(l1), o1)
print(' unlit:', sorted(set(GAPS) - l0 - l1))

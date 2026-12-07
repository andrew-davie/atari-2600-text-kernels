#!/usr/bin/env python3
"""Generate ../text40.inc: the scanline templates of the 40-column text screen,
from a simulation of the TIA rules measured in Gopher2600 with experiment.cpp:

 - a strobe completing c cycles into the line parks the player at 3c - 63; it
   kills that player's copies not yet started and draws no main copy that
   line; two strobes exactly 6 cycles apart draw the main at the second one
   (close copies must be enabled then, NUSIZ 1 or 3)
 - a parked player's main copy draws at its position every line
 - copies decode 5 clocks before they draw: +16 if NUSIZ is 1 or 3, +32 if
   2, 3 or 6, +64 if 4 or 6; a NUSIZ store completing 6 or more clocks before
   the draw changes it; one during a copy stretches that copy (never done)
 - copies past 160 draw on the next line at -160, decoded there
 - a GRP store completing at clock t shows from t + 1; stores and strobes
   take 3 cycles (writes are bus-stuffed, vcsWrite3); a line is 76 cycles

A cycle is a list of lines, each giving both players' plans: strobes ('s', P)
or ('d', P) and NUSIZ writes ('n', value, cycle). Line n+1 starts in the
state (position, NUSIZ) line n leaves and the last hands over to the first.
Each copy shows the 8 pixels of the row bitmap from its own position, so
copies may sit anywhere and overlap. A GRP store may sit in the previous
line's tail; the packer then gives it the next glyph line's pixels (negative
table entry, -1 - x).

MODE 'frame': one single-line cycle per frame parity.
MODE 'line': one two-line cycle; the template alternates every scanline and
the frame parity picks which comes first.

    cd tools && python3 gen40.py          # PRESET below picks the configuration
"""
import re
PERIOD = 76

# Presets found by search40.py. 'frame40': one template per frame, all 40
# columns, whole characters alternate frames. 'line34': the templates alternate
# every scanline (each character lit on alternate lines every frame, as the
# PlusCart menu does), 34 columns from pixel 23. REJECTED: pixels both templates
# cover are lit every line and look bold next to the rest; the left margin is
# wide. Kept for the record. Later searches require each glyph pixel to be
# covered by exactly one template.
PRESETS = {
    'frame40': dict(mode='frame',
                    cycles=[[{0: [], 1: [('d', 24), ('d', 81), ('s', 105)]}],
                            [{0: [], 1: [('d', 33), ('s', 96), ('d', 153)]}]],
                    parked=[{0: (144, 3), 1: (105, 3)}, {0: (73, 3), 1: (153, 3)}],
                    balls=[32, 8]),
    'line34': dict(mode='line',
                   cycles=[[{0: [('s', 24), ('d', 51), ('s', 111), ('n', 3, 19), ('n', 3, 16), ('n', 2, 3)],
                             1: [('s', 6), ('s', 60), ('s', 120)]},
                            {0: [('d', 27), ('s', 87)],
                             1: [('s', 18), ('d', 96)]}]],
                   parked=None),
}
# per-scanline, uniform brightness, placeable: 32 columns from pixel 0
PRESETS['line32u'] = dict(mode='line',
                          cycles=[[{0: [('s', 105), ('s', 135), ('s', 144)], 1: [('d', 33), ('s', 57), ('s', 81)]},
                                   {0: [('s', 48), ('d', 153)], 1: [('s', 24), ('s', 72)]}]],
                          parked=None)
# per frame, 39 columns from pixel 3. NOT VERIFIED: in the emulator stray copies
# appear at the left edge, where this plan relies on NUSIZ changes acting on
# copies that wrap in at the start of the line (their decode is in blanking,
# which the measured rule does not cover). Kept for the record.
PRESETS['frame39'] = dict(mode='frame',
                          cycles=[[{0: [('s', 27), ('d', 132), ('n', 3, 23), ('n', 1, 16)], 1: [('d', 36), ('d', 123)]}],
                                  [{0: [('d', 75), ('s', 138), ('s', 156)], 1: [('d', 84), ('s', 147)]}]],
                          parked=None)
PRESET = 'frame40'
MODE = PRESETS[PRESET]['mode']
CYCLES = PRESETS[PRESET]['cycles']
PARKED = PRESETS[PRESET]['parked']
# per frame template, a ball the template has an enable store for
# (searchfill40.py; frame40's P0 at 73 rather than 72 closes two more gaps).
# The kernel moves the ball per row, so the position only places the store:
# one store suits any position, lighting this line's ball if it comes after
# the store, else the next line's.
BALLS = PRESETS[PRESET].get('balls')
BALL40 = 256 # table entry: the ball's enable store

def cyc(P): return (P + 63) // 3
def has_close(n): return n in (1, 3)
def has_med(n): return n in (2, 3, 6)
def has_wide(n): return n in (4, 6)
TESTS = ((16, has_close), (32, has_med), (64, has_wide))

def nusiz_fn(startN, plan):
    writes = sorted((3 * e[2], e[1]) for e in plan if e[0] == 'n')
    def at(clock):
        v = startN
        for t, val in writes:
            if t <= clock: v = val
        return v
    return at

def simulate(startP, startN, plan, pending):
    """-> drawn [(x, drawclock)], endP, endN, pending for the next line
    [(x, test)]"""
    at = nusiz_fn(startN, plan)
    strobes = []
    for e in plan:
        if e[0] == 'd':
            strobes.append((3 * (cyc(e[1]) - 6), 'first', e[1] - 18))
            strobes.append((3 * cyc(e[1]), 'second', e[1]))
        elif e[0] == 's':
            strobes.append((3 * cyc(e[1]), 'single', e[1]))
    strobes.sort()
    sclocks = [t for t, _, _ in strobes]
    cands = []
    def add_pos(P, created):
        for d, test in TESTS:
            cands.append((68 + P + d, P + d, created, test))
    if startP is not None:
        cands.append((68 + startP, startP, -1, None))
        add_pos(startP, -1)
    for x, test in pending:
        cands.append((68 + x, x, -1, test))
    for t, kind, P in strobes:
        add_pos(P, t)
        if kind == 'second' and has_close(at(t - 18 + 15)):
            cands.append((68 + P, P, t, None))
    drawn, pend = [], []
    for draw, x, created, test in sorted(cands):
        if x >= 160:
            if not any(s > created for s in sclocks):
                pend.append((x - 160, test))
            continue
        if any(created < s < draw for s in sclocks): continue
        if test is not None and not test(at(draw - 6)): continue
        drawn.append((x, draw))
    endP = startP
    for t, kind, P in strobes: endP = P
    return sorted(drawn), endP, at(10 ** 6), pend

def run_cycle(lines, parked):
    """settle each player's state loop; returns per line per player the drawn
    copies, and the start state of line 0"""
    n = len(lines)
    starts = {}
    drawn = [{} for _ in lines]
    for p in (0, 1):
        sP, sN = parked.get(p, (None, 3)) if parked else (None, 3)
        pend = []
        for _ in range(4):
            for ln in range(n):
                d, sP, sN, pend = simulate(sP, sN, lines[ln][p], pend)
        start = (sP, sN, list(pend))
        for ln in range(n):
            d, sP, sN, pend = simulate(sP, sN, lines[ln][p], pend)
            drawn[ln][p] = d
        assert (sP, sN) == start[:2], f'player {p}: state does not loop'
        starts[p] = start
    return drawn, starts

def fixed_ops(lines):
    """strobes and NUSIZ writes with absolute cycles over the cycle"""
    ops = []
    for ln, line in enumerate(lines):
        for p in (0, 1):
            reg = 'RESP0' if p == 0 else 'RESPONE'
            nreg = 'NUSIZ0' if p == 0 else 'NUSIZ1'
            for e in line[p]:
                if e[0] == 'd':
                    ops.append((cyc(e[1]) - 6 + PERIOD * ln, f'vcsSta3({reg});', 'strobe'))
                    ops.append((cyc(e[1]) + PERIOD * ln, f'vcsSta3({reg});', 'strobe'))
                elif e[0] == 's':
                    ops.append((cyc(e[1]) + PERIOD * ln, f'vcsSta3({reg});', 'strobe'))
                else:
                    ops.append((e[2] + PERIOD * ln, f'vcsWrite3({nreg}, {e[1]});', 'nusiz'))
    return sorted(ops)

def copies_windows(drawn):
    """GRP stores: one per copy, window [prev copy end, this copy start] in
    absolute clocks over the cycle (cyclic for the first)"""
    n = len(drawn)
    out = []
    for p in (0, 1):
        lst = []
        for ln in range(n):
            for x, draw in drawn[ln][p]:
                lst.append(dict(p=p, x=x, line=ln, start=draw + 228 * ln))
        lst.sort(key=lambda c: c['start'])
        for i, c in enumerate(lst):
            prev = lst[i - 1]
            c['lo'] = prev['start'] + 7 - (228 * n if i == 0 else 0)
            c['hi'] = c['start']
        out += lst
    return out

def place(copies, fixed, n, greedy_only=False, budget=300000):
    period = PERIOD * n
    busy = {}
    for c, _, _ in fixed:
        for k in range(c - 3, c):
            assert k % period not in busy, f'fixed ops clash at cycle {c}'
            busy[k % period] = True
    items = sorted((cp['hi'] // 3, -((-cp['lo']) // 3), i) for i, cp in enumerate(copies))
    sol = {}
    def gaps_ok():
        return not any(gap_bad(x) for x in range(period))
    strobe_starts = set((c - 3) % period for c, text, note in fixed if note == 'strobe')
    def gap_bad(x):
        # a free cell x with busy neighbours on both sides is unfillable,
        # unless x + 1 starts a strobe (which can take 4 cycles)
        if x in busy: return False
        left = (x - 1) % period in busy or x % PERIOD == 0
        right = (x + 1) % period in busy or (x + 1) % PERIOD == 0
        return left and right and ((x + 1) % period) not in strobe_starts
    def lone_gap(cells):
        for x in cells:
            for y in ((x - 1) % period, (x + 1) % period):
                if gap_bad(y): return True
        return False
    budget = [budget]
    def dfs(k):
        budget[0] -= 1
        if budget[0] < 0: return False
        if k == len(items): return gaps_ok()
        hiC, loC, i = items[k]
        for c in range(loC, hiC + 1):
            if c % PERIOD < 3 or c % PERIOD == 0: continue  # no store straddling or ending a line
            cells = [(c - 3 + j) % period for j in range(3)]
            if any(x in busy for x in cells): continue
            if lone_gap(cells): continue
            for x in cells: busy[x] = True
            sol[i] = c
            if dfs(k + 1): return True
            del sol[i]
            for x in cells: del busy[x]
        return False
    # greedy first (earliest deadline, earliest cycle), as the search schedules
    greedy = {}
    saved = dict(busy)
    for hiC, loC, i in items:
        for c in range(loC, hiC + 1):
            if c % PERIOD < 3 or c % PERIOD == 0: continue
            cells = [(c - 3 + j) % period for j in range(3)]
            if any(x in busy for x in cells): continue
            for x in cells: busy[x] = True
            if lone_gap(cells):
                for x in cells: del busy[x]
                continue
            greedy[i] = c; break
        else:
            break
    if len(greedy) == len(items) and gaps_ok():
        return greedy
    if greedy_only:
        return None
    busy.clear(); busy.update(saved)
    if not dfs(0): raise SystemExit('no placement')
    return sol

def place_greedy(copies, fixed, n):
    try:
        return place(copies, fixed, n, greedy_only=True)
    except SystemExit:
        return None

ballFrom = []  # per template, the first pixel its ball store lights on its own line

def emit(tindex, copies, fixed, sol, n):
    period = PERIOD * n
    out, tables = [], []
    for ln in range(n):
        ops = {}
        for c, text, note in fixed:
            if (c - 1) // PERIOD == ln: ops[c - PERIOD * ln] = (text, note)
        table = []
        for i, cp in enumerate(copies):
            c = sol[i] % period
            if (c - 1) // PERIOD != ln: continue
            nxt = sol[i] < 0 or (c - 1) // PERIOD != cp['line']
            gi = len(table); table.append(-1 - cp['x'] if nxt else cp['x'])
            if cp['p'] == 'BL':
                table[-1] = BALL40
                ballFrom.append(3 * c - 67)
                ops[c - PERIOD * ln] = (f'vcsWrite3(ENABL, g[{gi}]);', f'ball: this line from x={3 * c - 67}, else the next')
            else:
                ops[c - PERIOD * ln] = (f'vcsWrite3(GRP{cp["p"]}, g[{gi}]);', f'P{cp["p"]} copy at x={cp["x"]}' + (' (next line)' if nxt else ''))
        t = tindex + ln
        out.append(f'// template {t}')
        out.append(f'static inline void template{t}(const uint8_t *g) {{')
        cyc_ = 0
        def pad(gap):
            r = []
            assert gap >= 0 and gap != 1, gap
            while gap > 0:
                if gap % 2 == 1: r.append('    vcsJmp3();'); gap -= 3
                else:
                    m = gap // 2; r.append(f'    vcsNop2n({m});' if m > 1 else '    vcsNop2();'); gap -= 2 * m
            return r
        for c in sorted(ops):
            text, note = ops[c]
            gap = (c - 3) - cyc_
            if gap == 1 and note == 'strobe':
                text = text.replace('vcsSta3', 'vcsSta4'); gap = 0  # sta.w: 4 cycles, same completion
            out += pad(gap)
            out.append(f'    {text:30s} // @{c} {note}')
            cyc_ = c
        out += pad(PERIOD - cyc_)
        if not any('vcsJmp3' in l for l in out[out.index(f'static inline void template{t}(const uint8_t *g) {{'):]):
            # vcsLib's ROM address only resets on a jump: make sure each line has one
            for k in range(len(out) - 1, 0, -1):
                m = re.match(r'    vcsNop2n\((\d+)\);', out[k])
                if m and int(m.group(1)) >= 3:
                    n = int(m.group(1)) - 3
                    out[k:k + 1] = ['    vcsJmp3();', '    vcsJmp3();'] + ([f'    vcsNop2n({n});'] if n > 1 else ['    vcsNop2();'] if n == 1 else [])
                    break
            else:
                raise SystemExit('no room for a jump in template %d' % t)
        out.append('}')
        out.append('')
        tables.append(table)
    return out, tables

if __name__ == '__main__':
    code = ['// Generated by tools/gen40.py - do not edit.',
            "// Scanline templates for the 40-column text screen. Each shows the row's",
            "// pixels from each sprite copy's own position with 3-cycle bus-stuffed",
            '// writes; A, X and Y must hold $FF (vcsLd?ForBusStuff2). A table gives',
            "// each store's pixel position in store order; a negative entry -1-x is a",
            '// store in this line for the next glyph line (its pixels come from there).', '']
    tabs, funcs, starts = [], [], []
    for ci, lines in enumerate(CYCLES):
        n = len(lines)
        drawn, st = run_cycle(lines, PARKED[ci] if PARKED else None)
        copies = copies_windows(drawn)
        if BALLS:
            # the ball's enable store: any time after last line's ball, before this one
            b = BALLS[ci]
            copies.append(dict(p='BL', x=b, line=0, start=68 + b, lo=68 + b + 1 - 228 * n, hi=68 + b))
        fixed = fixed_ops(lines)
        sol = place(copies, fixed, n)
        out, tables = emit(len(tabs), copies, fixed, sol, n)
        funcs += out; tabs += tables
        starts.append(st)
    nt = len(tabs)
    maxstores = max(len(t) for t in tabs)
    code.append(f'#define STORES40 {maxstores}')
    code.append(f'#define TEMPLATES40 {nt}')
    if MODE == 'frame':
        code.append('#define TEMPLATE_INDEX(line, parity) (parity)')
        s0 = [(starts[k][0][0], starts[k][1][0]) for k in range(2)]
        n0 = [(starts[k][0][1], starts[k][1][1]) for k in range(2)]
    else:
        code.append('#define TEMPLATE_INDEX(line, parity) (((line) + (parity)) & 1)')
        lines = CYCLES[0]
        st = starts[0]
        s0 = [(st[0][0], st[1][0])]
        n0 = [(st[0][1], st[1][1])]
        e = {}
        for p in (0, 1):
            d, eP, eN, pend = simulate(st[p][0], st[p][1], lines[0][p], st[p][2])
            e[p] = (eP, eN)
        s0.append((e[0][0], e[1][0])); n0.append((e[0][1], e[1][1]))
    code.append('static const int startPos40[2][2] = {' + ', '.join(f'{{{a}, {b}}}' for a, b in s0) + '}; // P0, P1 positions before the first line, per parity')
    code.append('static const int startNusiz40[2][2] = {' + ', '.join(f'{{{a}, {b}}}' for a, b in n0) + '};')
    if BALLS:
        code.append(f'#define BALL40 {BALL40} // a table entry BALL40 is the ball\'s enable store')
        code.append('static const int ballFrom40[TEMPLATES40] = {' + ', '.join(str(b) for b in ballFrom) + '}; // a ball from here is lit by its own line\'s store, one left of it by the line before\'s')
    code.append('static const int tables40[TEMPLATES40][STORES40] = {')
    for t in tabs:
        code.append('    {' + ', '.join(str(v) for v in list(t) + [0] * (maxstores - len(t))) + '},')
    code.append('};')
    code.append('')
    code += funcs
    code.append('static inline void templateLine(int t, const uint8_t *g) {')
    code.append('    switch (t) {')
    for t in range(nt):
        code.append(f'    case {t}: template{t}(g); break;')
    code.append('    }')
    code.append('}')
    # the contiguous covered span: text origin and column count
    cov = 0
    for ci, lines in enumerate(CYCLES):
        drawn, st = run_cycle(lines, PARKED[ci] if PARKED else None)
        for ln in drawn:
            for p in (0, 1):
                for x, _ in ln[p]:
                    for q in range(max(0, x), min(160, x + 8)): cov |= 1 << q
    # longest run of character columns whose 3 glyph pixels are covered, over
    # the 4 possible origins (the gap column before each glyph may be uncovered)
    best = (0, 0)
    for o in range(4):
        cur = 0
        for c in range((160 - o) // 4):
            x = o + 4 * c + 1
            if x + 2 < 160 and all((cov >> (x + k)) & 1 for k in range(3)):
                cur += 1
                if cur > best[0]: best = (cur, o + 4 * (c - cur + 1))
            else: cur = 0
    cols, origin = best
    open('../text40.inc', 'w').write('\n'.join(code) + '\n')
    open('../text40cols.h', 'w').write(f'// Generated by tools/gen40.py - do not edit\n#define COLS40 {cols}   // columns the templates cover contiguously\n#define ORIGIN40 {origin} // pixel of the first column\n')
    print(f'wrote ../text40.inc and ../text40cols.h: {cols} columns from pixel {origin}')

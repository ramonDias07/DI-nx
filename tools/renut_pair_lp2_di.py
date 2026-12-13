#!/usr/bin/env python3
"""di-nx (2026-12-10): pairs Lost Planet 2's placed Renut hook functions (XDK 2.0.9328, no LTCG) with Dead Island's
(XDK 2.0.20500, no LTCG), for tools/renut_hook_map_di.txt.

Seeds: tools/d3d_align.py's pairs (out/hooks/align_lp2_di_pairs.txt, ratio >= --seed). Then, repeatedly:
  * call propagation: for a paired (L, D), their direct callees in order; when both lists have the same length, the
    i-th callees pair if their shapes agree (token ratio >= 0.6) and neither is paired yet; the same for callers lists
    of length 1 each;
  * shape: an LP2 hook still unpaired takes the best DI function in the range when it is unique (best >= 0.85 and
    next <= best - 0.1).
Output: one line per LP2 hook: `LP2 DI method ratio next name|kat|handler`, and the unpaired ones with their top 3.

  python -I tools/renut_pair_lp2_di.py [--range 83130000:83168000] [--out out/hooks/pairs_lp2_di.txt]
"""
import argparse
import difflib
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import di_d3d_lib as L  # noqa: E402
from d3d_match import token  # noqa: E402

ROOT = L.ROOT


def toks(g, s, cap=800):
    return [token(w) for _, w in g.insns(s)[:cap]]


def ratio(a, b):
    if not a or not b or not (0.5 <= len(b) / len(a) <= 2.0):
        return 0.0
    return difflib.SequenceMatcher(None, a, b, autojunk=False).ratio()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--range', default='83130000:83168000')
    ap.add_argument('--lp2-range', default='826A0000:826C8000')
    ap.add_argument('--seed', type=float, default=0.95)
    ap.add_argument('--out', default=os.path.join(ROOT, 'out', 'hooks', 'pairs_lp2_di.txt'))
    a = ap.parse_args()
    lo, hi = (int(x, 16) for x in a.range.split(':'))
    llo, lhi = (int(x, 16) for x in a.lp2_range.split(':'))
    lp2, di = L.Game('lp2'), L.Game('di')
    names = {int(m.group(1), 16): m.group(2) for m in re.finditer(
        r'0x([0-9A-F]{8}) = \{ name = "([^"]+)" \}', open(os.path.join(ROOT, 'out', 'hooks', 'names_lp2.toml')).read())}
    dstarts = [s for s in di.starts if lo <= s < hi]
    T = {}

    def tk(g, s):
        k = (g.name, s)
        if k not in T:
            T[k] = toks(g, s)
        return T[k]

    pair, rpair, how = {}, {}, {}

    def add(l, d, m, r):
        if l in pair or d in rpair:
            return False
        pair[l], rpair[d], how[l] = d, l, (m, r)
        return True

    for line in open(os.path.join(ROOT, 'out', 'hooks', 'align_lp2_di_pairs.txt')):
        x, y, r = line.split()
        if float(r) >= a.seed:
            add(int(x[4:], 16), int(y[4:], 16), 'align', float(r))
    inl = lambda s: llo <= s < lhi
    ind = lambda s: lo <= s < hi
    changed = True
    while changed:
        changed = False
        for l, d in list(pair.items()):
            lc = [t for _, t, _ in lp2.calls(l) if inl(t)]
            dc = [t for _, t, _ in di.calls(d) if ind(t)]
            if len(lc) == len(dc):
                for x, y in zip(lc, dc):
                    if x not in pair and y not in rpair:
                        r = ratio(tk(lp2, x), tk(di, y))
                        if r >= 0.6 and add(x, y, 'callee of %08X' % l, r):
                            changed = True
            lr = sorted({s for s, _, _ in lp2.callers(l) if inl(s)})
            dr = sorted({s for s, _, _ in di.callers(d) if ind(s)})
            if len(lr) == len(dr) == 1 and lr[0] not in pair and dr[0] not in rpair:
                r = ratio(tk(lp2, lr[0]), tk(di, dr[0]))
                if r >= 0.6 and add(lr[0], dr[0], 'caller of %08X' % l, r):
                    changed = True
        for l in sorted(names):
            if l in pair:
                continue
            sc = sorted(((ratio(tk(lp2, l), tk(di, s)), s) for s in dstarts if s not in rpair), reverse=True)[:3]
            if sc and sc[0][0] >= 0.85 and (len(sc) < 2 or sc[1][0] <= sc[0][0] - 0.1):
                if add(l, sc[0][1], 'shape', sc[0][0]):
                    changed = True
    out = []
    for l in sorted(names):
        if l in pair:
            m, r = how[l]
            out.append('%08X %08X %-22s %.2f %s' % (l, pair[l], m.replace(' ', '_'), r, names[l]))
        else:
            sc = sorted(((ratio(tk(lp2, l), tk(di, s)), s) for s in dstarts), reverse=True)[:3]
            out.append('%08X ?        unpaired               ---- %s  top: %s' % (
                l, names[l], ' '.join('%08X/%.2f%s' % (s, r, '*' if s in rpair else '') for r, s in sc)))
    with open(a.out, 'w') as f:
        f.write('\n'.join(out) + '\n')
        f.write('# all pairs (also non-hook functions)\n')
        for l in sorted(pair):
            f.write('P %08X %08X %s %.2f\n' % (l, pair[l], how[l][0].replace(' ', '_'), how[l][1]))
    print(len([l for l in names if l in pair]), 'of', len(names), 'hooks paired;', len(pair), 'pairs in all')


if __name__ == '__main__':
    main()

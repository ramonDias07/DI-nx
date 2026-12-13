#!/usr/bin/env python3
"""di-nx (2026-12-10): for given Katamari hook addresses that LP3 placed (out/hooks/kat_lp3.txt), the LP3 function's
top 3 shape matches (token ratio) among Dead Island's D3D functions, with sizes, so the map can pick or reject them.
LP3 is D3D9LTCG (inlined callees), so a match here is a lead only.

  python -I tools/renut_lp3_shape_di.py KAT [KAT ...]
"""
import difflib
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import di_d3d_lib as L  # noqa: E402
from d3d_match import token  # noqa: E402

LO, HI = 0x83130000, 0x83168000


def toks(g, s):
    return [token(w) for _, w in g.insns(s)[:800]]


def main():
    lp3 = {}
    for line in open(os.path.join(L.ROOT, 'out', 'hooks', 'kat_lp3.txt'), encoding='utf-8'):
        f = line.split()
        if len(f) >= 3 and f[0] != 'RAW':
            lp3.setdefault(f[0].upper(), (f[1], f[2]))
    g3, di = L.Game('lp3'), L.Game('di')
    cands = [s for s in di.starts if LO <= s < HI]
    ct = {s: toks(di, s) for s in cands}
    for kat in sys.argv[1:]:
        kat = kat.upper()
        if kat not in lp3:
            print('%s: LP3 has no address' % kat)
            continue
        a, name = lp3[kat]
        t = toks(g3, int(a, 16))
        res = []
        for s, b in ct.items():
            if b and 0.5 <= len(b) / len(t) <= 2.0:
                res.append((difflib.SequenceMatcher(None, t, b, autojunk=False).ratio(), s, len(b)))
        res.sort(reverse=True)
        print('%s %s LP3 %s (%d insns): %s' % (kat, name, a, len(t),
              ', '.join('%08X/%.2f/%d' % (s, r, n) for r, s, n in res[:3])))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""di-nx (2026-12-10): Dead Island's D3D-library functions (0x83138000-0x83160000) that no LP2 pair or state table row
names yet, with size, callers (game = outside the library) and callees (named when paired), for finding the hooks LP2
lacks by hand.

  python -I tools/renut_unnamed_di.py > out/hooks/unnamed_di.txt
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import di_d3d_lib as L  # noqa: E402

LO, HI = 0x83138000, 0x83160000


def main():
    di = L.Game('di')
    names = {}
    for line in open(os.path.join(L.ROOT, 'out', 'hooks', 'pairs_lp2_di.txt')):
        f = line.split()
        if len(f) >= 5 and not line.startswith('P ') and '|' in f[4]:
            try:
                names[int(f[1], 16)] = f[4].split('|')[0]
            except ValueError:
                pass
    for kind, (a, n) in (('RS', (0x832EBB88, 101)), ('SS', (0x832EC048, 20))):
        for i in range(n):
            g, s, _ = struct.unpack_from('>III', di.data, a - L.BASE + 12 * i)
            names.setdefault(g, '%s%d_get' % (kind, i))
            names.setdefault(s, '%s%d_set' % (kind, i))
    for s in di.starts:
        if not LO <= s < HI or s in names:
            continue
        cs = di.callers(s)
        game = sum(1 for c in cs if not LO <= c[0] < HI)
        callees = []
        for c in di.calls(s):
            t = c[1]
            callees.append(names.get(t) or di.imports.get(t) or '%08X' % t)
        print('%08X n=%-4d callers=%d game=%d -> %s' % (s, len(di.insns(s)), len(cs), game, ' '.join(callees)[:200]))


if __name__ == '__main__':
    main()

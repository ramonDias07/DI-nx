#!/usr/bin/env python3
"""di-nx (2026-12-10): Dead Island's render / sampler state tables (read by D3D_InitializeApiState 0x831538F8:
render 0x832EBB88 x101, sampler 0x832EC048 x20, records {getter, setter, default}) against Lost Planet 2's (0x8364E6E0 /
0x8364EBA0, the same counts), and the state hooks' leads (xdk_sigmatch union, the LP2 alignment) against the table rows.

  python -I tools/renut_state_check_di.py
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import di_d3d_lib as L  # noqa: E402

ROOT = L.ROOT
DI_T = {'Render': (0x832EBB88, 101), 'Sampler': (0x832EC048, 20)}
LP2_T = {'Render': (0x8364E6E0, 101), 'Sampler': (0x8364EBA0, 20)}


def table(g, addr, n):
    return [struct.unpack_from('>III', g.data, addr - L.BASE + 12 * i) for i in range(n)]


def main():
    di, lp2 = L.Game('di'), L.Game('lp2')
    bad = 0
    rows = {}
    for kind in ('Render', 'Sampler'):
        d = table(di, *DI_T[kind])
        l = table(lp2, *LP2_T[kind])
        for i, ((dg, ds, dd), (lg, ls, ld)) in enumerate(zip(d, l)):
            rows[(kind, i)] = (dg, ds)
            notes = []
            if dd != ld:
                notes.append('default DI %08X LP2 %08X' % (dd, ld))
            for v in (dg, ds):
                if v not in di.startset:
                    notes.append('%08X not a DI function start' % v)
            if notes:
                bad += 1
                print('%s %d: %s' % (kind, i, '; '.join(notes)))
    # the LP2 alignment's pairs and the union's leads, against the rows
    pairs = {}
    for line in open(os.path.join(ROOT, 'out', 'hooks', 'pairs_lp2_di.txt')):
        if line.startswith('P '):
            _, l, d, _, _ = line.split()
            pairs[int(l, 16)] = int(d, 16)
    lt = {k: table(lp2, *LP2_T[k]) for k in LP2_T}
    disagree = 0
    for kind in ('Render', 'Sampler'):
        for i, (lg, ls, _) in enumerate(lt[kind]):
            dg, ds = rows[(kind, i)]
            for what, lv, dv in (('get', lg, dg), ('set', ls, ds)):
                p = pairs.get(lv)
                if p is not None and p != dv:
                    disagree += 1
                    print('%s %d %s: LP2 %08X aligned to %08X, DI table %08X' % (kind, i, what, lv, p, dv))
    # union leads by name: D3DDevice_{Get,Set}{Render,Sampler}State_<Name>; the name -> index from LP2's hook sources
    idx = {}
    for line in open(os.path.join(ROOT, 'out', 'hooks', 'kat_lp2.txt')):
        f = line.split()
        if len(f) >= 4:
            m = re.match(r'(Set|Get)(Render|Sampler)StateHook<(\d+)>', f[3])
            if m:
                idx[f[2]] = (m.group(2), int(m.group(3)), m.group(1).lower())
    ok = wrong = 0
    for line in open(os.path.join(ROOT, 'out', 'hooks', 'union.txt')):
        f = line.split()
        if len(f) < 3 or f[0] not in idx:
            continue
        kind, i, what = idx[f[0]]
        dg, ds = rows[(kind, i)]
        want = dg if what == 'get' else ds
        if int(f[1], 16) == want:
            ok += 1
        else:
            wrong += 1
            print('union lead wrong: %s %s (%s) table %s %d %s = %08X' % (f[0], f[1], f[2], kind, i, what, want))
    print('rows with notes: %d; LP2-alignment disagreements: %d; union state leads right %d, wrong %d' % (
        bad, disagree, ok, wrong))


if __name__ == '__main__':
    main()

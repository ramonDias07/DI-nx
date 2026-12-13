#!/usr/bin/env python3
"""di-nx (2026-12-10): draft of tools/renut_hook_map_di.txt: every non-state hook line of the base's hook sources
(Katamari's addresses), with LP2's hand map entry (tools/renut_hook_map_lp2.txt of lp2-nx), LP2 -> DI pair
(out/hooks/pairs_lp2_di.txt), LP3's placed address (out/hooks/kat_lp3.txt) and the xdk_sigmatch union lead by name
(out/hooks/union.txt). Only a worksheet: the map itself is written by hand from it.

  python -I tools/renut_hook_map_di_draft.py > out/hooks/map_draft.txt
"""
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOOKS = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu', 'd3d', 'hooks')
LP2MAP = r'..\lp2-nx\tools\renut_hook_map_lp2.txt'
LINE = re.compile(r'^\s*BANJO_RENUT_(UNHOOKED_)?(HOOK|HOOK_SHARED|HOOK_RAW|HOOK_RAW_SHARED)\(sub_([0-9A-F]{8})([,)])\s*([\w<>:]*)\)?;?\s*(?://\s*(\S+))?')


def main():
    lp2 = {}
    for line in open(LP2MAP, encoding='utf-8'):
        if line.strip() and not line.startswith('#'):
            k, v, why = line.rstrip().split(None, 2)
            lp2[k] = (v, why)
    pairs, hookpair = {}, {}
    for line in open(os.path.join(ROOT, 'out', 'hooks', 'pairs_lp2_di.txt')):
        if line.startswith('P '):
            _, l, d, m, r = line.split()
            pairs[l] = (d, m, r)
    lp3 = {}
    for line in open(os.path.join(ROOT, 'out', 'hooks', 'kat_lp3.txt'), encoding='utf-8'):
        f = line.split()
        if len(f) >= 2 and f[0] != 'RAW':
            lp3.setdefault(f[0], f[1])
    union = {}
    for line in open(os.path.join(ROOT, 'out', 'hooks', 'union.txt')):
        f = line.split()
        if len(f) >= 2:
            union[f[0]] = ' '.join(f[1:])
    for name in sorted(os.listdir(HOOKS)):
        if not name.endswith('.cpp'):
            continue
        for line in open(os.path.join(HOOKS, name), encoding='utf-8', errors='replace'):
            m = LINE.match(line)
            if not m or 'StateHook<' in line:
                continue
            un, kind, kat, _, handler, cname = m.groups()
            v, why = lp2.get(kat, ('?', 'not in LP2 map'))
            d = pairs.get(v, ('?', '', ''))
            print('%s %-8s %-28s %-48s LP2=%-8s DI=%-8s %-20s %-4s LP3=%-8s U=%s | %s' % (
                kat, 'UN' if un else 'ON', kind, (cname or '') + ' ' + handler, v, d[0], d[1], d[2], lp3.get(kat, '-'),
                union.get(cname or '', '-'), why[:90]))


if __name__ == '__main__':
    main()

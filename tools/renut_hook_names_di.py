#!/usr/bin/env python3
"""di-nx (2026-12-10): the reference ports' placed Renut hooks as a names toml for tools/d3d_align.py, and the
Katamari -> reference address table, read from their remapped hook sources.

  python -I tools/renut_hook_names_di.py lp2|lp3 OUT.toml OUT_kat.txt

A line `BANJO_RENUT_HOOK(sub_REF, Handler);  // Name ... // lp2-nx: Katamari sub_KAT, ...` (or lp3-nx) gives
`0xREF = { name = "Name|KAT" }`. Raw hooks (`BANJO_RENUT_HOOK_RAW(sub_REF)`) are listed with their comment name when it
has one. OUT_kat.txt: `KAT REF Name Handler` per placed hook.
"""
import os
import re
import sys

GAMES = {
    'lp2': (r'..\lp2-nx', 'lp2-nx'),
    'lp3': (r'..\lp3-nx', 'lp3-nx'),
}
LINE = re.compile(r'^\s*BANJO_RENUT_(HOOK|HOOK_SHARED)\(sub_([0-9A-F]{8}),\s*([\w<>:]+)\);\s*//\s*(\S+)(.*)$')
RAW = re.compile(r'^\s*BANJO_RENUT_HOOK_RAW(?:_SHARED)?\(sub_([0-9A-F]{8})\)\s*\{?\s*(?://\s*(.*))?$')


def main():
    root, tag = GAMES[sys.argv[1]]
    hooks = os.path.join(root, 'app', 'src', 'renut_engine', 'gpu', 'd3d', 'hooks')
    names, kat = {}, []
    for f in sorted(os.listdir(hooks)):
        if not f.endswith('.cpp'):
            continue
        for line in open(os.path.join(hooks, f), encoding='utf-8', errors='replace'):
            m = LINE.match(line)
            if m:
                _, ref, handler, name, rest = m.groups()
                k = re.search(tag + r': Katamari sub_([0-9A-F]{8})', rest)
                ka = k.group(1) if k else '-'
                names[ref] = '%s|%s|%s' % (name, ka, handler)
                kat.append('%s %s %s %s' % (ka, ref, name, handler))
                continue
            m = RAW.match(line)
            if m:
                names.setdefault(m.group(1), 'RAW:%s' % ((m.group(2) or '').strip()[:60].replace('"', "'")))
                kat.append('RAW %s %s -' % (m.group(1), (m.group(2) or '').strip()[:60]))
    with open(sys.argv[2], 'w', encoding='utf-8') as o:
        for ref in sorted(names):
            o.write('0x%s = { name = "%s" }\n' % (ref, names[ref]))
    with open(sys.argv[3], 'w', encoding='utf-8') as o:
        o.write('\n'.join(kat) + '\n')
    print(len(names), 'names')


if __name__ == '__main__':
    main()

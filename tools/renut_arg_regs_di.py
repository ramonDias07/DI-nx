#!/usr/bin/env python3
"""di-nx (2026-12-10): the argument registers each hooked Direct3D function reads at entry, in Lost Planet 2's tree
(XDK 9328, whose hook signatures lp2-nx checked against Katamari's) and in Dead Island's (XDK 20500), side by side.
tools/arg_regs_compare.py does this against Katamari's own tree, which is not on this machine; this keeps its
entry_reads() (r3-r10 / f1-f13 read before written, up to the first call / return / unconditional branch) and only
reads the functions it needs from the two generated trees (a streaming pass, no load_tree).

Pairs: tools/renut_hook_map_di.txt (DI) with lp2-nx tools/renut_hook_map_lp2.txt (LP2) by the Katamari address; the
state hooks by table row (DI 0x832EBB88 / 0x832EC048, LP2 0x8364E6E0 / 0x8364EBA0). A hook with no LP2 counterpart is
listed with DI's reads only. Output: out/hooks/arg_regs_di.txt.

  python -I tools/renut_arg_regs_di.py
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from arg_regs_compare import entry_reads  # noqa: E402
import reg_liveness as rl  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LP2 = r'..\lp2-nx'
FUNC = re.compile(r'^DEFINE_REX_FUNC\((sub_[0-9A-F]{8})\)')
COMMENT = re.compile(r'^\t// (\S.*)$')
HOOKS = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu', 'd3d', 'hooks')
STATE = re.compile(r'BANJO_RENUT_(?:UNHOOKED_)?HOOK\w*\(sub_([0-9A-F]{8}),\s*(Set|Get)(Render|Sampler)StateHook<(\d+)>')
NAMED = re.compile(r'BANJO_RENUT_(?:UNHOOKED_)?HOOK\w*\(sub_([0-9A-F]{8}),\s*([\w:]+)\);\s*//\s*(\S+)')


def read_map(path):
    out = {}
    for line in open(path, encoding='utf-8-sig'):
        if line.strip() and not line.startswith('#'):
            k, v, why = line.rstrip().split(None, 2)
            h = why.split()[0][1:] if why.startswith('=') else None
            out[k.upper()] = (None if v == '-' else v.upper(), h)
    return out


def tables(image, render, sampler):
    d = open(image, 'rb').read()
    t = {}
    for kind, addr, n in (('Render', render, 101), ('Sampler', sampler, 20)):
        t[kind] = [struct.unpack_from('>III', d, addr - 0x82000000 + 12 * i) for i in range(n)]
    return t


def stream(gen, want):
    out = {}
    for name in os.listdir(gen):
        if 'recomp' not in name or not name.endswith('.cpp'):
            continue
        cur, ins = None, None
        for line in open(os.path.join(gen, name), errors='replace'):
            if cur is None:
                if line.startswith('DEFINE_REX_FUNC('):
                    m = FUNC.match(line)
                    if m and m.group(1)[4:] in want:
                        cur, ins = m.group(1)[4:], []
                continue
            if line.startswith('}'):
                out[cur] = ins
                cur = None
                continue
            m = COMMENT.match(line)
            if m:
                t = m.group(1).strip()
                if not t.startswith(('PPC_', '0x', 'ERROR')):
                    ins.append(t)
    return out


def main():
    di_map = read_map(os.path.join(ROOT, 'tools', 'renut_hook_map_di.txt'))
    lp2_map = read_map(os.path.join(LP2, 'tools', 'renut_hook_map_lp2.txt'))
    dt = tables(os.path.join(ROOT, 'out', 'renut_image.bin'), 0x832EBB88, 0x832EC048)
    lt = tables(os.path.join(LP2, 'out', 'renut_image.bin'), 0x8364E6E0, 0x8364EBA0)
    rows = []  # (kat, name, handler, di, lp2)
    for fn in sorted(os.listdir(HOOKS)):
        if not fn.endswith('.cpp'):
            continue
        for line in open(os.path.join(HOOKS, fn), encoding='utf-8', errors='replace'):
            s = STATE.search(line)
            if s:
                kat, gs, kind, idx = s.group(1), s.group(2), s.group(3), int(s.group(4))
                col = 1 if gs == 'Set' else 0
                rows.append((kat, '%s%sState<%d>' % (gs, kind, idx), 'StateHook', '%08X' % dt[kind][idx][col],
                             '%08X' % lt[kind][idx][col]))
                continue
            n = NAMED.search(line)
            if n and n.group(1) in di_map and di_map[n.group(1)][0]:
                kat = n.group(1)
                di, h = di_map[kat]
                lp2 = lp2_map.get(kat, (None, None))[0]
                rows.append((kat, n.group(3), h or n.group(2), di, lp2))
    D = stream(os.path.join(ROOT, 'app', 'generated'), {r[3] for r in rows})
    L = stream(os.path.join(LP2, 'app', 'generated'), {r[4] for r in rows if r[4]})
    same = diff = alone = 0
    out = []
    for kat, name, h, di, lp2 in rows:
        rd = rl.reg_names(entry_reads(D[di])) if di in D else ['?']
        if lp2 and lp2 in L:
            rp = rl.reg_names(entry_reads(L[lp2]))
            if rp == rd:
                same += 1
                continue
            diff += 1
            out.append('DIFF  %-44s kat %s DI %s LP2 %s  handler %s: LP2 %s | DI %s' % (
                name, kat, di, lp2, h, ' '.join(rp) or '-', ' '.join(rd) or '-'))
        else:
            alone += 1
            out.append('DI    %-44s kat %s DI %s (no LP2)  handler %s: DI %s' % (name, kat, di, h, ' '.join(rd) or '-'))
    path = os.path.join(ROOT, 'out', 'hooks', 'arg_regs_di.txt')
    with open(path, 'w', encoding='utf-8') as f:
        f.write('# %d the same as LP2, %d different, %d without an LP2 counterpart\n' % (same, diff, alone))
        f.write('\n'.join(out) + '\n')
    print('same %d, diff %d, DI-only %d -> %s' % (same, diff, alone, path))


if __name__ == '__main__':
    main()

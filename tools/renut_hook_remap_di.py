#!/usr/bin/env python3
"""di-nx (2026-12-10): moves Renut's hook table (app/src/renut_engine/gpu/d3d/hooks/*.cpp, at Beautiful Katamari's
addresses) to Dead Island's functions (XDK 2.0.20500). Adapted copy of lp2-nx tools/renut_hook_remap_lp2.py; the state
tables are read from out/renut_image.bin with struct (DI has no d3d_anchor.py). Sources, in this order:
  1. tools/renut_hook_map_di.txt: `<hook line's address> <DI address or -> <evidence>` (`=Handler` at the start of the
     evidence swaps the handler; `-` leaves the hook off);
  2. the state tables of the image: SetRenderStateHook<N> / GetRenderStateHook<N> / SetSamplerStateHook<N> /
     GetSamplerStateHook<N> take row N's setter / getter (records {getter, setter, default}).
A hook line no source places becomes BANJO_RENUT_UNHOOKED_HOOK(...) (compiled, registers nothing). Two hooks may not
share a DI address: the second stays unhooked. Lines already carrying `di-nx:` are skipped.

  python -I tools/renut_hook_remap_di.py [--dry-run]
Writes out/hooks/di_remap_report.txt.
"""
import argparse
import os
import re
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOOKS = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu', 'd3d', 'hooks')
IMAGE, BASE = os.path.join(ROOT, 'out', 'renut_image.bin'), 0x82000000
RENDER_TABLE, RENDER_N = 0x832EBB88, 101
SAMPLER_TABLE, SAMPLER_N = 0x832EC048, 20
LINE = re.compile(r'^(\s*)BANJO_RENUT_(UNHOOKED_)?(HOOK|HOOK_SHARED|HOOK_RAW|HOOK_RAW_SHARED)\(sub_([0-9A-F]{8})([,)])(.*)$')
STATE = re.compile(r'^\s*(Set|Get)(Render|Sampler)StateHook<(\d+)>')


def load_map():
    out = {}
    with open(os.path.join(ROOT, 'tools', 'renut_hook_map_di.txt'), encoding='utf-8') as f:
        for line in f:
            if not line.strip() or line.startswith('#'):
                continue
            kat, di, why = line.rstrip('\r\n').split(None, 2)
            handler = None
            if why.startswith('='):
                handler, why = why[1:].split(None, 1)
            out[kat.upper()] = (None if di == '-' else di.upper(), why.strip(), handler)
    return out


def table(data, addr, n):
    return [struct.unpack_from('>III', data, addr - BASE + 12 * i) for i in range(n)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dry-run', action='store_true')
    a = ap.parse_args()
    hand = load_map()
    data = open(IMAGE, 'rb').read()
    tables = {'Render': table(data, RENDER_TABLE, RENDER_N), 'Sampler': table(data, SAMPLER_TABLE, SAMPLER_N)}
    used = {}
    counts = {'hand': 0, 'state': 0, 'unhooked': 0}
    report = []
    for name in sorted(os.listdir(HOOKS)):
        if not name.endswith('.cpp'):
            continue
        path = os.path.join(HOOKS, name)
        text = open(path, encoding='utf-8', newline='').read()
        nl = '\r\n' if '\r\n' in text else '\n'
        lines = text.split(nl)
        changed = False
        for k, line in enumerate(lines):
            m = LINE.match(line)
            if not m or 'di-nx:' in line:
                continue
            indent, un, kind, kat, sep, rest = m.groups()
            handler_text = rest.lstrip()
            target, why, handler, src = None, None, None, None
            sm = STATE.match(handler_text)
            if kat in hand:
                target, why, handler = hand[kat]
                src = 'hand'
            elif sm:
                gs, ks, idx = sm.group(1), sm.group(2), int(sm.group(3))
                rows = tables[ks]
                if idx < len(rows):
                    getter, setter, _ = rows[idx]
                    target = '%08X' % (setter if gs == 'Set' else getter)
                    why = '%s state %d %sTER (state table of the image)' % (ks.lower(), idx, gs.upper())
                    src = 'state'
                else:
                    why = 'state index past the table'
            else:
                why = 'no source'
            if target and target in used:
                why = '%s already taken by %s' % (target, used[target])
                target = None
            if target and kind in ('HOOK_RAW', 'HOOK_RAW_SHARED'):
                why, target = 'raw hook not ported', None
            if target:
                used[target] = kat
                counts[src] += 1
                new_rest = rest
                if handler:
                    new_rest = re.sub(r'^(\s*)[\w<>:]+', lambda mm: mm.group(1) + handler, rest, count=1)
                new = '%sBANJO_RENUT_HOOK(sub_%s%s%s' % (indent, target, sep, new_rest)
                new += '  // di-nx: Katamari sub_%s, %s' % (kat, why)
            else:
                counts['unhooked'] += 1
                base = 'HOOK_RAW' if kind.startswith('HOOK_RAW') else 'HOOK'
                new = '%sBANJO_RENUT_UNHOOKED_%s(sub_%s%s%s' % (indent, base, kat, sep, rest)
                new += '  // di-nx: not hooked (%s)' % why
            report.append('%-14s %s -> %-9s %s' % (name, kat, target or '-', why))
            if new != line:
                lines[k] = new
                changed = True
        if changed and not a.dry_run:
            open(path, 'w', encoding='utf-8', newline='').write(nl.join(lines))
    outdir = os.path.join(ROOT, 'out', 'hooks')
    os.makedirs(outdir, exist_ok=True)
    open(os.path.join(outdir, 'di_remap_report.txt'), 'w').write('\n'.join(report) + '\n')
    print(counts, '(dry run)' if a.dry_run else '')


if __name__ == '__main__':
    main()

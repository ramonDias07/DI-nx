#!/usr/bin/env python3
"""di-nx (2026-12-10): Renut's Direct3D device offsets and guest data addresses, from Beautiful Katamari's layout (XDK
2.0.5632, what the base's code carries) to Dead Island's (XDK 2.0.20500, D3D9 without LTCG). Adapted copy of
lp2-nx tools/renut_device_offsets_lp2.py.

Every literal of the base is annotated `katamari-nx: X->Y`, X being Nights & Bubbles' value (XDK 2.0.7978) and Y the one
the code now holds. DI's value is computed from X in two steps:
  * N&B -> LP2 (XDK 9328): LP2's proven bands (LP2_BANDS / LP2_UNPROVED, copied from renut_device_offsets_lp2.py).
  * LP2 -> DI: DI_BANDS below, from field votes over the 448 LP2/DI function pairs (tools/renut_field_votes_lp2_di.py ->
    out/hooks/field_votes_lp2_di.txt). Checked by hand: device allocation CreateDevice 831431F4 li r3,24448 (0x5F80 =
    LP2 0x5F00 + 128); SetVertexDeclaration 83148878 stw r4,12120 (0x2F58 = LP2 0x2ED8 + 128); D3D_SetViewport
    8313FB38 viewport 12896..12920 (LP2 826ACF88 12824..12848, +72); build qword std at 11008 (LP2 10880, +128).
  * guest data (X >= 0x10000): the DATA table, each address read in this image (evidence beside it).
The literal Y is rewritten (keeping its spelling) and `(di: Y->D)` is appended; lines already carrying `di:` are skipped.
Literals with no mapping are listed. --report prints every literal with its LP2/DI values and whether a vote hit the
exact LP2 offset (else the value is band-interpolated, unproved for that field).

  python -I tools/renut_device_offsets_di.py --dry-run [--report]
"""
import argparse
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GPU = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu')
VOTES = os.path.join(ROOT, 'out', 'hooks', 'field_votes_lp2_di.txt')

# N&B -> LP2 (lp2-nx, proved there).
LP2_BANDS = [
    (0x0000, 0x2B00, 0),
    (0x2E00, 0x3390, 168),
    (0x3390, 0x33B8, 176),
    (0x33C8, 0x33D0, 180),
    (0x3440, 0x3448, 204),
    (0x34CC, 0x5B58, 208),
    (0x5D90, 0x6000, 212),
]
LP2_UNPROVED = {0x3484: 0x3484 + 208, 0x34C0: 0x34C0 + 208, 0x34C4: 0x34C4 + 208, 0x34C8: 0x34C8 + 208,
                0x5E00: 0x5F00}

# LP2 -> DI, on LP2 offsets (lo inclusive, hi exclusive). Gaps = no vote: literals there stay unmapped (listed).
DI_BANDS = [
    (0x0000, 0x2A60, 0),     # 0x2901-0x2A5C: 255 votes, 34 offsets, all +0
    (0x2A80, 0x2F5C, 128),   # 0x2A80-0x2F2C: 259 votes; 0x2F58 (declaration) checked by hand
    # 0x2F5C-0x3000: shuffled (+102 on halfwords 0x2F5E/0x2F78, +76 on 0x2FAC-0x2FB8): no band
    (0x2FAC, 0x2FBC, 76),    # 8 votes, 4 offsets (render-state-ish arrays read by 8313E448..8313E6A0)
    (0x3000, 0x3460, 72),    # 0x300A-0x3430: 207 votes; viewport checked by hand
    (0x3460, 0x359C, 64),    # 37 votes, 9 offsets (fence/ring: 8314A0D0, 8314A3E8, 83146BC0)
    (0x359C, 0x3B70, 68),    # 0x359C-0x3B6C: 140 votes, 36 offsets
    (0x4180, 0x4230, 72),    # 32 votes, 5 offsets
    (0x54EC, 0x5604, 72),    # 161 votes, 39 offsets
    (0x5C00, 0x5E94, 72),    # 41 votes, 10 offsets
]
DI_EXACT = {
    0x5F00: 0x5F80,   # device allocation: CreateDevice 831431F4 li r3,24448
    # The four sampler byte arrays (u8[26]) were re-laid in 20500 (checked by hand):
    12100: 10864,     # MaxAnisotropy: GetSamplerState_MaxAnisotropy 8313EF18 lbz r3,10864; MinFilter 8313EA68 lbz 10864
    12126: 12228,     # MaxMipLevel: SetSamplerState_MaxMipLevel 8313F070 stb r5,12228; SetTexture 83142610 lbz 12228
    12152: 12254,     # MinMipLevel: SetSamplerState_MinMipLevel 8313F0F0 / SetTexture 83142610 lbz 12254
    12178: 10890,     # ZFilter: 8313EA68 / 8313EB68 lbz 10890 (14 votes)
}

DATA = {
    0x82DA3478: 0x832EC190,  # build qword: ld in 83154060, std to device+11008 (LP2 0x8364ECE8 -> +10880)
    0x820007F8: 0x820005D8,  # VdGlobalDevice import slot (FFCAE000); 0x820005DC is VdGlobalXamDevice (type-2 process)
    0x82001744: 0x82047F34,  # full viewport {0,0,0xFFFF,0xFFFF,0.0,1.0}: SetSurfaceInfo 8313FE40 @8313FEA0
    0x82DA3778: 0x8333C738,  # no-large-pages flag: read by the MmAllocatePhysicalMemoryEx callers 83028828/830288B0
    0x82005200: 0x82047FB8,  # GPU format table: 128 bytes identical to LP2 0x820242E8; 13 D3D references
    0x82E108A0: 0x8334C68C,  # HiZ owner word: CreateSurface 831423B0 reads/stores, Resource_Destroy 83146F28 stores
    0x82D8A948: 0x832EBB88,  # render state table (x101), read by InitializeApiState 831538F8
    0x82D8AE28: 0x832EC048,  # sampler state table (x20), same
    0x82161B30: 0x82048098,  # D3DCAPS9: GetDeviceCaps 83143478 memcpy 304 bytes
}

ONE = re.compile(r'(0x[0-9A-Fa-f]+|\d+)->(0x[0-9A-Fa-f]+|\d+)')
KN = re.compile(r'katamari-nx: ?((?:(?:0x[0-9A-Fa-f]+|\d+)->(?:0x[0-9A-Fa-f]+|\d+)(?:, ?)?)+)')


def lp2_of(x):
    if x in LP2_UNPROVED:
        return LP2_UNPROVED[x], 'lp2-unproved'
    for lo, hi, delta in LP2_BANDS:
        if lo <= x < hi:
            return x + delta, 'lp2'
    return None, 'no lp2 band'


def di_of(x):
    """-> (DI value or None, LP2 value or None, note)"""
    if x >= 0x10000:
        return DATA.get(x), None, 'data'
    l, note = lp2_of(x)
    if l is None:
        return None, None, note
    if l in DI_EXACT:
        return DI_EXACT[l], l, note + '+exact'
    for lo, hi, delta in DI_BANDS:
        if lo <= l < hi:
            return l + delta, l, note
    return None, l, note + ', no DI band'


def load_votes():
    v = {}
    if os.path.exists(VOTES):
        for line in open(VOTES, encoding='utf-8'):
            m = re.match(r'\s*(\d+) 0x\w+ -> \s*(\d+) 0x\w+\s+d=[+-]\d+\s+(\d+)/(\d+)', line)
            if m:
                v[int(m.group(1))] = (int(m.group(2)), int(m.group(3)), int(m.group(4)))
    return v


def respell(old, new):
    return ('0x%X' % new) if old.lower().startswith('0x') else str(new)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dry-run', action='store_true')
    ap.add_argument('--report', action='store_true')
    a = ap.parse_args()
    votes = load_votes()
    changed = 0
    missing = []
    seen = {}
    for d, _, fs in os.walk(GPU):
        for f in sorted(fs):
            if not f.endswith(('.cpp', '.h', '.inc')):
                continue
            p = os.path.join(d, f)
            t = open(p, encoding='utf-8', errors='surrogateescape', newline='').read()
            lines = t.split('\n')
            dirty = False
            for i, line in enumerate(lines):
                if 'di:' in line:
                    continue
                code, sep, comment = line.partition('//')
                m = KN.search(comment)
                if not m:
                    continue
                notes = []
                for xs, ys in ONE.findall(m.group(1)):
                    x = int(xs, 0)
                    new, l, note = di_of(x)
                    if new is None:
                        missing.append('%s:%d: %s->%s (%s%s)' % (os.path.relpath(p, GPU), i + 1, xs, ys, note,
                                                                 '' if l is None else ', LP2 %d' % l))
                        continue
                    seen[x] = (new, l, note)
                    if new == int(ys, 0):
                        continue
                    rx = re.compile(r'(?<![0-9A-Za-z_.])' + re.escape(ys) + r'(?:[uU])?(?![0-9A-Za-z_.])')
                    if rx.search(code):
                        code = rx.sub(respell(ys, new), code, count=1)
                        notes.append('%s->%s' % (ys, respell(ys, new)))
                if notes:
                    cr = '\r' if line.endswith('\r') else ''
                    lines[i] = code + sep + comment.rstrip('\r') + ' (di: ' + ', '.join(notes) + ')' + cr
                    dirty = True
                    changed += 1
            if dirty and not a.dry_run:
                open(p, 'w', encoding='utf-8', errors='surrogateescape', newline='').write('\n'.join(lines))
    print('%d lines %s; %d N&B values mapped; %d literals with no mapping' % (
        changed, 'would be rewritten' if a.dry_run else 'rewritten', len(seen), len(missing)))
    print('\n'.join(missing))
    if a.report:
        print('\n# N&B -> LP2 -> DI  [vote on the exact LP2 offset: DI winner n/total | band]')
        for x in sorted(seen):
            new, l, note = seen[x]
            if l is None:
                print('0x%08X -> 0x%08X  data' % (x, new))
                continue
            v = votes.get(l)
            if v:
                ev = 'vote %d %d/%d%s' % (v[0], v[1], v[2], '' if v[0] == new else '  DISAGREES')
            else:
                ev = 'band only (unproved field)'
            print('%5d 0x%04X -> LP2 %5d -> DI %5d 0x%04X  %s  [%s]' % (x, x, l, new, new, ev, note))


if __name__ == '__main__':
    main()

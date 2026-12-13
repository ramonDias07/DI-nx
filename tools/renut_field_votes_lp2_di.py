#!/usr/bin/env python3
"""di-nx (2026-12-10): device field votes LP2 (XDK 2.0.9328) -> Dead Island (XDK 2.0.20500), straight from the two
images. For every LP2/DI function pair in out/hooks/pairs_lp2_di.txt (the `P` lines), the instruction streams are aligned
with the displacement masked out (difflib on opcode + registers); every aligned D-form load/store/addi whose displacement
differs, or is >= 0x2000, gives a vote LP2 d -> DI d. Output: out/hooks/field_votes_lp2_di.txt (per LP2 offset: the
DI offsets voted and the count) and a band summary (runs of offsets with the same delta).

  python -I tools/renut_field_votes_lp2_di.py
"""
import collections
import difflib
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import di_d3d_lib as L  # noqa: E402

DFORM = {32: 'lwz', 33: 'lwzu', 34: 'lbz', 36: 'stw', 37: 'stwu', 38: 'stb', 40: 'lhz', 42: 'lha', 44: 'sth',
         48: 'lfs', 50: 'lfd', 52: 'stfs', 54: 'stfd', 14: 'addi', 58: 'ld', 62: 'std'}
LO, HI = 0x2000, 0x6400


def disp(w):
    op = w >> 26
    d = w & 0xFFFF
    if op in (58, 62):
        d &= 0xFFFC
    return op, d


def mask(w):
    op = w >> 26
    if op in DFORM:
        return w & 0xFFFF0000 | ((w & 3) if op in (58, 62) else 0)
    if op in (16, 18):  # branches: drop the target
        return w & 0xFC000003
    return w


def main():
    lp2, di = L.Game('lp2'), L.Game('di')
    pairs = []
    for line in open(os.path.join(L.ROOT, 'out', 'hooks', 'pairs_lp2_di.txt')):
        f = line.split()
        if line.startswith('P ') and len(f) >= 3:
            try:
                pairs.append((int(f[1], 16), int(f[2], 16)))
            except ValueError:
                pass
    votes = collections.defaultdict(collections.Counter)
    where = collections.defaultdict(set)
    for la, da in pairs:
        a, b = lp2.insns(la), di.insns(da)
        if not a or not b:
            continue
        sm = difflib.SequenceMatcher(None, [mask(w) for _, w in a], [mask(w) for _, w in b], autojunk=False)
        for blk in sm.get_matching_blocks():
            for k in range(blk.size):
                wa, wb = a[blk.a + k][1], b[blk.b + k][1]
                op, d1 = disp(wa)
                _, d2 = disp(wb)
                if op not in DFORM or d1 >= 0x8000 or d2 >= 0x8000:
                    continue
                if LO <= d1 < HI or LO <= d2 < HI:
                    votes[d1][d2] += 1
                    where[(d1, d2)].add('%08X' % da)
    out = os.path.join(L.ROOT, 'out', 'hooks', 'field_votes_lp2_di.txt')
    rows = []
    with open(out, 'w', encoding='utf-8') as fo:
        fo.write('# LP2 offset -> DI offset votes (count) [DI functions]\n')
        for d1 in sorted(votes):
            c = votes[d1]
            best, n = c.most_common(1)[0]
            tot = sum(c.values())
            rows.append((d1, best, n, tot))
            alt = ' '.join('%d:%d' % (k, v) for k, v in c.most_common()[1:4])
            fo.write('%5d 0x%04X -> %5d 0x%04X  d=%+d  %d/%d %s  [%s]\n' % (
                d1, d1, best, best, best - d1, n, tot, alt, ' '.join(sorted(where[(d1, best)])[:4])))
        fo.write('\n# bands (runs of the same winning delta, LP2 offsets)\n')
        run = None
        for d1, best, n, tot in rows:
            delta = best - d1
            if run and run[2] == delta:
                run[1] = d1
                run[3] += n
            else:
                if run:
                    fo.write('0x%04X-0x%04X  %+d  (%d votes)\n' % tuple(run))
                run = [d1, d1, delta, n]
        if run:
            fo.write('0x%04X-0x%04X  %+d  (%d votes)\n' % tuple(run))
    print('pairs %d, offsets %d -> %s' % (len(pairs), len(rows), out))


if __name__ == '__main__':
    main()

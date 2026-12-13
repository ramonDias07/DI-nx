#!/usr/bin/env python3
"""di-nx (2026-12-10): small helpers for reading Dead Island's (and the reference ports') Direct3D library by hand while
placing Renut's hooks: function starts (from <gen>/renut_init.cpp's table), import thunks, disassembly of one function,
its direct calls and callers. Reads only images and generated trees.

  python -I tools/di_d3d_lib.py dis   <game> ADDR            # one function, with call targets named
  python -I tools/di_d3d_lib.py calls <game> ADDR            # direct calls (bl / b to a function start)
  python -I tools/di_d3d_lib.py callers <game> ADDR [ADDR..]  # direct callers anywhere in the code
  python -I tools/di_d3d_lib.py imp <game> NAME              # callers of an import (e.g. VdSwap)
<game>: di | lp2 | lp3
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ppc_mini import decode, text  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAMES = {
    'di': ROOT,
    'lp2': r'..\lp2-nx',
    'lp3': r'..\lp3-nx',
}
BASE = 0x82000000


class Game:
    def __init__(self, name):
        self.name = name
        root = GAMES[name]
        self.data = open(os.path.join(root, 'out', 'renut_image.bin'), 'rb').read()
        init = open(os.path.join(root, 'app', 'generated', 'renut_init.cpp'), errors='replace').read()
        self.starts = sorted({int(m.group(1), 16) for m in re.finditer(r'\{ 0x([0-9A-F]{8}), sub_', init)})
        self.imports = {int(m.group(1), 16): m.group(2) for m in
                        re.finditer(r'\{ 0x([0-9A-F]{8}), __imp__(\w+) \}', init)}
        self.byname = {v: k for k, v in self.imports.items()}
        self.startset = set(self.starts)
        self._next = {s: (self.starts[i + 1] if i + 1 < len(self.starts) else s + 4) for i, s in enumerate(self.starts)}
        self._callers = None

    def word(self, a):
        return struct.unpack_from('>I', self.data, a - BASE)[0]

    def end(self, s):
        return self._next.get(s, s + 4)

    def insns(self, s):
        return [(a, self.word(a)) for a in range(s, self.end(s), 4)]

    def label(self, t):
        if t in self.imports:
            return '__imp__' + self.imports[t]
        return 'sub_%08X' % t

    @staticmethod
    def branch_target(a, w):
        op = w >> 26
        if op == 18:
            li = w & 0x03FFFFFC
            if li & 0x02000000:
                li -= 0x04000000
            return (li if w & 2 else a + li) & 0xFFFFFFFF, bool(w & 1)
        return None, False

    def calls(self, s):
        out = []
        for a, w in self.insns(s):
            t, link = self.branch_target(a, w)
            if t is not None and (link or t in self.startset or t in self.imports) and not (s <= t < self.end(s)):
                out.append((a, t, link))
        return out

    def callers_index(self):
        if self._callers is None:
            idx = {}
            for s in self.starts:
                for a, t, link in self.calls(s):
                    idx.setdefault(t, []).append((s, a, link))
            self._callers = idx
        return self._callers

    def callers(self, t):
        return self.callers_index().get(t, [])

    def dis(self, s, limit=None):
        lines = []
        for k, (a, w) in enumerate(self.insns(s)):
            if limit and k >= limit:
                lines.append('...')
                break
            t, _ = self.branch_target(a, w)
            extra = ('   ; ' + self.label(t)) if t is not None and (t in self.startset or t in self.imports) else ''
            lines.append('%08X  %08X  %s%s' % (a, w, text(decode(w, a)), extra))
        return lines


def main():
    cmd, game = sys.argv[1], Game(sys.argv[2])
    args = sys.argv[3:]
    if cmd == 'dis':
        print('\n'.join(game.dis(int(args[0], 16), int(args[1]) if len(args) > 1 else None)))
    elif cmd == 'calls':
        for a, t, link in game.calls(int(args[0], 16)):
            print('%08X %s %s' % (a, 'bl' if link else 'b ', game.label(t)))
    elif cmd == 'callers':
        for x in args:
            t = int(x, 16)
            print('%08X <- %s' % (t, ' '.join('%08X@%08X%s' % (s, a, '' if l else '(b)') for s, a, l in game.callers(t))))
    elif cmd == 'imp':
        t = game.byname[args[0]]
        print('%s %08X <- %s' % (args[0], t, ' '.join('%08X' % s for s, a, l in game.callers(t))))


if __name__ == '__main__':
    main()

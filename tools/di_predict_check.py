"""di-nx 13/12 (copied from lp2-nx tools/lp2_predict_check.py; reads version 9 lists with this tree's deko3d_variant_cache): how well the variant prediction guessed the pipelines a later play asked for.
usage: lp2_predict_check.py OLD_LIST NEW_LIST PREDICTED [PREDICTED ...]
The records in NEW_LIST but not in OLD_LIST are what the game asked after the prediction's sample; each is looked up
exactly (vs + ps + every spec word) in each prediction, and also by pixel shader only and by vs+ps."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import deko3d_variant_cache as dvc
def key(h, s): return (h[0], h[1], frozenset(s.items()))
def load_list(p): return {key(h, s) for h, s in dvc.read_list(p, False, (), primary_only=True)}
old, new = load_list(sys.argv[1]), load_list(sys.argv[2])
fresh = new - old
old_ps = {k[1] for k in old}
fresh_unseen = {k for k in fresh if k[1] not in old_ps}
print(f'old list {len(old)} records, new list {len(new)}; new since the sample: {len(fresh)} '
      f'({len(fresh_unseen)} on pixel shaders the sample never drew)')
for path in sys.argv[3:]:
    exact, ps_set, vsps = set(), set(), set()
    for line in open(path, encoding='utf-8'):
        p = line.split()
        if len(p) < 4 or p[0] != 'vs' or p[2] != 'ps': continue
        spec = {}
        for q in p[4:]:
            k, _, v = q.partition('=')
            if k != 'score': spec[int(k)] = int(v) & 0xFFFFFFFF
        exact.add(key((p[1], p[3]), spec)); ps_set.add(p[3]); vsps.add((p[1], p[3]))
    def pct(sub, test):
        n = sum(1 for k in sub if test(k)); return f'{n}/{len(sub)} ({100.0*n/max(1,len(sub)):.1f}%)'
    print(f'== {os.path.basename(path)}: {len(exact)} pipelines')
    for name, sub in (('all new', fresh), ('new shaders', fresh_unseen)):
        print(f'  {name:12} exact {pct(sub, lambda k: k in exact)} | same vs+ps {pct(sub, lambda k: (k[0], k[1]) in vsps)}'
              f' | same ps {pct(sub, lambda k: k[1] in ps_set)}')

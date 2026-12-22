# Compares two saqut binaries on every non-thread bench: interleaved runs, medians, same output required.
# usage: gate_bench.py <old saqut> <new saqut> [runs] [bench...]
import subprocess, sys, time, statistics, glob, os
base, new = sys.argv[1], sys.argv[2]
runs = int(sys.argv[3]) if len(sys.argv) > 3 else 9
only = sys.argv[4:] 
root = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'bench')
names = sorted(os.path.basename(p)[:-4] for p in glob.glob(root+'/*.sqt'))
names = [n for n in names if not n.startswith(('send_','par_'))]
if only: names = only
def once(b, n):
    t = time.perf_counter()
    r = subprocess.run(['taskset','-c','2',b,'run',f'{root}/{n}.sqt'], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    d = time.perf_counter() - t
    assert r.returncode == 0, (b, n, r.returncode, r.stderr[:300])
    return d, r.stdout
print(len(names), 'benches', runs, 'runs, interleaved, taskset -c 2')
print('| bench | old (s) | new (s) | diff |\n|---|---|---|---|')
for n in names:
    a, b = [], []
    for i in range(runs):
        x, ox = once(base, n); y, oy = once(new, n)
        assert ox == oy, n
        a.append(x); b.append(y)
    ma, mb = statistics.median(a), statistics.median(b)
    print(f'| {n} | {ma:.3f} | {mb:.3f} | {100*(mb/ma-1):+.1f}% |', flush=True)

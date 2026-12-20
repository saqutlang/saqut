#!/usr/bin/env python3
"""T-0 measurement (NEXT-MISSION T-0, DECISIONS.md K-104).
usage: t0_measure.py <build-experiment/saqut> [bench ...]   (run from the repository root)
For every bench: --rc-count, normal run x5, --norc=<1.1 x bytes> run x5, C twin x5, perf stat once each."""
import re, subprocess, sys, time, os, tempfile

saqut = sys.argv[1]
names = sys.argv[2:] or ["binary_trees_small", "binary_trees", "parent_tree", "list_churn", "string_build", "sort5000", "binary_trees_minimal_rc"]
C_ARGS = {"binary_trees_small": ["11", "9768"], "binary_trees": ["20", "19"]}
RUNS = 5
tmp = tempfile.mkdtemp()

HIR_BENCHES = ("sort5000", "binary_trees_minimal_rc")

def src(name):
    return "bench/%s.hir" % name if name in HIR_BENCHES else "bench/%s.sqt" % name

def command(name, extra):
    return [saqut] + (["run"] if name in HIR_BENCHES else []) + [src(name)] + extra

def run_ms(cmd):
    p = subprocess.run(cmd + ["--time"], capture_output=True, text=True)
    m = re.search(r"run: ([0-9.]+) ms", p.stderr)
    fill = re.search(r"fill_ms=([0-9.]+)", p.stderr)
    return float(m.group(1)), float(fill.group(1)) if fill else 0.0

def perf(cmd):
    p = subprocess.run(["perf", "stat", "-x,", "-e", "task-clock,page-faults,cache-misses,instructions"] + cmd,
                       capture_output=True, text=True)
    out = {}
    for line in p.stderr.splitlines():
        f = line.split(",")
        if len(f) > 2 and f[0].replace(".", "").isdigit():
            out[f[2].split(":")[0]] = float(f[0])
    return out

def span(v):
    return "%.0f–%.0f" % (min(v), max(v))

print("| bench | normal ms (min–max) | NORC ms | RC payı | C ms | alloc | retain | release | (r+r)/alloc | bytes | fill ms |")
print("|---|---|---|---|---|---|---|---|---|---|---|")
for name in names:
    cc = subprocess.run(command(name, ["--rc-count"]), capture_output=True, text=True).stderr
    m = re.search(r"allocations=(\d+) retains=(\d+) releases=(\d+) bytes_allocated=(\d+) retain\+release_per_allocation=([0-9.]+)", cc)
    alloc, ret, rel, nbytes, ratio = m.groups()
    region = (int(int(nbytes) * 1.1) + 4095) // 4096 * 4096
    normal = [run_ms(command(name, []))[0] for _ in range(RUNS)]
    norc_runs = [run_ms(command(name, ["--norc=%d" % region])) for _ in range(RUNS)]
    norc = [r[0] for r in norc_runs]
    fill = sum(r[1] for r in norc_runs) / RUNS
    cms = []
    cfile = "bench/%s.c" % ("binary_trees" if name.startswith("binary_trees") else name)
    if name == "binary_trees_minimal_rc": cfile = "bench/binary_trees.c"
    if os.path.exists(cfile):
        exe = os.path.join(tmp, name)
        subprocess.run(["gcc", "-O2", "-o", exe, cfile], check=True)
        for _ in range(RUNS):
            t0 = time.perf_counter()
            subprocess.run([exe] + C_ARGS.get(name, []), capture_output=True)
            cms.append((time.perf_counter() - t0) * 1000)
    share = (min(normal) / min(norc) - 1) * 100
    print("| %s | %s | %s | %+.1f%% | %s | %s | %s | %s | %s | %s | %.0f |" % (
        name, span(normal), span(norc), share, span(cms) if cms else "-", alloc, ret, rel, ratio, nbytes, fill))
    sys.stdout.flush()
    pn = perf(command(name, []))
    pr = perf(command(name, ["--norc=%d" % region]))
    print("  perf normal: %s | perf norc: %s" % (pn, pr))
    sys.stdout.flush()

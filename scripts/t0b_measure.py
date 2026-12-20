#!/usr/bin/env python3
"""T-0b measurement matrix: usage: t0b_measure.py <build-experiment/saqut> [bench ...]
Every cell: one pinned core (taskset -c 2), 1 discarded warm-up + 7 runs; median and min–max. saQut time = the
`--time` "run:" value (compile and the NORC region fill excluded) and, separately, the whole-process wall time;
C time = whole-process wall time. NORC region = 1.1 x bytes_allocated (from --rc-count), rounded to a page."""
import os, re, statistics, subprocess, sys, tempfile, time

saqut = sys.argv[1]
names = sys.argv[2:] or ["binary_trees", "binary_trees_small", "binary_trees_minimal_rc", "tree_parse",
                         "parent_tree", "list_churn", "string_build", "sort5000"]
HIR = ("sort5000", "binary_trees_minimal_rc")
C_ARGS = {"binary_trees_small": ["11", "9768"], "binary_trees": ["20", "19"], "binary_trees_minimal_rc": ["20", "19"]}
PIN = ["taskset", "-c", "2"]
tmp = tempfile.mkdtemp()

def command(name, extra):
    path = "bench/%s.%s" % (name, "hir" if name in HIR else "sqt")
    return PIN + [saqut] + (["run"] if name in HIR else []) + [path] + extra

def once(cmd):
    t0 = time.perf_counter()
    p = subprocess.run(cmd + ["--time"], capture_output=True, text=True)
    wall = (time.perf_counter() - t0) * 1000
    return float(re.search(r"run: ([0-9.]+) ms", p.stderr).group(1)), wall

def cell(cmd):
    once(cmd)
    runs = [once(cmd) for _ in range(7)]
    return [r[0] for r in runs], [r[1] for r in runs]

def fmt(v):
    return "%.0f (%.0f–%.0f)" % (statistics.median(v), min(v), max(v))

print("| bench | normal | fast | norc | C | fast/norc | fast/C | normal/C | normal toplam süreç | fast toplam süreç |")
print("|---|---|---|---|---|---|---|---|---|---|")
for name in names:
    cc = subprocess.run(command(name, ["--rc-count"]), capture_output=True, text=True).stderr
    nbytes = int(re.search(r"bytes_allocated=(\d+)", cc).group(1))
    region = (int(nbytes * 1.1) + 4095) // 4096 * 4096
    normal, normal_wall = cell(command(name, []))
    fast, fast_wall = cell(command(name, ["--alloc=fast"]))
    norc, _ = cell(command(name, ["--norc=%d" % region]))
    cms = []
    cfile = "bench/%s.c" % ("binary_trees" if name.startswith("binary_trees") else name)
    if os.path.exists(cfile):
        exe = os.path.join(tmp, name)
        subprocess.run(["gcc", "-O2", "-o", exe, cfile], check=True)
        subprocess.run(PIN + [exe] + C_ARGS.get(name, []), capture_output=True)
        for _ in range(7):
            t0 = time.perf_counter()
            subprocess.run(PIN + [exe] + C_ARGS.get(name, []), capture_output=True)
            cms.append((time.perf_counter() - t0) * 1000)
    m = statistics.median
    print("| %s | %s | %s | %s | %s | %.2f | %s | %s | %s | %s |" % (
        name, fmt(normal), fmt(fast), fmt(norc), fmt(cms) if cms else "-", m(fast) / m(norc),
        "%.2f" % (m(fast) / m(cms)) if cms else "-", "%.2f" % (m(normal) / m(cms)) if cms else "-",
        fmt(normal_wall), fmt(fast_wall)))
    sys.stdout.flush()

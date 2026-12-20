#!/usr/bin/env python3
"""T-0b hygiene: build-release vs build-experiment (normal mode) on one pinned core; usage: t0b_parity.py <release-bin> <experiment-bin>"""
import re, statistics, subprocess, sys
release, experiment = sys.argv[1:3]
def run(binary, bench):
    cmd = ["taskset", "-c", "2", binary] + (["run"] if bench.endswith(".hir") else []) + [bench, "--time"]
    p = subprocess.run(cmd, capture_output=True, text=True)
    return float(re.search(r"run: ([0-9.]+) ms", p.stderr).group(1))
print("| bench | release median (min–max) | experiment median (min–max) | fark |\n|---|---|---|---|")
for bench in ["bench/binary_trees.sqt", "bench/tree_parse.sqt", "bench/sort5000.hir"]:
    rows = {"release": [], "experiment": []}
    for binary in (release, experiment):
        run(binary, bench)  # warm-up, discarded
    for _ in range(7):  # interleaved, so slow drift of the machine hits both binaries alike
        rows["release"].append(run(release, bench))
        rows["experiment"].append(run(experiment, bench))
    m = {k: statistics.median(v) for k, v in rows.items()}
    f = lambda v: "%.0f (%.0f–%.0f)" % (statistics.median(v), min(v), max(v))
    print("| %s | %s | %s | %+.1f%% |" % (bench, f(rows["release"]), f(rows["experiment"]), (m["experiment"] / m["release"] - 1) * 100))

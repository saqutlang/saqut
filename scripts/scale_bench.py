#!/usr/bin/env python3
# Scaling of bench/par_*.sqt over the number of worker threads: median wall time of RUNS runs (the whole
# process, compilation included), same output required of every run.
# usage: scripts/scale_bench.py <saqut> [runs] [bench...]
import glob, os, statistics, subprocess, sys, time

ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "bench")
WORKERS = [1, 2, 4, 8]


def once(binary, source, workers):
    start = time.perf_counter()
    result = subprocess.run([binary, "run", source], capture_output=True, timeout=600,
                            env=dict(os.environ, SAQUT_WORKERS=str(workers)))
    elapsed = time.perf_counter() - start
    assert result.returncode == 0, (source, workers, result.returncode, result.stderr[:300])
    return elapsed, result.stdout


def main():
    binary = sys.argv[1]
    runs = int(sys.argv[2]) if len(sys.argv) > 2 else 5
    names = sys.argv[3:] or sorted(os.path.basename(p)[:-4] for p in glob.glob(ROOT + "/par_*.sqt"))
    print("| bench | " + " | ".join(f"{w} (s)" for w in WORKERS) + " | 2× | 4× | 8× |")
    print("|---" * (len(WORKERS) + 4) + "|")
    for name in names:
        medians, outputs = [], set()
        for workers in WORKERS:
            times = []
            for _ in range(runs):
                elapsed, output = once(binary, f"{ROOT}/{name}.sqt", workers)
                times.append(elapsed)
                outputs.add(output)
            medians.append(statistics.median(times))
        assert len(outputs) == 1, (name, outputs)
        cells = [f"{m:.3f}" for m in medians] + [f"{medians[0] / m:.2f}" for m in medians[1:]]
        print(f"| {name} | " + " | ".join(cells) + " |", flush=True)


main()

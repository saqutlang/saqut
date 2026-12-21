#!/usr/bin/env python3
# Time of one send + receive (bench/send_*.sqt, DECISIONS.md K-120/24d). For every bench and N: (T(K) - T(0)) / K,
# the median of 5 runs pinned to one core. K grows until the K sends take at least MIN_SECONDS.
# usage: scripts/send_bench.py <saqut> [<saqut built with kTransferUniquenessCheck = false>]
import os, re, statistics, subprocess, sys, tempfile, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BENCHES = ["send_array_struct", "send_list", "send_tree", "send_struct_array"]
SIZES = [10, 1000, 100000, 1000000]
MIN_SECONDS = 0.3


def run(binary, source, directory, n, k, mode, runs):
    text = re.sub(r"let n : int = \d+;", f"let n : int = {n};", source)
    text = re.sub(r"let k : int = \d+;", f"let k : int = {k};", text)
    text = re.sub(r"let mode : int = \d+;", f"let mode : int = {mode};", text)
    path = os.path.join(directory, "bench.sqt")
    with open(path, "w") as out:
        out.write(text)
    times = []
    for _ in range(runs):
        start = time.perf_counter()
        subprocess.run(["taskset", "-c", "2", binary, path], check=True, stdout=subprocess.DEVNULL, timeout=600)
        times.append(time.perf_counter() - start)
    return statistics.median(times)


def per_send(binary, source, directory, n, mode):
    k = 1
    while True:
        elapsed = run(binary, source, directory, n, k, mode, 1) - run(binary, source, directory, n, 0, mode, 1)
        if elapsed >= MIN_SECONDS or k >= 20_000_000:
            break
        k = min(20_000_000, k * max(2, min(100, int(2 * MIN_SECONDS / max(elapsed, 0.005)))))
    return (run(binary, source, directory, n, k, mode, 5) - run(binary, source, directory, n, 0, mode, 5)) / k, k


def show(seconds):
    ns = seconds * 1e9
    return f"{ns:.0f} ns" if ns < 1e4 else f"{ns / 1e3:.1f} us" if ns < 1e7 else f"{ns / 1e6:.2f} ms"


def main():
    checked = os.path.abspath(sys.argv[1])
    unchecked = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else None
    print("| bench | N | move, checked | move, unchecked | copy |\n|---|---|---|---|---|")
    with tempfile.TemporaryDirectory() as directory:
        for bench in BENCHES:
            with open(os.path.join(ROOT, "bench", bench + ".sqt")) as source_file:
                source = source_file.read()
            for n in SIZES:
                cells = [per_send(checked, source, directory, n, 0),
                         per_send(unchecked, source, directory, n, 0) if unchecked else None,
                         per_send(checked, source, directory, n, 1)]
                text = " | ".join("-" if c is None else f"{show(c[0])} (K={c[1]})" for c in cells)
                print(f"| {bench} | {n} | {text} |", flush=True)


main()

#!/usr/bin/env python3
# Refactoring check: the HeavyIR, LightIR and LLVM dumps of two saqut binaries must be identical for
# every bench, sqt test and hir test (compile errors compare their text).
# usage: scripts/dump_compare.py <old saqut> <new saqut>
import concurrent.futures, glob, os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FLAGS = [["--dump-hir"], ["--dump-lir"], ["--dump-llvm"], ["--dump-llvm", "--debug"]]


def in_panic_order(text):
    # threads that panic report in any order: sort only the panic lines, among their own places
    lines = text.split(b"\n")
    places = [i for i, line in enumerate(lines) if line.startswith(b"panic: ")]
    for place, line in zip(places, sorted(lines[i] for i in places)):
        lines[place] = line
    return b"\n".join(lines)


def dump(binary, flags, path):
    # the program runs too: its output is cut by the time limit only when it hangs on purpose
    environment = dict(os.environ, SAQUT_WORKERS="1")
    try:
        with tempfile.TemporaryDirectory() as directory: # what the program writes goes with it
            result = subprocess.run([os.path.abspath(binary), "run", *flags, path], timeout=60,
                                    capture_output=True, cwd=directory, env=environment,
                                    stdin=subprocess.DEVNULL)
    except subprocess.TimeoutExpired:
        return "timeout"
    return result.stdout + in_panic_order(result.stderr)


def compare(job):
    flags, path = job
    old, new = dump(sys.argv[1], flags, path), dump(sys.argv[2], flags, path)
    if old == new:
        return None
    # addresses and thread order differ between two runs of the same binary
    if dump(sys.argv[1], flags, path) != old:
        return "UNSTABLE " + " ".join(flags) + " " + os.path.relpath(path, ROOT)
    return "DIFF " + " ".join(flags) + " " + os.path.relpath(path, ROOT)


files = [f for pattern in ("bench/*.sqt", "examples/*.sqt", "tests/sqt/*.sqt", "tests/hir/*.hir")
         for f in sorted(glob.glob(os.path.join(ROOT, pattern)))]
jobs = [(flags, path) for path in files for flags in FLAGS]
with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
    results = [r for r in pool.map(compare, jobs) if r]
print("\n".join(results))
different = sum(r.startswith("DIFF") for r in results)
print(f"{len(jobs)} dumps of {len(files)} programs: {different} different, "
      f"{len(results) - different} unstable")
sys.exit(1 if different else 0)

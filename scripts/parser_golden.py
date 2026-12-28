#!/usr/bin/env python3
# Parser golden test (issue #310): deterministically generates corrupted variants from the .hir files under tests/
# (line delete/duplicate/swap, token delete) and compares the SHA-256 digest of the `saqut fmt` output (stdout+stderr+exit code,
# temporary path normalized) with tests/parser-golden/variants.txt.
# In addition, fmt(fmt(x)) == fmt(x) is checked on every successful output (print->parse->print stability).
# It fails when parser/Builder behavior changes; if the change is deliberate: scripts/parser_golden.py --update <saqut>
# Direct comparison with an old binary: scripts/parser_golden.py --compare <old-saqut> <new-saqut>
import concurrent.futures as cf, glob, hashlib, os, random, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANIFEST = os.path.join(ROOT, "tests", "parser-golden", "variants.txt")


def variants(text, rng):
    lines = text.split("\n")
    for i in range(len(lines)):
        yield "del", i, "\n".join(lines[:i] + lines[i + 1:])
        yield "dup", i, "\n".join(lines[:i + 1] + lines[i:])
        if i + 1 < len(lines):
            swapped = lines[:]
            swapped[i], swapped[i + 1] = swapped[i + 1], swapped[i]
            yield "swap", i, "\n".join(swapped)
        tokens = lines[i].split(" ")
        if len(tokens) > 2:
            j = rng.randrange(len(tokens))
            yield "tok", i, "\n".join(lines[:i] + [" ".join(tokens[:j] + tokens[j + 1:])] + lines[i + 1:])


def corpus():
    rng = random.Random(310)
    files = []
    for pattern in ("tests/hir/*.hir", "tests/neg-hir/*.hir", "tests/rcopt/*.hir", "bench/*.hir"):
        files += sorted(glob.glob(os.path.join(ROOT, pattern)))
    jobs = []
    for path in files:
        name = os.path.relpath(path, ROOT)
        with open(path, encoding="utf-8") as handle:
            text = handle.read()
        jobs.append((name, "orijinal", 0, text))
        jobs += [(name, kind, i, t) for kind, i, t in variants(text, rng)]
    return jobs


def run(binary, job):
    name, kind, index, text = job
    # Fixed file name: so the module name/path in the output does not change from run to run (the directory path is normalized to <D>)
    with tempfile.TemporaryDirectory() as directory:
        path = os.path.join(directory, "v.hir")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(text)
        proc = subprocess.run([binary, "fmt", path], capture_output=True, timeout=60)
        # Stability: a successful output must stay the same when formatted again, fmt(fmt(x)) == fmt(x)
        stable = True
        if proc.returncode == 0:
            with open(path, "wb") as handle:
                handle.write(proc.stdout)
            again = subprocess.run([binary, "fmt", path], capture_output=True, timeout=60)
            stable = again.returncode == 0 and again.stdout == proc.stdout
        return (proc.returncode, proc.stdout.replace(directory.encode(), b"<D>"),
                proc.stderr.replace(directory.encode(), b"<D>"), stable)


def digest(binary, job):
    code, out, err, stable = run(binary, job)
    return hashlib.sha256(str(code).encode() + b"\0" + out + b"\0" + err).hexdigest()[:16], code, stable


def main():
    args = sys.argv[1:]
    if len(args) == 3 and args[0] == "--compare":
        old, new, jobs = args[1], args[2], corpus()
        with cf.ThreadPoolExecutor(8) as pool:
            a, b = list(pool.map(lambda j: digest(old, j), jobs)), list(pool.map(lambda j: digest(new, j), jobs))
        bad = [jobs[i][:3] for i in range(len(jobs)) if a[i][:2] != b[i][:2]]
        print(f"variants={len(jobs)} same={len(jobs) - len(bad)} different={len(bad)}")
        for name, kind, index in bad[:30]:
            print("  differs:", name, kind, index)
        return 1 if bad else 0
    update = len(args) == 2 and args[0] == "--update"
    binary = args[-1]
    jobs = corpus()
    with cf.ThreadPoolExecutor(8) as pool:
        results = list(pool.map(lambda j: digest(binary, j), jobs))
    lines = [f"{j[0]} {j[1]} {j[2]} {r[0]} {r[1]}" for j, r in zip(jobs, results)]
    unstable = [j[:3] for j, r in zip(jobs, results) if not r[2]]
    if unstable:
        print(f"fmt(fmt(x)) != fmt(x): {len(unstable)} variants")
        for item in unstable[:5]:
            print("  unstable:", *item)
        if not update:
            return 1
    if update:
        with open(MANIFEST, "w", encoding="utf-8") as handle:
            handle.write("\n".join(lines) + "\n")
        print(f"{len(lines)} variants written: {MANIFEST}")
        return 0
    with open(MANIFEST, encoding="utf-8") as handle:
        expected = handle.read().split("\n")[:-1]
    bad = [(a, b) for a, b in zip(expected, lines) if a != b]
    if bad or len(expected) != len(lines):
        print(f"parser golden test FAILED: {len(bad)} different, expected {len(expected)} variants, produced {len(lines)}")
        for a, b in bad[:5]:
            print("  expected:", a, "\n  got:     ", b)
        print("The lines are digests only. To see what changed, build the last commit that passed in another\n"
              "directory and run: python3 -I scripts/parser_golden.py --compare <old-saqut> <new-saqut>\n"
              "it names the differing variants (file, kind of damage, line index from 0).")
        return 1
    ok = sum(1 for line in lines if line.endswith(" 0"))
    print(f"parser golden test: {len(lines)}/{len(lines)} variants same ({ok} passed, {len(lines) - ok} failed); "
          f"fmt(fmt(x)) == fmt(x) {ok}/{ok}")
    return 0


sys.exit(main())

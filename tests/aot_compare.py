#!/usr/bin/env python3
"""Every tests/sqt program twice, `saqut run` and `saqut build` + the executable: output, stderr and
exit code must be equal (but for the warnings and notes that `run` puts in front of stderr and an
executable does not have); a program that does not compile must fail `build` with `run`'s text.

usage: tests/aot_compare.py <saqut> [--subset] [--jobs N] [name...]
--subset (ctest): the first two programs of every name prefix.
"""
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

TESTS = Path(__file__).resolve().parent / "sqt"
TIMEOUT = 120


def directive(text, name):
    found = re.search(r"^// %s: (.*)$" % name, text, re.M)
    return found.group(1) if found else None


def flag_line(text, name):
    return re.search(r"^// %s$" % name, text, re.M) is not None


def prepare(work):
    """What tests/runner/TempDirectory.cpp puts in the directory of a `// TEMP_DIR` program."""
    for name in ("work/up", "work/closed", "work/tree", "outside"):
        (work / name).mkdir(parents=True)
    (work / "outside/keep.txt").write_text("kept")
    (work / "work/sealed").write_text("sealed")
    os.symlink("loop", work / "work/loop")
    os.symlink("..", work / "work/up/back")
    os.symlink("../outside", work / "work/out")
    os.symlink("../../outside", work / "work/tree/out")
    os.mkfifo(work / "work/fifo", 0o600)
    os.chmod(work / "work/sealed", 0)
    os.chmod(work / "work/closed", 0)


def execute(command, text, environment):
    """(exit code, stdout, stderr) of one run in its own directory."""
    with tempfile.TemporaryDirectory(prefix="saqut-aot-") as base:
        base = Path(base)
        work = base
        if flag_line(text, "TEMP_DIR"):
            prepare(base)
            work = base / "work"
        target = directive(text, "STDOUT")
        stdout = subprocess.PIPE
        opened = None
        if target == "closed-pipe":
            reading, opened = os.pipe()
            os.close(reading)
        elif target:
            opened = os.open(target, os.O_WRONLY)
        try:
            done = subprocess.run(command, cwd=work, env=environment, stdin=subprocess.DEVNULL,
                                  stdout=stdout if opened is None else opened,
                                  stderr=subprocess.PIPE, timeout=TIMEOUT)
            result = (done.returncode, done.stdout or b"", done.stderr)
        except subprocess.TimeoutExpired:
            result = ("timeout", b"", b"")
        finally:
            if opened is not None:
                os.close(opened)
            if (work / "closed").is_dir():
                os.chmod(work / "closed", 0o700)
        # the directory's own name is the only difference the two runs may have
        return (result[0],) + tuple(s.replace(str(base).encode(), b"<dir>") for s in result[1:])


def diagnostic_blocks(checked):
    """The warnings and notes in what `saqut check` wrote, each with its hint."""
    start = rb"(?m)^(?=[^\n]+:\d+:\d+: (?:warning|note): )"
    return [block for block in re.split(start, checked) if block]


def without_diagnostics(err, blocks):
    """`err` without the diagnostics in front of it. Only a whole block that `check` reports for
    this program is taken out, and each one once: the program's own output is not touched."""
    left = list(blocks)
    while True:
        found = next((block for block in left if err.startswith(block)), None)
        if found is None:
            return err
        left.remove(found)
        err = err[len(found):]


def self_test():
    warning = b"a.sqt:1:2: warning: unused [UnusedVariable]\n  hint: remove it\n"
    note = b"a.sqt:3:4: note: read again [RereadInLoop]\n  hint: copy it\n"
    blocks = diagnostic_blocks(warning + note)
    assert blocks == [warning, note]
    for own in (b"", b"boom\n", warning, b"b" + warning[1:]):
        assert without_diagnostics(warning + note + own, blocks) == own
    assert without_diagnostics(b"boom\n" + warning, blocks) == b"boom\n" + warning
    assert without_diagnostics(warning, []) == warning


def comparable(result, several, any_order):
    """With several workers the order of the lines of stderr (panics of threads that run at the
    same time) is not fixed; that of stdout only where the program says `// ANY_ORDER`. One worker
    switches threads by time as well: the panics of threads may trade places."""
    code, out, err = result
    several_panics = err.count(b"(thread spawned at ") > 1
    return (code, sorted(out.splitlines()) if several and any_order else out,
            sorted(err.splitlines()) if several or several_panics else err)


def shortened(part):
    """Both ends of a long output: a sanitizer reports at the end."""
    if not isinstance(part, bytes) or len(part) <= 1200:
        return part
    return part[:300] + b" ... " + part[-900:]


def without_warnings(err):
    """`build` shows a parser warning beside the errors, `run` shows the errors alone (K-195)."""
    kept, warned = [], False
    for line in err.splitlines(keepends=True):
        warned = b": warning: " in line or (warned and line.startswith(b"  hint: "))
        if not warned:
            kept.append(line)
    return b"".join(kept)


def compare(saqut, program, scratch):
    """Problems of one program; True if it ran, False if it does not compile, None if left out."""
    text = program.read_text(errors="replace")
    # modules of tests/std exist only inside saqut-tests
    imported = set(re.findall(r'from "([^"]+)"', text))
    if imported & {m.stem for m in (TESTS.parent / "std").glob("*.sqt")}:
        return [], None
    flags = []
    if directive(text, "PREEMPT") == "off":
        flags.append("--preempt=off")
    debug_modes = [directive(text, "DEBUG") == "on"]
    if not debug_modes[0] and ("// PANIC_LINE" in text):
        debug_modes.append(True)
    threaded = "spawn " in text or "onMessage(" in text
    workers = [] if flag_line(text, "PARALLEL") else [1]
    if threaded:
        workers.append(4)
    problems = []
    # from the scratch directory: a note names its file relative to the current one
    checked = subprocess.run([saqut, "check", str(program)], cwd=scratch, capture_output=True,
                             timeout=TIMEOUT)
    blocks = diagnostic_blocks(checked.stderr)
    for debug in debug_modes:
        mode = flags + (["--debug"] if debug else [])
        output = scratch / (program.stem + ("-debug" if debug else ""))
        built = subprocess.run([saqut, "build", str(program), "-o", str(output)] + mode,
                               capture_output=True, timeout=TIMEOUT)
        if built.returncode != 0:
            ran = execute([saqut, "run", str(program)] + mode, text, dict(os.environ))
            if "// ERROR: " not in text:
                problems.append("build failed: %s" % built.stderr.decode(errors="replace")[:400])
            elif (built.returncode, without_warnings(built.stderr)) != (ran[0], ran[2]) or output.exists():
                problems.append("a compile error differs between build and run")
            return problems, False
        for count in workers:
            environment = dict(os.environ, SAQUT_WORKERS=str(count))
            if flag_line(text, "LEAK_EXPECTED"):  # a dead thread leaves its memory: a report of ASan builds
                environment["ASAN_OPTIONS"] = "detect_leaks=0"
            # an executable checks its descriptors on request, `run --debug` always does
            compiled = dict(environment, **({"SAQUT_RT_CHECKS": "1"} if debug else {}))
            for attempt in range(3 if count > 1 else 1):
                jit = execute([saqut, "run", str(program)] + mode, text, environment)
                aot = execute([str(output)], text, compiled)
                jit = (jit[0], jit[1], without_diagnostics(jit[2], blocks))
                # KERNEL_ORDER: the kernel wakes the waiting threads, also for one worker
                kernel = flag_line(text, "KERNEL_ORDER")
                order = (count > 1 or kernel, kernel or flag_line(text, "ANY_ORDER"))
                if comparable(jit, *order) == comparable(aot, *order):
                    break
            else:
                problems.append("%d worker(s)%s: run %r\n      executable %r" % (
                    count, " --debug" if debug else "",
                    tuple(shortened(s) for s in jit), tuple(shortened(s) for s in aot)))
        output.unlink()
    return problems, True


def main():
    arguments = sys.argv[1:]
    saqut = os.path.abspath(arguments.pop(0))
    jobs = max(1, (os.cpu_count() or 2) // 2)
    if "--jobs" in arguments:
        at = arguments.index("--jobs")
        jobs = int(arguments[at + 1])
        del arguments[at:at + 2]
    subset = "--subset" in arguments
    names = [a for a in arguments if a != "--subset"]
    programs = sorted(TESTS.glob("*.sqt"))
    if names:
        programs = [p for p in programs if p.stem in names or p.name in names]
    if subset:
        seen = {}
        chosen = []
        for program in programs:
            prefix = re.split(r"[_.]", program.name)[0]
            seen[prefix] = seen.get(prefix, 0) + 1
            if seen[prefix] <= 2:
                chosen.append(program)
        programs = chosen
    self_test()
    started = time.monotonic()
    scratch = Path(tempfile.mkdtemp(prefix="saqut-aot-out-"))
    ran = errors = failed = skipped = 0
    try:
        with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
            futures = {pool.submit(compare, saqut, p, scratch): p for p in programs}
            for future in concurrent.futures.as_completed(futures):
                problems, executed = future.result()
                ran += executed is True
                errors += executed is False
                skipped += executed is None
                if problems:
                    failed += 1
                    print("  [FAIL] aot: %s: %s" % (futures[future].name, "; ".join(problems)))
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
    print("aot tests: %d programs run both ways, %d compile errors, %d need saqut-tests, "
          "%d failed, %.0f s" % (ran, errors, skipped, failed, time.monotonic() - started))
    return 1 if failed or not programs else 0


if __name__ == "__main__":
    sys.exit(main())

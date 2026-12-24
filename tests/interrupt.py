#!/usr/bin/env python3
"""A `build` or `bench` that is interrupted leaves no temporary directory behind.
usage: python3 interrupt.py <path-to-saqut>"""
import os
import pathlib
import signal
import subprocess
import sys
import tempfile
import time

SIGNALS = (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)
failures = []


def default_signals():
    for number in SIGNALS:
        signal.signal(number, signal.SIG_DFL)


def ignore_interrupt():
    signal.signal(signal.SIGINT, signal.SIG_IGN)


def wait_for(found, process, seconds=60):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if found():
            return True
        if process.poll() is not None:
            return False
        time.sleep(0.002)
    return False


def start(arguments, work, prepare=default_signals):
    environment = dict(os.environ, TMPDIR=str(work / "temporary"),
                       ASAN_OPTIONS="verify_asan_link_order=0")
    # a session of its own: the signal reaches the command and its children, as Ctrl+C does
    return subprocess.Popen(arguments, cwd=work, env=environment, start_new_session=True,
                            preexec_fn=prepare, stdin=subprocess.DEVNULL,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def interrupt(name, process, number, ready, left):
    if not wait_for(ready, process):
        failures.append(f"{name}: the command ended before it could be interrupted")
    else:
        os.killpg(process.pid, number)
    try:
        code = process.wait(timeout=60)
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGKILL)
        failures.append(f"{name}: still running")
        return
    if code != -number:
        failures.append(f"{name}: expected to die of signal {int(number)}, ended with {code}")
    if left():
        failures.append(f"{name}: left behind: {left()}")


def main():
    saqut = os.path.realpath(sys.argv[1])
    with tempfile.TemporaryDirectory(prefix="saqut interrupt ") as directory:
        work = pathlib.Path(directory)
        (work / "temporary").mkdir()
        # long enough to build that the signal arrives while the directory is in use
        functions = "".join(f"int f{i}(x : int) {{ let s : string = x as string; "
                            f"return s.length + x * {i}; }}\n" for i in range(1500))
        calls = "".join(f"    t += f{i}(t);\n" for i in range(1500))
        (work / "big.sqt").write_text(functions + "int main() {\n    let t : int = 0;\n"
                                      + calls + "    return 0;\n}\n")
        (work / "forever.sqt").write_text(
            'import { sleep } from "thread";\n'
            'int main() { sleep(600000); return 0; }\n')

        def build_directories():
            return sorted(p.name for p in work.glob(".saqut-build-*"))

        def bench_directories():
            return sorted(p.name for p in (work / "temporary").glob("saqut-bench-*"))

        for number in SIGNALS:
            interrupt(f"build, signal {int(number)}",
                      start([saqut, "build", "big.sqt", "-o", "big.elf"], work), number,
                      build_directories, build_directories)
            if (work / "big.elf").exists():
                failures.append("build: an interrupted build produced its output")
                (work / "big.elf").unlink()
            # interrupted while the program runs: the executable is in the directory
            interrupt(f"bench, signal {int(number)}",
                      start([saqut, "bench", "forever.sqt"], work), number,
                      lambda: list((work / "temporary").glob("saqut-bench-*/stderr")),
                      bench_directories)
        # a signal that the caller ignores stays ignored
        process = start([saqut, "build", "big.sqt", "-o", "big.elf"], work, ignore_interrupt)
        if wait_for(build_directories, process):
            os.kill(process.pid, signal.SIGINT)
        code = process.wait(timeout=300)
        if code != 0 or not (work / "big.elf").exists() or build_directories():
            failures.append(f"ignored SIGINT: exit {code}, left {build_directories()}")
    for failure in failures:
        print(f"  [FAIL] interrupt: {failure}")
    print(f"interrupt tests: {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

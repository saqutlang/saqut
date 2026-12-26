# Run, Build, Bench and Check: what is shown, and that nothing is left running or lying around.
import os
import signal
import time

from support import run, start, opened, leave, click_on, screen_process, write, answer

SUITE = "command tests"


BUSY = """import { pid, startProcess, Process } from "process";
import { writeFile } from "fs";
import { sleep } from "thread";

Result<void> work() {
    let child : Process = startProcess("sleep", ["600"])?;
    writeFile("pids", (pid().toString() + " " + child.pid().toString()) as byte[])?;
    print("started \x1b[2J\x1b[31mwith color");
    let kept : byte[] = byte.create(30000000, 1);
    let spin : long = 0;
    while (true) {
        spin += 1;
        if (spin % 100000000 == 0) {
            print(kept.length);
        }
    }
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
"""


def alive(pid):
    try:
        with open(f"/proc/{pid}/stat") as file:
            return file.read().rsplit(") ", 1)[1][0] != "Z"
    except OSError:
        return False


def running(top, terminal):
    """Starts busy.sqt and returns the process numbers it wrote: its own and its child's."""
    click_on(terminal, "busy.sqt")
    terminal.wait_for("int main()", "symbols")
    terminal.send("r")
    path = os.path.join(top, "pids")
    terminal.wait_for(lambda: os.path.exists(path) and len(open(path).read().split()) == 2,
                      "the program to start")
    return [int(word) for word in open(path).read().split()]


def gone(terminal, pids):
    terminal.wait_for(lambda: not any(alive(pid) for pid in pids), f"{pids} to end")


def no_scratch(top):
    left = [name for name in os.listdir(top) if name.startswith(".saqut-tui-")]
    assert not left, f"left behind: {left}"


def resident(session):
    total = 0
    for name in os.listdir("/proc"):
        if not name.isdigit():
            continue
        try:
            if os.getsid(int(name)) != session:
                continue
            for line in open(f"/proc/{name}/status"):
                if line.startswith("VmRSS:"):
                    total += int(line.split()[1])
        except OSError:
            continue
    return total


def test_run_measures_and_stops(top):
    write(top, "busy.sqt", BUSY)
    t = opened(top)
    pids = running(top, t)
    t.wait_for("STOP", "the stop button")
    t.wait_for("compiled in", "the two phases apart")
    t.wait_for(lambda: t.find("MiB") and t.find("threads"), "measurements")
    # a second command is refused while the first runs
    t.send("c")
    t.wait_for("run is still running: press s", "one command at a time")
    # the file goes away while it runs
    os.remove(os.path.join(top, "busy.sqt"))
    t.send("o")
    t.wait_for("with color", "output")
    assert not t.find("[31m") and not t.find("[2J"), "control sequences reached the screen"
    click_on(t, "STOP")
    t.wait_for("stopped, exit", "stopped")
    gone(t, pids)
    no_scratch(top)
    t.send("q")
    leave(t)


def test_quit_and_signal_while_running(top):
    write(top, "busy.sqt", BUSY)
    for how, code in (("q", 0), (signal.SIGTERM, 143), (signal.SIGKILL, 137)):
        t = opened(top)
        pids = running(top, t)
        if how == "q":
            t.send("q")
        elif how == signal.SIGTERM:
            os.kill(t.pid, how)
        else:  # the screen itself dies without a word: the watcher beside the program acts
            os.kill(screen_process(t), how)
        leave(t, code)
        gone(t, pids)
        no_scratch(top)
        os.remove(os.path.join(top, "pids"))


def test_endless_output(top):
    write(top, "flood.sqt", 'int main() { while (true) { print("flood flood flood"); } return 0; }\n')
    t = opened(top)
    click_on(t, "flood.sqt")
    t.wait_for("int main()", "symbols")
    t.send("r")
    t.wait_for("m Monitor", "the console")
    t.send("o")
    t.wait_for("older lines dropped", "a bounded output")
    memory = resident(t.pid)
    t.wait_for(lambda: resident(t.pid) > 0 and t.find("older lines"), "still drawn")
    began = time.monotonic()
    while time.monotonic() - began < 1.0:
        t.read(0.05)
    assert resident(t.pid) - memory < 150_000, f"the screen grew: {memory} -> {resident(t.pid)} KiB"
    began = time.monotonic()
    t.send("s")
    t.wait_for("stopped, exit", "keys still arrive")
    assert time.monotonic() - began < 5, "stopping took too long"
    t.send("q")
    leave(t)


def test_check_and_jump(top):
    write(top, "lib.sqt", "export int f() {\n    return missing;\n}\n")
    write(top, "bad.sqt", 'import { f } from "lib.sqt";\n\nint main() {\n    let a : int = "s";\n    return f();\n}\n')
    t = opened(top)
    click_on(t, "bad.sqt")
    t.wait_for("int main()", "symbols")
    t.send("c")
    t.wait_for("exit 1 after", "check")
    click_on(t, "lib.sqt:2:")
    t.wait_for(lambda: t.find("return missing;") and t.find("▶"), "the line in the other file")
    t.send("o")
    t.wait_for("bad.sqt:4:", "back to the list")
    # the arrows step from diagnostic to diagnostic, from the one chosen before
    t.send("\x1b[A\r")
    t.wait_for('let a : int = "s";', "enter on a diagnostic")
    t.send("q")
    leave(t)


def test_build_bench_and_extern(top):
    write(top, "native.sqt", 'extern "libc.so.6" {\n    int getpid();\n}\n\nint main() {\n    print(getpid() > 0);\n    return 7;\n}\n')
    write(top, "taken.sqt", "int main() { return 0; }\n")
    write(top, "taken", "my notes\n")
    t = opened(top)
    click_on(t, "native.sqt")
    t.wait_for("int main()", "symbols")
    t.send("r")
    t.wait_for("exit 7 after", "an extern program runs")
    t.send("o")
    t.wait_for("true", "its output")
    t.send("b")
    t.wait_for("build: exit 0", "build")
    assert os.access(os.path.join(top, "native"), os.X_OK)
    t.send("n")
    answer(t)
    t.wait_for("bench: exit", "bench")
    click_on(t, "taken.sqt")
    t.wait_for("return 0;", "the other file")
    t.send("b")
    t.wait_for("not built", "someone's file is kept")
    assert open(os.path.join(top, "taken")).read() == "my notes\n"
    t.send("q")
    leave(t)
    no_scratch(top)


if __name__ == "__main__":
    run(globals())

# The laboratory in a pseudo terminal: measuring a program, its tabs, the editor, the report.
import os

from support import run, menu, leave, click_on, write, HERE, answer, HAS_LAB

SUITE = "laboratory tests"

PROGRAM = """int busy(n : int) {
    let s : int = 0;
    for (let i : int = 0; i < n; i += 1) { s = (s * 31 + i) % 1000003; }
    return s;
}

int main() {
    let jobs : channel<int> = channel<int>(1);
    let done : channel<int> = channel<int>(64);
    spawn worker(jobs, done);
    for (let i : int = 0; i < 20; i += 1) { jobs.send(100000); }
    jobs.close();
    for (let i : int = 0; i < 20; i += 1) { let x : int = done.receive() ?? 0; }
    print("all done");
    return 0;
}

void worker(jobs : channel<int>, done : channel<int>) {
    for (const j : int in jobs) { done.send(busy(j)); }
}
"""

ENDLESS = """int main() {
    let i : long = 0;
    while (true) { i += 1; if (i % 100000000 == 0) { print("tick"); } }
    return 0;
}
"""


def measure(top, name, source, columns=120, rows=36, **environment):
    """The laboratory on `source`, the only program of a folder of its own."""
    folder = os.path.join(top, "only")
    scratch = os.path.join(top, "tmp")
    os.makedirs(folder, exist_ok=True)
    os.makedirs(scratch, exist_ok=True)
    write(folder, name, source)
    t = menu(folder, columns, rows, TMPDIR=scratch, **environment)
    for _ in range(4):
        t.send("\x1b[B")
    t.send("\r")
    t.wait_for(f"$ saqut lab {name}", "the options")
    t.send("\r")
    return t, folder, scratch


def clean(scratch):
    left = os.listdir(scratch)
    assert not left, f"left behind: {left}"


def test_tabs_of_a_measured_run(top):
    t, folder, scratch = measure(top, "work.sqt", PROGRAM)
    t.wait_for("exit 0 after", "the run")
    t.wait_for("slower than a normal run", "the note")
    t.wait_for("busy", "the busiest path is open")
    for key, shown in (("2", "senders waited longest at"), ("3", "Threads were ready"),
                       ("4", "no C function"), ("5", "allocations, bytes, function"),
                       ("6", "all done"), ("7", "largest functions"), ("1", "waited")):
        t.send(key)
        t.wait_for(shown, f"tab {key}")
    click_on(t, "▾ thread spawned")
    t.wait_for("▸ thread spawned", "closed by hand")
    t.send("/busy\r")
    t.wait_for("▾ worker", "search shows the way")
    t.wait_for(lambda: not t.find("main thread"), "what does not match to go")
    t.send("\x1b")
    t.wait_for("▸ thread spawned", "the search is cleared and the tree is as left")
    t.send("\x1b")
    t.wait_for("▶ Start", "back to the options")
    t.send("q")
    leave(t)
    clean(scratch)


def test_report_is_not_written_over(top):
    t, folder, scratch = measure(top, "work.sqt", PROGRAM)
    t.wait_for("exit 0 after", "the run")
    write(folder, "report.txt", "mine\n")
    t.send("w")
    t.wait_for("write the report to: report.txt", "the question")
    t.send("\r")
    t.wait_for("is there already", "asked before writing over")
    t.send("n")
    t.wait_for("write the report to", "back to the name")
    assert open(os.path.join(folder, "report.txt")).read() == "mine\n"
    t.send("\x7f\x7f\x7fmd\r")
    t.wait_for("report written to report.md", "another name")
    assert "call tree" in open(os.path.join(folder, "report.md")).read()
    t.send("w\r")
    t.wait_for("is there already", "asked again")
    t.send("y")
    t.wait_for("report written to report.txt", "with a yes")
    assert "call tree" in open(os.path.join(folder, "report.txt")).read()
    t.send("q")
    leave(t)
    clean(scratch)


def test_editor_and_back(top):
    notes = os.path.join(top, "notes")
    t, folder, scratch = measure(top, "work.sqt", PROGRAM,
                                 EDITOR=os.path.join(HERE, "fake-editor"), EDITOR_NOTES=notes)
    t.wait_for("exit 0 after", "the run")
    click_on(t, "worker  work.sqt")
    t.send("e")
    t.wait_for("FAKE EDITOR", "the editor has the screen")
    t.send("typed in the editor\r")
    t.wait_for(lambda: len(open(notes).read().split("\n")) > 2, "the editor to end")
    t.wait_for(lambda: 1049 in t.modes, "the screen is back")
    said = open(notes).read().split("\n")
    assert said[0].startswith("+") and said[0].endswith("/work.sqt"), said
    assert said[1] == "typed in the editor", said
    t.send("2")
    t.wait_for("created", "keys reach the screen again")
    t.send("1")
    t.send("\r")
    t.wait_for("tab panel", "enter shows the line in the project")
    t.wait_for("void worker", "the source")
    t.send("\x1b")
    t.wait_for("1 Calls", "esc returns to the laboratory")
    t.send("q")
    leave(t)
    clean(scratch)


def test_no_editor_opens_the_project(top):
    t, folder, scratch = measure(top, "work.sqt", PROGRAM, EDITOR="")
    t.wait_for("exit 0 after", "the run")
    click_on(t, "worker  work.sqt")
    t.send("e")
    t.wait_for("tab panel", "the project")
    t.send("q")
    leave(t)
    clean(scratch)


def test_stop_and_quit_while_measuring(top):
    for how in ("s", "q"):
        t, folder, scratch = measure(top, "endless.sqt", ENDLESS)
        t.wait_for("▾ main thread", "a live picture")
        t.send("w")
        t.wait_for("written when the program ends", "no report yet")
        t.send("\x1b")
        t.wait_for("still running", "esc keeps it in sight")
        if how == "s":
            t.send("s")
            t.wait_for("stopped, exit", "stopped")
            t.wait_for("▾ main thread", "the last picture stays")
            t.send("w")
            t.wait_for("write the report to", "a stopped program has a report")
            t.send("\r")
            t.wait_for("report written to report.txt", "written")
            report = open(os.path.join(folder, "report.txt")).read()
            assert "call tree" in report, report[:200]
        t.send("q")
        leave(t)
        clean(scratch)


def test_a_program_that_cannot_be_stopped_politely(top):
    # it takes the signal itself and goes on: no report, and `s` still ends it
    deaf = """import { signals, SIGTERM } from "process";

int main() {
    let got : channel<int> = signals([SIGTERM]) catch e { return 1; };
    let i : long = 0;
    while (true) { i += 1; }
    return 0;
}
"""
    t, folder, scratch = measure(top, "deaf.sqt", deaf)
    t.wait_for("▾ main thread", "a live picture")
    t.send("s")
    t.wait_for("stopped, exit 137", "killed after the wait")
    t.send("w")
    t.wait_for("killed before writing", "no report")
    t.send("q")
    leave(t)
    clean(scratch)


def test_waiting_places_and_waiting_now(top):
    stuck = """int main() {
    let jobs : channel<int> = channel<int>(1);
    jobs.send(1);
    spawn late(jobs);
    jobs.send(2);
    jobs.send(3);
    return 0;
}

void late(jobs : channel<int>) {
    let i : long = 0;
    while (true) { i += 1; }
}
"""
    t, folder, scratch = measure(top, "stuck.sqt", stuck, EDITOR="")
    t.wait_for("main thread", "a live picture")
    t.send("2")
    t.wait_for("senders waited longest at", "the place while it still waits")
    t.wait_for("#1      1", "one sender waits now")
    click_on(t, "waits  main  stuck.sqt:5")
    t.wait_for("tab panel", "the line in the project")
    t.send("\x1b")
    t.wait_for("created", "back")
    t.send("s")
    t.wait_for("stopped, exit", "stopped")
    t.send("q")
    leave(t)
    clean(scratch)


def test_panic_and_compile_error(top):
    t, folder, scratch = measure(top, "bad.sqt",
                                 'int main() {\n    let a : int[] = [1];\n    return a[5];\n}\n')
    t.wait_for("exit 101 after", "a panic")
    t.wait_for("panic: array index out of bounds", "the message, without asking")
    t.send("1")
    t.wait_for("main thread", "what was measured stays")
    t.send("\x1b")
    t.wait_for("▶ Start", "options")
    write(folder, "bad.sqt", "int main( {\n")
    t.send("\r")
    t.wait_for("exit 1 after", "a compile error: no live file")
    t.wait_for("error:", "the diagnostics")
    t.send("1")
    t.wait_for("the program did not start", "no measurements")
    t.send("q")
    leave(t)
    clean(scratch)


def test_small_window(top):
    t, folder, scratch = measure(top, "work.sqt", PROGRAM, 60, 18)
    t.wait_for("exit 0 after", "the run")
    t.wait_for("busy", "the tree fits")
    t.send("2")
    t.wait_for("created", "channels fit")
    t.resize(40, 10)
    t.wait_for("too small", "too small")
    t.resize(60, 18)
    t.wait_for("created", "back")
    t.send("q")
    leave(t)


def check_menu_without_laboratory(top):
    """The entry is there and says why it does nothing; nothing points to it."""
    folder = os.path.join(top, "only")
    os.makedirs(folder)
    write(folder, "busy.sqt", PROGRAM)
    t = menu(folder)
    t.wait_for("Profiling", "the entry")
    click_on(t, "Profiling")
    t.wait_for("Profiling needs a newer saqut", "the sentence")
    t.wait_for("saqut --help lists", "still the menu")
    for _ in range(4):
        t.send("\x1b[B")
    t.send("\r")
    t.wait_for("Profiling needs a newer saqut", "by the keys too")
    assert not t.find("saqut lab")
    t.send("\x1b[A\r")
    t.wait_for("$ saqut bench", "the bench page")
    t.send("\r")
    answer(t)
    t.wait_for("exit 0 after", "benched", 120)
    t.wait_for("median", "the result")
    assert not t.find("Profiling"), "nothing points to the laboratory"
    t.send("q")
    leave(t)


if __name__ == "__main__":
    if HAS_LAB:
        run(globals())
    else:
        run({"SUITE": "laboratory tests (no lab)",
             "test_menu_without_laboratory": check_menu_without_laboratory})

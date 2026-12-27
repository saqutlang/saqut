# Bench in a pseudo terminal: the result with the profile, without it, a program that does not
# compile or ends in a panic, stopping it.
import os
import re

from support import run, menu, opened, leave, click_on, write, answer, HAS_LAB

SUITE = "bench tests"

BUSY = """int crunch(n : int) {
    let s : int = 0;
    for (let i : int = 0; i < n; i += 1) { s = (s * 31 + i) % 1000003; }
    return s;
}

int main() {
    let sum : int = 0;
    for (let i : int = 0; i < 60; i += 1) { sum = (sum + crunch(500000)) % 1000; }
    print(sum);
    return 0;
}
"""


# the line under a result: to the laboratory when there is one
NOTE = "Profiling in the menu" if HAS_LAB else "t: compare -O0 / -O3"


def options(top, name, source, **environment):
    folder = os.path.join(top, "only")
    os.makedirs(folder, exist_ok=True)
    write(folder, name, source)
    t = menu(folder, **environment)
    for _ in range(3):
        t.send("\x1b[B")
    t.send("\r")
    t.wait_for(f"$ saqut bench {name} --profile", "the profile is on")
    return t, folder


def test_the_result_and_its_lines(top):
    t, folder = options(top, "busy.sqt", BUSY, EDITOR="")
    t.send("\r")
    answer(t)
    t.wait_for("exit 0 after", "benched")
    t.wait_for("median", "the times")
    t.wait_for("where the time goes", "the shares")
    t.wait_for(NOTE, "the way to the measured run")
    t.wait_for("% ━", "a bar")
    t.send("o")
    # the raw line, whatever the share is; the result view draws it as "99 % ━━━  your code"
    t.wait_for(lambda: any(re.search(r"your code +\d+%", t.line(row)) for row in range(t.rows)),
               "the raw text")
    t.wait_for(lambda: not t.find("% ━"), "the output is plain text")
    t.send("m")
    t.wait_for(NOTE, "the result again")
    t.send("\x1b[B\r")
    t.wait_for("tab panel", "the line of the function")
    t.wait_for("int crunch", "its source")
    t.send("\x1b")
    t.wait_for(NOTE, "back to the result")
    click_on(t, "crunch ")
    t.wait_for("tab panel", "a click opens it too")
    t.send("q")
    leave(t)


def test_profile_off_and_project_key(top):
    t, folder = options(top, "busy.sqt", BUSY)
    click_on(t, "Profile ")
    t.wait_for(lambda: t.find("$ saqut bench busy.sqt") and not t.find("--profile"), "off")
    t.send("\x1b[A")
    click_on(t, "▶ Start")
    answer(t)
    t.wait_for("exit 0 after", "benched")
    t.wait_for("median", "the times")
    assert not t.find("where the time goes")
    t.send("\x1b")
    t.wait_for("▶ Start", "options")
    t.send("\x1b")
    t.wait_for("saqut --help lists", "menu")
    t.send("\x1b[A\x1b[A\x1b[A\r")
    t.wait_for("tab panel", "project")
    click_on(t, "busy.sqt")
    t.wait_for("int main()", "symbols")
    t.send("n")
    answer(t)
    t.wait_for("saqut bench busy.sqt --profile", "n profiles")
    t.wait_for("where the time goes", "the result")
    t.send("q")
    leave(t)


def test_compile_error_and_panic(top):
    t, folder = options(top, "bad.sqt", "int main( {\n")
    t.send("\r")
    answer(t)
    t.wait_for("exit 1 after", "not compiled")
    t.wait_for("error:", "the diagnostics, in the output")
    write(folder, "bad.sqt", "int main() { let a : int[] = [1]; return a[4]; }\n")
    t.send("\x1b")
    t.wait_for("▶ Start", "options")
    t.send("\r")
    answer(t)
    t.wait_for("exit 101 after", "panic")
    t.wait_for("nothing is measured", "what saQut says")
    t.wait_for("panic: array index out of bounds", "and the panic")
    t.send("q")
    leave(t)


def test_stop(top):
    t, folder = options(top, "endless.sqt", "int main() { while (true) { } return 0; }\n")
    t.send("\r")
    answer(t)
    t.wait_for("running", "running")
    t.wait_for("the result comes at the end", "nothing yet")
    t.send("s")
    t.wait_for("stopped, exit", "stopped")
    t.send("q")
    leave(t)


if __name__ == "__main__":
    run(globals())

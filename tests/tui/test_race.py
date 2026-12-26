# The end of a command against the watcher beside it, with the screen's own signal made late, so
# that a watcher that still lives has all the time to remove what the screen is about to use.
import os

from support import run, opened, menu, leave, click_on, write, HERE, HAS_LAB

SUITE = "race tests"

LATE = {"PATH": os.path.join(HERE, "slow-kill") + os.pathsep + os.environ["PATH"]}

SHORT = 'int main() { print("said by the program"); return 0; }\n'


def test_the_compiled_program_is_there_to_run(top):
    write(top, "short.sqt", SHORT)
    t = opened(top, **LATE)
    click_on(t, "short.sqt")
    t.wait_for("int main()", "symbols")
    for turn in range(3):
        t.send("r")
        t.wait_for("exit 0 after", f"run {turn}")
        t.wait_for("said by the program", f"the output of run {turn}, without asking")
        t.send("c")
        t.wait_for("check: exit 0", "check")
    t.send("q")
    leave(t)


def test_the_report_is_there_to_read(top):
    folder = os.path.join(top, "only")
    os.makedirs(folder)
    write(folder, "short.sqt", SHORT)
    t = menu(folder, **LATE)
    for _ in range(4):
        t.send("\x1b[B")
    t.send("\r")
    if not HAS_LAB:
        t.wait_for("Profiling needs a newer saqut", "there is no report to lose")
        t.send("q")
        leave(t)
        return
    t.wait_for("$ saqut lab short.sqt", "the options")
    t.send("\r")
    t.wait_for("exit 0 after", "measured")
    t.send("w")
    t.wait_for("write the report to", "the report was read before it was removed")
    t.send("\x1b")
    t.wait_for("esc back", "the question is left")
    t.send("q")
    leave(t)


if __name__ == "__main__":
    run(globals())

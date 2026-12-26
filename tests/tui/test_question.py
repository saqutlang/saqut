# Before a bench runs the program the screen asks how often; nothing runs without an answer.
import os

from support import run, menu, leave, click_on, write, answer

SUITE = "question tests"

COUNTED = """import { appendFile } from "fs";
int main() {
    appendFile("ran.txt", "x\\n" as byte[]) catch e {
        return 9;
    };
    return 0;
}
"""


def lines(folder):
    path = os.path.join(folder, "ran.txt")
    if not os.path.exists(path):
        return 0
    with open(path) as file:
        return len(file.readlines())


def bench_page(top):
    folder = os.path.join(top, "only")
    os.makedirs(folder)
    write(folder, "counted.sqt", COUNTED)
    t = menu(folder)
    for _ in range(3):
        t.send("\x1b[B")
    t.send("\r")
    t.wait_for("$ saqut bench counted.sqt --profile", "the bench page")
    click_on(t, "Profile ")
    t.wait_for(lambda: not t.find("--profile"), "without the profile")
    t.send("\x1b[B\r")
    return t, folder


def test_escape_runs_nothing(top):
    t, folder = bench_page(top)
    t.wait_for("How many times may the program run?", "the question")
    t.wait_for("happens that many times", "what it means")
    t.wait_for("counted.sqt --runs 10", "ten is selected")
    t.send("\x1b")
    t.wait_for(lambda: not t.find("How many times"), "closed")
    t.wait_for("▶ Start", "still the options")
    assert lines(folder) == 0, "nothing ran"
    t.send("q")
    leave(t)
    assert lines(folder) == 0


def test_the_chosen_number_runs(top):
    t, folder = bench_page(top)
    answer(t, "\x1b[A")
    t.wait_for("counted.sqt --runs 1 ", "once, in the command")
    assert lines(folder) == 0, "not before Enter"
    t.send("\r")
    t.wait_for("exit 0 after", "benched")
    t.wait_for("1 run at -O3", "once")
    assert lines(folder) == 1, lines(folder)
    t.send("\x1b")
    t.wait_for("▶ Start", "options")
    t.send("\r")
    t.wait_for("How many times", "asked again")
    t.wait_for("counted.sqt --runs 1 ", "the last answer is selected")
    click_on(t, "1000 times")
    t.wait_for("1000 runs at -O3", "a thousand", 120)
    assert lines(folder) == 1001, lines(folder)
    t.send("q")
    leave(t)


def test_once_with_too_few_samples(top):
    folder = os.path.join(top, "only")
    os.makedirs(folder)
    write(folder, "counted.sqt", COUNTED)
    t = menu(folder)
    t.send("\r")
    t.wait_for("tab panel", "project")
    click_on(t, "counted.sqt")
    t.wait_for("int main()", "source")
    t.send("n")
    answer(t, "\x1b[A\r")
    t.wait_for("Profiling counts every call in a single run", "the other way")
    assert lines(folder) == 1, lines(folder)
    t.send("q")
    leave(t)


if __name__ == "__main__":
    run(globals())

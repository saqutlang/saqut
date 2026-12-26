# The full screens in a pseudo terminal: what a build made, the runs of a bench, comparing, and
# what was optimized.
import os

from support import run, menu, leave, click_on, write, answer, HAS_RUNS

SUITE = "result tests"

SOURCE = """int main() {
    let s : int = 0;
    for (let i : int = 0; i < 1000; i += 1) { s = (s * 31 + i) % 1000003; }
    print(s);
    return 0;
}
"""


def project_with(top, **environment):
    write(top, "app.sqt", SOURCE)
    t = menu(top, **environment)
    t.send("\r")
    t.wait_for("tab panel", "project")
    click_on(t, "app.sqt")
    t.wait_for("int main()", "the source")
    return t


def test_build_and_compare(top):
    temporary = os.path.join(top, "temporary")
    os.makedirs(temporary)
    t = project_with(top, TMPDIR=temporary)
    t.send("b")
    t.wait_for("exit 0 after", "built")
    t.wait_for("processor   v1 (default) · -O3", "what was built")
    t.wait_for("bytes", "its size")
    t.wait_for("LLVM optimize", "the stages")
    t.wait_for("% ━", "bars")
    t.send("t")
    t.wait_for("processor level", "the table")
    t.wait_for("v3         -O3", "the last build", 120)
    # the one file is the launcher's own
    t.wait_for(lambda: not [e for e in os.scandir(temporary) if e.is_dir()], "no folder is left")
    t.send("q")
    leave(t)


def test_runs_and_two_levels(top):
    t = project_with(top)
    t.send("n")
    answer(t)
    t.wait_for("exit 0 after", "benched", 120)
    t.wait_for("median", "a result is read from its top")
    if HAS_RUNS:
        t.wait_for("run ", "each run")
    assert not t.find("SAQUT_BENCH_RUNS"), "the command is the plain one"
    t.send("t")
    t.wait_for("twice that in all" if HAS_RUNS else "the program runs 20 times", "compare asks too")
    answer(t)
    t.wait_for("10 runs at -O0", "the first level", 120)
    t.wait_for("10 runs at -O3", "the second", 120)
    t.send("q")
    leave(t)


def test_why_and_run_totals(top):
    t = project_with(top)
    t.send("y")
    t.wait_for("saqut ir app.sqt --why", "the command")
    t.wait_for("exit 0 after", "reported")
    t.wait_for("        + ", "what was done")
    write(top, "app.sqt", """import { sleep } from "thread";
int main() { sleep(600); print("done"); return 0; }
""")
    t.send("r")
    t.wait_for("processor time", "the totals", 120)
    t.wait_for("peak memory", "memory")
    t.send("q")
    leave(t)


if __name__ == "__main__":
    run(globals())

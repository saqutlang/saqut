# Opens the screen in a pseudo terminal, uses it with keys and the mouse, and checks that the
# terminal comes back and no process is left.
import os
import signal
import subprocess
import time

from support import run, opened, leave, click_on, screen_process, write, cpu_ticks, HERE, LAUNCHER, SAQUT, SHOP
from terminal import LIMIT, Terminal

SUITE = "screen tests"


def test_tree_symbols_and_source(top):
    t = opened(top)
    t.wait_for("saQut 2", "the version in the corner")
    click_on(t, "shop.sqt")
    t.wait_for("class Cart", "symbols")
    t.wait_for("int lastOne()", "the last symbol")
    click_on(t, "int lastOne()")
    t.wait_for("int lastOne() {", "the source line of the symbol")
    assert t.find("▶"), "the line is not marked"
    # the file changes on disk: symbols and source follow
    with open(os.path.join(top, "shop.sqt"), "w") as file:
        file.write("int renamed() { return 1; }\nint main() { return 0; }\n")
    t.wait_for("int renamed()", "reload")
    # broken code: the old symbols stay, the error is counted
    with open(os.path.join(top, "shop.sqt"), "w") as file:
        file.write("int main() { let y = ; return 0; }\n")
    t.wait_for("1 error", "the error count")
    os.remove(os.path.join(top, "shop.sqt"))
    t.wait_for("cannot be read", "a file removed while shown")
    t.send("q")
    leave(t)
    project_file = os.path.join(top, "shop.sqt")
    with open(project_file, "w") as file:
        file.write(SHOP)


def test_keys_split_sequences_and_wheel(top):
    t = opened(top)
    for _ in range(2):
        t.send("\x1b")
        t.send("[B")
    t.send("\r")
    t.wait_for("class Cart", "arrows cut in two still move")
    t.send("\x1b[C\x1b[C")
    column, row = t.find("enum Payment {")
    t.wheel(column, row, count=400)
    t.wait_for("int main() {", "a fast wheel")
    t.send("\x1b[<64;1;1M" * 50 + "\x1b[200~\x1b[?9z")
    t.send("\x03")
    leave(t)


def test_hostile_folder_and_file(top):
    t = opened(top)
    click_on(t, "locked")
    t.wait_for("unreadable (EACCES)", "a folder without permission")
    click_on(t, "wide.sqt")
    t.wait_for("漢字", "wide letters")
    t.wait_for("int main()", "symbols of a file with broken bytes")
    assert t.find("�[2J"), "the escape in the file was not replaced"
    t.send("q")
    leave(t)


def test_sizes(top):
    t = opened(top)
    for size in ((1, 1), (40, 10), (59, 18)):
        t.resize(*size)
        t.send("\x1b[B")
        if size[0] > 1:
            t.wait_for("too small", f"{size}")
    t.resize(60, 18)
    t.wait_for("q quit", "one pane at 60x18")
    assert not t.find("symbols"), "two panes on a narrow screen"
    t.send("\t")
    t.wait_for("choose a .sqt", "the next pane")
    t.resize(90, 24)
    t.wait_for("choose a .sqt", "two panes")
    t.wait_for("build", "the folder beside it")
    t.send("q")
    leave(t)


def test_signals_give_the_terminal_back(top):
    for number in (signal.SIGTERM, signal.SIGHUP, signal.SIGINT):
        t = opened(top)
        os.kill(t.pid, number)
        leave(t, 128 + number)


def test_suspend(top):
    t = opened(top)
    t.send("\x1a")
    t.wait_for(lambda: 1049 not in t.modes, "the screen to be left")
    t.wait_for(lambda: open(f"/proc/{t.pid}/stat").read().rsplit(") ", 1)[1][0] == "T", "stopped")
    os.killpg(t.pid, signal.SIGCONT)
    t.wait_for(lambda: 1049 in t.modes and t.find("q quit"), "drawn again")
    t.send("q")
    leave(t)


def test_crash_of_the_screen(top):
    t = opened(top)
    os.kill(screen_process(t), signal.SIGKILL)
    leave(t, 137)


def test_panic(top):
    t = Terminal([LAUNCHER, top], 120, 36,
                 environment={"SAQUT": os.path.join(HERE, "panic-saqut"), "REAL_SAQUT": SAQUT,
                              "SAQUT_TUI_BINARY": ""})
    leave(t, 101)
    after = t.output.rsplit(b"\x1b[?1049l", 1)[1]
    assert b"panic: array index out of bounds" in after, "the message is lost"


def test_without_a_terminal(top):
    result = subprocess.run([LAUNCHER, top], capture_output=True, stdin=subprocess.DEVNULL,
                            env={**os.environ, "SAQUT": SAQUT}, timeout=LIMIT)
    assert result.returncode == 2 and b"usage: saqut" in result.stdout, result
    assert b"\x1b" not in result.stdout


def test_no_color_and_idle(top):
    t = opened(top, NO_COLOR="1")
    t.send("\x1b[B")
    t.wait_for(lambda: b"\x1b[0;1;7m" in t.output, "reverse video marks the selection")
    assert b"38;2;" not in t.output and b"38;5;" not in t.output, "colors despite NO_COLOR"
    # once nothing moves, nothing is written
    deadline = time.monotonic() + LIMIT
    while t.read(0.4):
        assert time.monotonic() < deadline, "the idle screen keeps writing"
    before = cpu_ticks(t.pid)
    t.read(0.5)
    used = cpu_ticks(t.pid) - before
    assert used <= 2, f"the idle screen used {used} ticks in half a second"
    t.send("q")
    leave(t)


def test_welcome_hover_and_focus_refresh(top):
    t = opened(top)
    t.wait_for("2 .sqt files in this folder", "the welcome")
    t.wait_for("choose a .sqt file", "no target yet")
    # the sweep ends and the clock stops
    deadline = time.monotonic() + LIMIT
    while t.read(0.4):
        assert time.monotonic() < deadline, "the welcome never rests"
    column, row = t.find("████")
    before = len(t.output)
    t.send(f"\x1b[<35;{column + 1};{row + 1}M")
    t.wait_for(lambda: len(t.output) > before + 200, "the pointer starts the sweep again")
    t.click(*t.find("Run"))
    t.wait_for("choose a .sqt file first", "a button without a file")
    write(top, "later.sqt", "int main() { return 0; }\n")
    t.send("\x1b[I")
    t.wait_for("later.sqt", "read again when the window gets the focus")
    t.send("q")
    leave(t)


if __name__ == "__main__":
    run(globals())

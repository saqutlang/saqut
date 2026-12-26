# The menu and what it leads to: choosing with keys and the mouse, the command each choice writes,
# running it, the documentation.
import os
import time

from support import run, menu, leave, click_on, write, LAUNCHER, SAQUT, HAS_LAB
from terminal import LIMIT, Terminal

SUITE = "menu tests"

LOOP = """int main() {
    print("looping");
    while (true) {
    }
    return 0;
}
"""


def down(terminal, count):
    for _ in range(count):
        terminal.send("\x1b[B")


def escape(terminal, shown):
    terminal.send("\x1b")
    terminal.wait_for(shown, f"esc to {shown}")


HOME = "saqut --help lists every command"


def test_menu_keys_mouse_and_back(top):
    t = menu(top)
    for name in ("Project", "Run", "Build", "Bench", "Profiling", "Docs"):
        assert t.find(name), name
    t.send("\r")
    t.wait_for("tab panel", "project")
    escape(t, HOME)
    click_on(t, "compile to an executable")
    t.wait_for("Build: choose a file", "two files: the list comes first")
    escape(t, HOME)
    click_on(t, "read the saQut documentation")
    t.wait_for("Search", "docs")
    escape(t, HOME)
    # the logo answers the pointer
    deadline = time.monotonic() + LIMIT
    while t.read(0.4):
        assert time.monotonic() < deadline, "the menu never rests"
    column, row = next(found for found in (t.find("████"), t.find("▀▀▄")) if found)
    before = len(t.output)
    t.send(f"\x1b[<35;{column + 1};{row + 1}M")
    t.wait_for(lambda: len(t.output) > before + 200, "the pointer starts the sweep")
    t.send("q")
    leave(t)


def test_build_options_write_the_command(top):
    write(top, "my app.sqt", "int main() { return 0; }\n")
    t = menu(top)
    down(t, 2)
    t.send("\r")
    click_on(t, "my app.sqt")
    t.wait_for("$ saqut build 'my app.sqt' -o 'my app'", "the defaults")
    for text in ("v1", "v2", "v3", "v4", "native"):
        assert t.find(text), text
    click_on(t, "○ v3")
    t.wait_for("-o 'my app' --cpu v3", "a processor")
    click_on(t, " -O1 ")
    t.wait_for("--cpu v3 --trace -O1", "a level")
    click_on(t, "Output name")
    t.send("-q")
    t.wait_for("-o 'my app-q' --cpu v3 --trace -O1", "q is a letter of the name")
    t.send("\x7f\x7f")
    t.wait_for("-o 'my app' --cpu", "erased")
    click_on(t, "▶ Start")
    t.wait_for("exit 0 after", "built")
    assert os.access(os.path.join(top, "my app"), os.X_OK)
    escape(t, "Output name")
    assert t.find("--cpu v3 --trace -O1"), "the options are kept"
    escape(t, HOME)
    # the file is remembered for the next command
    t.send("\x1b[B\r")
    t.wait_for("$ saqut bench 'my app.sqt'", "remembered")
    escape(t, HOME)
    t.send("\x1b[B\r")
    if HAS_LAB:
        t.wait_for("$ saqut lab 'my app.sqt'", "profiling")
        t.send("\r")
        t.wait_for("exit 0 after", "measured")
    else:
        t.wait_for("Profiling needs a newer saqut", "no laboratory")
    t.send("q")
    leave(t)


def test_one_file_and_no_file(top):
    empty = os.path.join(top, "empty")
    os.makedirs(empty)
    t = menu(empty)
    down(t, 1)
    t.send("\r")
    t.wait_for("there is no .sqt file in this folder", "nothing to run")
    t.send("\r\x1b[B")
    escape(t, HOME)
    write(empty, "only.sqt", "int main() { return 3; }\n")
    t.send("\r")
    t.wait_for("$ saqut run only.sqt", "the only file is chosen already")
    t.send("\r")
    t.wait_for("exit 3 after", "run")
    t.send("\r")
    t.wait_for("$ saqut run only.sqt", "back to the options")
    t.send("q")
    leave(t)


def test_escape_and_quit_while_running(top):
    write(top, "loop.sqt", LOOP)
    for quit_now in (False, True):
        t = menu(top)
        down(t, 1)
        t.send("\r")
        click_on(t, "loop.sqt")
        t.wait_for("$ saqut run loop.sqt", "options")
        t.send("\r")
        t.wait_for("compiled in", "running")
        t.wait_for("threads", "measurements")
        t.send("\x1b")
        t.wait_for("still running", "esc does not hide a running program")
        if not quit_now:
            t.send("s")
            t.wait_for("stopped, exit", "stopped")
            escape(t, "$ saqut run loop.sqt")
        t.send("q")
        leave(t)
        left = [name for name in os.listdir(top) if name.startswith(".saqut-tui-")]
        assert not left, left


def test_docs_read_and_search(top):
    t = menu(top)
    down(t, 5)
    t.send("\r")
    t.wait_for("hello-world", "topics")
    down(t, 1)
    t.send("\r")
    t.wait_for("$ saqut docs ", "a page and its command")
    for _ in range(3):
        t.send("\x1b[6~")
    t.send("\x1b[D")
    t.send("/readFile\r")
    t.wait_for("$ saqut docs readFile", "searched")
    t.wait_for("readFile", "the answer")
    t.send("/zzzz\r")
    t.wait_for("no topic or function named", "nothing found")
    t.send("/q zq")
    t.wait_for("Search q zq", "q is a letter in the box")
    escape(t, "/ search")
    t.send("q")
    leave(t)


def test_small_window(top):
    write(top, "my app.sqt", "int main() { return 0; }\n")
    t = menu(top, 60, 18)
    for name in ("Project", "Docs"):
        assert t.find(name), name
    down(t, 2)
    t.send("\r")
    click_on(t, "my app.sqt")
    t.wait_for("▶ Start", "the button fits")
    t.wait_for("saqut build 'my app.sqt' -o 'my app'", "the command fits")
    t.resize(30, 8)
    t.wait_for("too small", "too small")
    t.send("q")
    leave(t)


def test_started_on_a_file(top):
    t = Terminal([LAUNCHER, os.path.join(top, "shop.sqt")], 120, 36,
                 environment={"SAQUT": SAQUT, "COLORTERM": "truecolor"})
    t.wait_for("class Cart", "the project with the file")
    t.send("\x1b")
    t.wait_for(HOME, "esc to the menu")
    down(t, 1)
    t.send("\r")
    t.wait_for("$ saqut run shop.sqt", "the file is remembered")
    t.send("q")
    leave(t)


if __name__ == "__main__":
    run(globals())

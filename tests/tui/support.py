# What the screen tests share: starting the screen in a pseudo terminal, and the runner.
import os
import signal
import subprocess
import sys
import tempfile
import time

from terminal import LIMIT, Terminal

HERE = os.path.dirname(os.path.abspath(__file__))
LAUNCHER = os.path.join(HERE, "..", "..", "tools", "tui", "saqut-tui")
SAQUT = os.environ["SAQUT"]
# what this compiler can do: the screen is tested with what it has and with what it lacks
_HELP = subprocess.run([SAQUT, "--help"], capture_output=True, text=True, timeout=60).stdout
HAS_LAB = any(line.startswith("  lab ") for line in _HELP.splitlines())
HAS_RUNS = any(line.startswith("  --runs ") for line in _HELP.splitlines())
SHOP = """enum Payment { Cash, Card }

class Cart {
    public int total() {
        return 1;
    }
}
""" + "\n" * 60 + """int lastOne() {
    return 2;
}

int main() {
    return 0;
}
"""


def project(top):
    os.makedirs(os.path.join(top, "build"))
    os.makedirs(os.path.join(top, "locked"))
    os.chmod(os.path.join(top, "locked"), 0)
    with open(os.path.join(top, "shop.sqt"), "w") as file:
        file.write(SHOP)
    with open(os.path.join(top, "wide.sqt"), "wb") as file:
        file.write("// 漢字 é \x1b[2J\nint main() { return 0; }\n".encode() + b"// \xff\xfe\n")


def start(top, columns=120, rows=36, **environment):
    terminal = Terminal([LAUNCHER, top], columns, rows,
                        environment={"SAQUT": SAQUT, "COLORTERM": "truecolor", **environment})
    return terminal


def menu(top, *arguments, **environment):
    """The screen as it opens: the menu."""
    terminal = start(top, *arguments, **environment)
    terminal.wait_for("saqut --help lists every command", "the menu")
    return terminal


def opened(top, *arguments, **environment):
    """The project screen, through the menu."""
    terminal = menu(top, *arguments, **environment)
    terminal.send("\r")
    terminal.wait_for("tab panel", "the project")
    return terminal


def leave(terminal, code=0):
    assert terminal.wait_exit() == code, f"exit {terminal.status}\n{terminal.output[-600:]!r}"
    terminal.check_restored()


def answer(terminal, keys="\r"):
    """A bench asks how often the program may run; Enter takes the selected answer."""
    terminal.wait_for("esc do not run", "the question")
    terminal.send(keys)


def click_on(terminal, text):
    terminal.wait_for(text, text)
    terminal.click(*terminal.find(text))


def screen_process(terminal):
    """The number of the screen's own process, below the launcher."""
    program = os.environ.get("SAQUT_TUI_BINARY") or "screen.sqt"
    for name in os.listdir("/proc"):
        if not name.isdigit() or int(name) == terminal.pid:
            continue
        try:
            command = open(f"/proc/{name}/cmdline", "rb").read()
            session = os.getsid(int(name))
        except OSError:
            continue
        if session == terminal.pid and program.encode() in command:
            return int(name)
    raise AssertionError("the screen process is not there")


def write(top, name, text):
    with open(os.path.join(top, name), "w") as file:
        file.write(text)


def cpu_ticks(session):
    total = 0
    for name in os.listdir("/proc"):
        if not name.isdigit():
            continue
        try:
            with open(f"/proc/{name}/stat") as file:
                fields = file.read().rsplit(") ", 1)[1].split()
        except OSError:
            continue
        if int(fields[3]) == session:
            total += int(fields[11]) + int(fields[12])
    return total


def run(namespace):
    """Runs every `test_*` of the module, each in a folder of its own."""
    tests = [value for name, value in sorted(namespace.items()) if name.startswith("test_")]
    failed = 0
    for test in tests:
        with tempfile.TemporaryDirectory() as top:
            project(top)
            made = []
            original = Terminal.__init__

            def remember(self, *arguments, **keywords):
                original(self, *arguments, **keywords)
                made.append(self)

            Terminal.__init__ = remember
            began = time.monotonic()
            try:
                test(top)
                print(f"ok   {test.__name__} ({time.monotonic() - began:.1f}s)")
            except Exception as problem:  # one failing test must not hide the others
                failed += 1
                print(f"FAIL {test.__name__}: {problem}")
            finally:
                Terminal.__init__ = original
                for terminal in made:
                    terminal.close()
                os.chmod(os.path.join(top, "locked"), 0o755)
    print(f"{namespace['SUITE']}: {len(tests) - failed} passed, {failed} failed")
    sys.exit(1 if failed else 0)

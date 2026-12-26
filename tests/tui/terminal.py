# A pseudo terminal for the screen tests: starts a command in it, keeps a picture of what it shows,
# and waits for conditions, never for a fixed time.
import fcntl
import os
import pty
import re
import select
import signal
import struct
import termios
import time
import unicodedata

LIMIT = 20.0
SEQUENCE = re.compile(rb"\x1b\[([?<0-9;]*)([@-~])|\x1b[()][A-Z0-9]|\x1b[=>78]")


class Terminal:
    def __init__(self, command, columns=120, rows=36, directory=None, environment=None):
        self.columns, self.rows = columns, rows
        self.output = b""
        self.parsed = 0
        self.modes = set()
        self.clear()
        self.row = self.column = 0
        self.primary = None  # the other screen, while the alternate one is shown
        self.status = None
        master, slave = pty.openpty()
        self.master, self.slave = master, slave
        self.set_size(columns, rows)
        self.settings = termios.tcgetattr(slave)
        self.pid = os.fork()
        if self.pid == 0:
            os.setsid()
            fcntl.ioctl(slave, termios.TIOCSCTTY, 0)
            for descriptor in (0, 1, 2):
                os.dup2(slave, descriptor)
            os.close(master)
            os.close(slave)
            if directory:
                os.chdir(directory)
            os.execvpe(command[0], command, {**os.environ, **(environment or {})})

    def clear(self):
        self.cells = [[" "] * self.columns for _ in range(self.rows)]

    def set_size(self, columns, rows):
        fcntl.ioctl(self.master, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))

    def resize(self, columns, rows):
        self.columns, self.rows = columns, rows
        self.clear()
        self.primary = None
        self.set_size(columns, rows)

    def send(self, data):
        os.write(self.master, data.encode() if isinstance(data, str) else data)

    def click(self, column, row):
        self.send(f"\x1b[<0;{column + 1};{row + 1}M\x1b[<0;{column + 1};{row + 1}m")

    def wheel(self, column, row, down=True, count=1):
        self.send(f"\x1b[<{65 if down else 64};{column + 1};{row + 1}M" * count)

    def switch_screen(self, alternate):
        """As a terminal does for 1049: the alternate screen starts empty, and leaving it brings
        back the other one with its cursor."""
        if alternate and 1049 not in self.modes:
            self.primary = (self.cells, self.row, self.column)
            self.clear()
            self.row = self.column = 0
        elif not alternate and 1049 in self.modes:
            if self.primary:
                self.cells, self.row, self.column = self.primary
            else:
                self.clear()
                self.row = self.column = 0
            self.primary = None

    def put(self, text):
        for letter in text:
            if letter == "\r":
                self.column = 0
            elif letter == "\n":
                self.row += 1
            elif unicodedata.combining(letter):
                continue
            else:
                width = 2 if unicodedata.east_asian_width(letter) in "WF" else 1
                if self.row < self.rows and self.column < self.columns:
                    self.cells[self.row][self.column] = letter
                    if width == 2 and self.column + 1 < self.columns:
                        self.cells[self.row][self.column + 1] = ""
                self.column += width

    def parse(self):
        data = self.output[self.parsed:]
        position = 0
        while position < len(data):
            escape = data.find(b"\x1b", position)
            end = len(data) if escape < 0 else escape
            chunk = data[position:end]
            # leave an unfinished letter for the next read
            while chunk:
                try:
                    self.put(chunk.decode())
                    break
                except UnicodeDecodeError as problem:
                    if problem.end == len(chunk) and escape < 0:
                        self.parsed += position + problem.start
                        self.put(chunk[:problem.start].decode("utf-8", "replace"))
                        return
                    self.put(chunk.decode("utf-8", "replace"))
                    break
            position = end
            if escape < 0:
                break
            match = SEQUENCE.match(data, position)
            if not match:
                if len(data) - position < 32:
                    break
                position += 1
                continue
            parameters, final = match.group(1), match.group(2)
            if final == b"H":
                numbers = [int(n) for n in (parameters or b"1;1").split(b";")]
                self.row, self.column = numbers[0] - 1, numbers[1] - 1
            elif final == b"J":
                self.clear()
            elif final in (b"h", b"l") and parameters.startswith(b"?"):
                for mode in parameters[1:].split(b";"):
                    if int(mode) == 1049:
                        self.switch_screen(final == b"h")
                    (self.modes.add if final == b"h" else self.modes.discard)(int(mode))
            position = match.end()
        self.parsed += position

    def read(self, seconds):
        ready, _, _ = select.select([self.master], [], [], seconds)
        if not ready:
            return False
        try:
            data = os.read(self.master, 65536)
        except OSError:
            return False
        self.output += data
        self.parse()
        return bool(data)

    def text(self):
        return "\n".join("".join(row) for row in self.cells)

    def line(self, row):
        return "".join(self.cells[row])

    def find(self, text):
        for row in range(self.rows):
            column = self.line(row).find(text)
            if column >= 0:
                return column, row
        return None

    def wait_for(self, condition, what, limit=LIMIT):
        deadline = time.monotonic() + limit
        while True:
            if isinstance(condition, str):
                if self.find(condition):
                    return
            elif condition():
                return
            left = deadline - time.monotonic()
            if left <= 0:
                raise AssertionError(f"timed out waiting for {what}\n{self.text()}\n{self.output[-400:]!r}")
            if not self.read(min(left, 0.05)) and self.exited():
                self.read(0)
                if (self.find(condition) if isinstance(condition, str) else condition()):
                    return
                raise AssertionError(f"ended while waiting for {what}: {self.status}\n{self.output[-600:]!r}")

    def exited(self):
        if self.status is None:
            pid, status = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                self.status = os.waitstatus_to_exitcode(status)
        return self.status is not None

    def wait_exit(self, limit=LIMIT):
        deadline = time.monotonic() + limit
        while not self.exited():
            self.read(0.02)
            if time.monotonic() > deadline:
                raise AssertionError(f"did not end\n{self.text()}")
        while self.read(0.05):
            pass
        return self.status

    # The terminal is as it was before: line settings, screen modes, and nobody left running.
    def check_restored(self):
        assert termios.tcgetattr(self.slave) == self.settings, "terminal settings differ"
        assert not self.modes & {1049, 1000, 1002, 1006}, f"modes left on: {self.modes}"
        assert 25 in self.modes, "cursor left hidden"
        left = session_processes(self.pid)
        assert not left, f"processes left: {left}"

    def close(self):
        if not self.exited():
            for pid in session_processes(self.pid):
                try:
                    os.kill(pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
            try:  # it may have ended in between
                os.kill(self.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            os.waitpid(self.pid, 0)
        os.close(self.master)
        os.close(self.slave)


def session_processes(session):
    found = []
    for name in os.listdir("/proc"):
        if not name.isdigit():
            continue
        try:
            with open(f"/proc/{name}/stat") as file:
                fields = file.read().rsplit(") ", 1)[1].split()
        except OSError:
            continue
        if int(fields[3]) == session and fields[0] != "Z":
            found.append(int(name))
    return found

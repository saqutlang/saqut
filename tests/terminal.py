#!/usr/bin/env python3
"""Raw mode, `read` of "stdin" and `size` of "terminal" (DECISIONS.md K-153) over a real
pseudo-terminal, under run and ahead of time. After every way a program ends the terminal setting
is compared with the one before. Stops only processes started here.
usage: tests/terminal.py <saqut>
"""
import fcntl
import os
import pty
import resource
import select
import signal
import struct
import subprocess
import sys
import tempfile
import termios
import time
from pathlib import Path

FAILURES = []
CHECKS = 0

HEAD = """
import { read, readLine } from "stdin";
import { setRaw, size, Size } from "terminal";
import { sleep } from "thread";
import { exit, signals } from "process";

string show(data : byte[]) {
    let text : string = "[";
    for (let i : int = 0; i < data.length; i += 1) {
        if (i > 0) { text = text + ","; }
        text = text + (data[i] as string);
    }
    return text + "]";
}
string key(max : int) {
    let data : byte[] = read(max) catch e {
        print(e.message);
        exit(9);
        yield [];
    };
    return show(data);
}
void raw(on : bool) {
    setRaw(on) catch e {
        print(e.message);
        exit(9);
    };
}
string line() {
    let next : opt<string> = readLine() catch e {
        exit(9);
        yield null;
    };
    return next ?? "end";
}
"""

# prints every read until one starts with `q`
KEYS = """
int main() {
    raw(true);
    print("ready");
    while (true) {
        let got : string = key(64);
        print(got);
        if (got == "[113]" || got == "[]") { break; }
    }
    return 0;
}
"""


def check(name, expected, got):
    global CHECKS
    CHECKS += 1
    if expected != got:
        FAILURES.append(name)
        print("  [FAIL] terminal: %s: expected %r, got %r" % (name, expected, got))


# an ASan build takes these signals before the program does
SIGNALS_TO_PROGRAM = "handle_sigbus=0:handle_sigfpe=0"


class Terminal:
    """A program on a new pseudo-terminal, which is its controlling one."""

    def __init__(self, command, columns=80, rows=24, environment=None, redirect=()):
        self.master, self.slave = pty.openpty()
        self.resize(columns, rows)
        self.before = termios.tcgetattr(self.slave)
        self.output = b""

        slave = self.slave

        def controlling():
            os.setsid()
            fcntl.ioctl(slave, termios.TIOCSCTTY, 0)
            resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

        streams = {"stdin": self.slave, "stdout": self.slave, "stderr": self.slave}
        streams.update(dict(redirect))
        self.process = subprocess.Popen(command, preexec_fn=controlling,
                                        env=dict(os.environ, ASAN_OPTIONS=SIGNALS_TO_PROGRAM,
                                                 **(environment or {})), **streams)

    def resize(self, columns, rows):
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))

    def pump(self, seconds):
        if select.select([self.master], [], [], seconds)[0]:
            self.output += os.read(self.master, 65536)

    def text(self):
        return self.output.decode("utf-8", "replace").replace("\r\n", "\n")

    def expect(self, wanted, seconds=15):
        """Waits for `wanted`, takes the output up to its end and returns it."""
        end = time.time() + seconds
        while wanted not in self.text() and time.time() < end:
            self.pump(0.05)
            if self.process.poll() is not None:
                self.drain()
                break
        text = self.text()
        at = text.find(wanted)
        if at < 0:
            return "missing %r in %r" % (wanted, text[-300:])
        self.output = text[at + len(wanted):].encode()
        return text[:at + len(wanted)]

    def send(self, data):
        while data:
            data = data[os.write(self.master, data):]

    def drain(self):
        while select.select([self.master], [], [], 0.05)[0]:
            self.output += os.read(self.master, 65536)

    def finish(self, name, code, seconds=30):
        """Waits for the end; checks the exit code and that the terminal is as before."""
        end = time.time() + seconds
        while self.process.poll() is None and time.time() < end:
            self.pump(0.05)
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()
        self.drain()
        check(name + ": exit", code, self.process.returncode)
        check(name + ": terminal restored", self.before, termios.tcgetattr(self.slave))
        os.close(self.master)
        os.close(self.slave)


# HEAD with only those imports that `body` needs: an unused one is a warning
def head_for(body):
    head = HEAD
    if "sleep(" not in body:
        head = head.replace('import { sleep } from "thread";\n', "")
    if "signals(" not in body:
        head = head.replace("exit, signals", "exit")
    return head


class Programs:
    def __init__(self, saqut, work):
        self.saqut, self.work, self.built = saqut, work, {}

    def commands(self, name, body):
        """The program under `run` and ahead of time."""
        source = self.work / (name + ".sqt")
        binary = self.work / name
        if name not in self.built:
            source.write_text(head_for(body) + body)
            done = subprocess.run([self.saqut, "build", str(source), "-o", str(binary)],
                                  capture_output=True, text=True, timeout=300)
            self.built[name] = done.returncode == 0
            check(name + ": builds", "", "" if done.returncode == 0 else done.stdout + done.stderr)
        yield "run", [self.saqut, str(source)]
        if self.built[name]:
            yield "build", [str(binary)]


def keys(programs):
    for mode, command in programs.commands("keys", KEYS):
        name = "keys " + mode
        t = Terminal(command)
        t.expect("ready\n")
        flags = termios.tcgetattr(t.slave)
        check(name + ": output processing stays", True, bool(flags[1] & termios.OPOST))
        cases = [("one key without Enter", b"a", "[97]"), ("Ctrl+C is a byte", b"\x03", "[3]"),
                 ("Ctrl+Z", b"\x1a", "[26]"), ("Ctrl+backslash", b"\x1c", "[28]"),
                 ("Ctrl+S", b"\x13", "[19]"), ("Ctrl+Q", b"\x11", "[17]"),
                 ("Ctrl+D", b"\x04", "[4]"), ("Ctrl+V", b"\x16", "[22]"),
                 ("Enter is 13", b"\r", "[13]"), ("newline stays", b"\n", "[10]"),
                 ("eighth bit", b"\xff", "[255]"), ("an arrow in one read", b"\x1b[A", "[27,91,65]")]
        for what, data, shown in cases:
            t.send(data)
            # nothing but the program's line: no echo
            check(name + ": " + what, shown + "\n", t.expect(shown + "\n"))
        t.send(b"q")
        t.finish(name, 0)


def pending(programs):
    body = """
int main() {
    print("cooked");
    sleep(700);
    raw(true);
    print(key(64));
    return 0;
}
"""
    for mode, command in programs.commands("pending", body):
        t = Terminal(command)
        t.expect("cooked\n")
        t.send(b"abc")
        check("typed before setRaw is kept " + mode, True, "[97,98,99]" in t.expect("99]"))
        t.finish("pending " + mode, 0)


def paste(programs):
    body = """
int main() {
    raw(true);
    print("ready");
    let total : int = 0;
    let sum : int = 0;
    let largest : int = 0;
    while (total < 100000) {
        let part : byte[] = read(1000) catch e {
            return 9;
        };
        if (part.length > largest) { largest = part.length; }
        for (let i : int = 0; i < part.length; i += 1) {
            sum = (sum * 31 + (part[i] as int)) % 1000003;
        }
        total += part.length;
    }
    let small : string = "false";
    if (largest <= 1000) { small = "true"; }
    print((total as string) + " " + (sum as string) + " " + small);
    return 0;
}
"""
    data = bytes(33 + i * 7 % 90 for i in range(100000))
    total = 0
    for byte in data:
        total = (total * 31 + byte) % 1000003
    for mode, command in programs.commands("paste", body):
        t = Terminal(command)
        t.expect("ready\n")
        os.set_blocking(t.master, False)
        rest, end = data, time.time() + 60
        while rest and time.time() < end:
            if select.select([], [t.master], [], 0.05)[1]:
                rest = rest[os.write(t.master, rest[:4096]):]
        check("a large paste is whole " + mode, "100000 %d true\n" % total, t.expect("true\n"))
        t.finish("paste " + mode, 0)


def mixed(programs):
    body = """
int main() {
    raw(true);
    print("ready");
    print(line());
    print(key(2));
    print(line());
    print(key(1));
    print(key(64));
    print(line());
    return 0;
}
"""
    wanted = "line1\n[88,89]\nZline2\n[97]\n[98,99]\nlast\n"
    for mode, command in programs.commands("mixed", body):
        t = Terminal(command)
        t.expect("ready\n")
        t.send(b"line1\nXYZline2\nabc")
        check("readLine and read " + mode, wanted[:-5], t.expect("[98,99]\n"))
        t.send(b"last\n")
        check("readLine after read " + mode, "last\n", t.expect("last\n"))
        t.finish("mixed " + mode, 0)
        # the same over a pipe, where everything is there at once
        done = subprocess.run(command, input=b"", capture_output=True, timeout=60)
        check("setRaw on a pipe " + mode,
              (9, b"setRaw: standard input is not a terminal\n"),
              (done.returncode, done.stdout))
    piped = """
int main() {
    print(line());
    print(key(2));
    print(line());
    print(key(1));
    print(key(64));
    print(key(64));
    print(line());
    return 0;
}
"""
    for mode, command in programs.commands("piped", piped):
        done = subprocess.run(command, input=b"line1\nXYZline2\nabc", capture_output=True,
                              timeout=60)
        check("a pipe in pieces " + mode,
              b"line1\n[88,89]\nZline2\n[97]\n[98,99]\n[]\nend\n", done.stdout)


def again(programs):
    body = """
int main() {
    raw(false);
    raw(true);
    raw(true);
    print("one");
    print(key(64));
    raw(false);
    raw(false);
    print("two");
    print(line());
    raw(true);
    print("three");
    print(key(64));
    return 0;
}
"""
    for mode, command in programs.commands("again", body):
        name = "on, off, on " + mode
        t = Terminal(command)
        t.expect("one\n")
        t.send(b"a")
        check(name + ": raw", "[97]\ntwo\n", t.expect("two\n"))
        check(name + ": off gives the old setting", t.before, termios.tcgetattr(t.slave))
        t.send(b"hi\r")
        # the echo of the terminal, then the line as the program got it
        check(name + ": line mode and echo", "hi\nhi\nthree\n", t.expect("three\n"))
        t.send(b"b")
        check(name + ": raw again", "[98]\n", t.expect("[98]\n"))
        t.finish(name, 0)


def waiting(programs):
    body = """
void tick() {
    for (let i : int = 0; i < 5; i += 1) {
        sleep(20);
        print("tick");
    }
    print("ticked");
}
int main() {
    raw(true);
    spawn tick();
    print(key(64));
    return 0;
}
"""
    for mode, command in programs.commands("waiting", body):
        for workers in ("1", "4"):
            name = "a waiting read %s workers=%s" % (mode, workers)
            t = Terminal(command, environment={"SAQUT_WORKERS": workers})
            check(name + ": others run", True, "ticked\n" in t.expect("ticked\n"))
            t.send(b"k")
            check(name + ": then the key", "[107]\n", t.expect("[107]\n"))
            t.finish(name, 0)


def letters(programs):
    body = """
int main() {
    raw(true);
    print("ready");
    print(key(1));
    print(key(1));
    let none : byte[] = read(0) catch e {
        print(e.message);
        yield [];
    };
    return 0;
}
"""
    for mode, command in programs.commands("letters", body):
        t = Terminal(command)
        t.expect("ready\n")
        t.send("ğ".encode())
        check("a letter split by read(1) " + mode, "[196]\n[159]\n", t.expect("[159]\n"))
        check("read(0) " + mode, "read: `max` must be at least 1\n", t.expect("at least 1\n"))
        t.finish("letters " + mode, 0)


def sizes(programs):
    body = """
void tell() {
    let s : Size = size() catch e {
        print(e.message);
        return;
    };
    print((s.columns as string) + "x" + (s.rows as string));
}
int main() {
    raw(true);
    tell();
    print(key(64));
    tell();
    return 0;
}
"""
    alone = """
import { write } from "stderr";
int main() {
    let s : Size = size() catch e {
        print(e.message);
        return 1;
    };
    write((s.columns as string) + "x" + (s.rows as string) + "\\n") catch e {
    };
    return 0;
}
"""
    for mode, command in programs.commands("sizes", body):
        t = Terminal(command, columns=100, rows=40)
        check("size " + mode, "100x40\n", t.expect("100x40\n"))
        t.resize(61, 17)
        t.send(b"k")
        check("the new size " + mode, "[107]\n61x17\n", t.expect("61x17\n"))
        t.finish("sizes " + mode, 0)
        t = Terminal(command, columns=0, rows=0)
        check("size 0 " + mode, True,
              "size: the terminal does not say its size\n" in t.expect("its size\n"))
        t.send(b"k")
        t.finish("size 0 " + mode, 0)
    null = subprocess.DEVNULL
    for mode, command in programs.commands("alone", alone):
        for what, redirect in (("stdin only", {"stdout": null, "stderr": subprocess.PIPE}),
                               ("stderr only", {"stdin": null, "stdout": null})):
            t = Terminal(command, columns=33, rows=11, redirect=redirect.items())
            if "stderr" in redirect:
                out = t.process.communicate(timeout=30)[1].decode()
            else:
                out = t.expect("33x11\n")
            check("size, %s %s" % (what, mode), "33x11\n", out)
            t.finish("size %s %s" % (what, mode), 0)


ENDS = {
    "return": ("    return 0;\n", 0),
    "exit": ("    exit(7);\n    return 0;\n", 7),
    "error": ("    let none : byte[] = read(0) catch e {\n        return 4;\n    };\n"
              "    return 0;\n", 4),
    "panic": ("    let a : int[] = [];\n    return a[3];\n", 101),
    "overflow": ("    return down(0);\n", 101),
    "deadlock": ("    let c : channel<int> = channel<int>(0);\n    return c.receive() ?? 0;\n",
                 101),
    "panic in a thread": ("    spawn fails();\n    sleep(100);\n    return 0;\n", None),
    "overflow in a thread": ("    spawn deep();\n    sleep(300);\n    return 0;\n", None),
    "exit in a thread": ("    spawn leaves();\n    print(key(64));\n    return 0;\n", 5),
}

ENDING = """
int down(n : int) {
    return down(n + 1) * 3 + 1;
}
void fails() {
    let a : int[] = [];
    print(a[3]);
}
void deep() {
    print(down(0));
}
void leaves() {
    sleep(50);
    exit(5);
}
"""


def endings(programs):
    for index, (what, (body, code)) in enumerate(ENDS.items()):
        source = ENDING + 'int main() {\n    raw(true);\n    print("ready");\n' + body + "}\n"
        for mode, command in programs.commands("end%d" % index, source):
            name = "%s %s" % (what, mode)
            expected = code
            if expected is None:  # what the program gives without raw mode
                plain = self_code(programs, "plain%d" % index, source, mode)
                expected = plain
            t = Terminal(command)
            check(name + ": ready", True, "ready\n" in t.expect("ready\n"))
            t.finish(name, expected)


def self_code(programs, name, source, mode):
    commands = dict(programs.commands(name, source.replace("    raw(true);\n", "")))
    return subprocess.run(commands[mode], capture_output=True, timeout=60).returncode


def signalled(programs):
    for mode, command in programs.commands("keys", KEYS):
        for number in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP, signal.SIGQUIT,
                       signal.SIGABRT, signal.SIGBUS, signal.SIGFPE, signal.SIGILL,
                       signal.SIGUSR1, signal.SIGALRM, signal.SIGSEGV):
            name = "%s %s" % (number.name, mode)
            t = Terminal(command)
            t.expect("ready\n")
            t.process.send_signal(number)
            if number == signal.SIGSEGV:  # a sent one is passed over once, raw mode stays
                t.pump(0.3)
                t.send(b"a")
                check(name + ": the first is passed over", "[97]\n", t.expect("[97]\n"))
                check(name + ": still raw", 0, termios.tcgetattr(t.slave)[3] & termios.ICANON)
                t.process.send_signal(number)
            t.finish(name, -number)


def listening(programs):
    """A program that subscribes to SIGINT lives, and its terminal stays raw."""
    for order, first, second in (("subscribe first", "listen", "on"),
                                 ("raw first", "on", "listen")):
        steps = {"listen": "    let c : channel<int> = signals([2]) catch e {\n"
                           "        return 9;\n    };\n",
                 "on": "    raw(true);\n"}
        body = ("int main() {\n" + steps[first] + steps[second] + """    print("ready");
    print("got " + ((c.receive() ?? -1) as string));
    print(key(64));
    c.close();
    print("closed");
    print(key(64));
    return 0;
}
""")
        for mode, command in programs.commands("listen_" + first, body):
            name = "SIGINT listened to, %s %s" % (order, mode)
            t = Terminal(command)
            t.expect("ready\n")
            t.process.send_signal(signal.SIGINT)
            check(name + ": received", "got 2\n", t.expect("got 2\n"))
            check(name + ": still raw", 0, termios.tcgetattr(t.slave)[3] & termios.ICANON)
            t.send(b"a")
            check(name + ": closed", "[97]\nclosed\n", t.expect("closed\n"))
            t.process.send_signal(signal.SIGINT)
            t.finish(name + ", after close", -signal.SIGINT)


def waiting_main(programs):
    """`main` has returned: the first Ctrl+C of the outside is passed over, the second ends."""
    source = """
void stay() {
    print(key(64));
}
int main() {
    raw(true);
    spawn stay();
    print("ready");
    return 0;
}
"""
    for mode, command in programs.commands("stay", source):
        t = Terminal(command)
        t.expect("ready\n")
        time.sleep(0.3)
        t.process.send_signal(signal.SIGINT)
        time.sleep(0.3)
        check("first SIGINT while main waits " + mode, None, t.process.poll())
        t.process.send_signal(signal.SIGINT)
        t.finish("second SIGINT while main waits " + mode, 130)


def background(programs):
    """A raw program moved to the background and ended is not stopped by SIGTTOU."""
    helper = """
import fcntl, os, signal, sys, termios, time
os.setsid()
fcntl.ioctl(0, termios.TIOCSCTTY, 0)
signal.signal(signal.SIGTTOU, signal.SIG_IGN)
go, ready = os.pipe()
child = os.fork()
if child == 0:
    os.setpgid(0, 0)
    os.read(go, 1)
    signal.signal(signal.SIGTTOU, signal.SIG_DFL)
    os.execv(sys.argv[1], sys.argv[1:])
os.setpgid(child, child)
os.tcsetpgrp(0, child)
os.write(ready, b"g")
while termios.tcgetattr(0)[3] & termios.ICANON:
    time.sleep(0.01)
time.sleep(0.2)
os.tcsetpgrp(0, os.getpgrp())
os.kill(child, signal.SIGTERM)
for _ in range(500):
    done, status = os.waitpid(child, os.WNOHANG | os.WUNTRACED)
    if done:
        print("stopped" if os.WIFSTOPPED(status) else "signal %d" % os.WTERMSIG(status))
        break
    time.sleep(0.01)
else:
    print("no end")
if not done or os.WIFSTOPPED(status):
    os.kill(child, signal.SIGKILL)
"""
    for mode, command in programs.commands("keys", KEYS):
        master, slave = pty.openpty()
        before = termios.tcgetattr(slave)
        process = subprocess.Popen([sys.executable, "-I", "-c", helper] + command, stdin=slave,
                                   stdout=slave, stderr=slave)
        output, end = b"", time.time() + 30
        while process.poll() is None and time.time() < end:
            if select.select([master], [], [], 0.05)[0]:
                output += os.read(master, 4096)
        while select.select([master], [], [], 0.05)[0]:
            output += os.read(master, 4096)
        if process.poll() is None:
            process.kill()
            process.wait()
        check("ended in the background " + mode, True, b"signal 15" in output)
        check("restored from the background " + mode, before, termios.tcgetattr(slave))
        os.close(master)
        os.close(slave)


def untouched(programs):
    """A program that never used raw mode gets no handler."""
    source = """
int main() {
    raw(false);
    print("ready");
    print(line());
    return 0;
}
"""
    for mode, command in programs.commands("untouched", source):
        t = Terminal(command)
        t.expect("ready\n")
        status = Path("/proc/%d/status" % t.process.pid).read_text()
        caught = int(status.split("SigCgt:")[1].split()[0], 16)
        taken = [n for n in (signal.SIGHUP, signal.SIGINT, signal.SIGQUIT, signal.SIGTERM,
                             signal.SIGUSR1) if caught >> (n - 1) & 1]
        check("no handlers without raw mode " + mode, [], taken)
        t.process.send_signal(signal.SIGTERM)
        t.finish("untouched " + mode, -signal.SIGTERM)


def example(saqut):
    source = str(Path(__file__).resolve().parent.parent / "examples" / "keys.sqt")
    for end in (b"q", b"\x03"):
        t = Terminal([saqut, source], columns=90, rows=30)
        check("example: head", True, "terminal: 90 x 30\n" in t.expect("ends\n"))
        for data, shown in ((b"\x1b[A", "Up"), (b"\x1b[D", "Left"), (b"\r", "Enter"),
                            (b"\x01", "Ctrl+A"), (b"x", "x"), ("ğ".encode(), "ğ")):
            t.send(data)
            check("example: " + shown, shown + "\n", t.expect(shown + "\n"))
        t.send(end)
        t.finish("example, ended by %r" % end, 0)


def main():
    saqut = os.path.abspath(sys.argv[1])
    with tempfile.TemporaryDirectory() as directory:
        os.chdir(directory)
        programs = Programs(saqut, Path(directory))
        for test in (keys, pending, paste, mixed, again, waiting, letters, sizes, endings,
                     signalled, listening, waiting_main, background, untouched):
            test(programs)
        example(saqut)
    print("terminal tests: %d checks, %d failed" % (CHECKS, len(FAILURES)))
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())

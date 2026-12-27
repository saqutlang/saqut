#!/usr/bin/env python3
"""What of "net" needs a look from outside: the `--debug` line, running out of descriptors, eight
workers. Only 127.0.0.1; stops only processes started here.
usage: tests/net.py <saqut>
"""
import os
import re
import resource
import select
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

SQT = Path(__file__).resolve().parent / "sqt"
FAILURES = []

LEFT_OPEN = """
import { tcpListen, tcpConnect, Connection, Listener } from "net";
Result<void> run() {
    let server : Listener = tcpListen("127.0.0.1", 0)?;
    let NAME : Connection = tcpConnect("127.0.0.1", server.port, 2000)?;
    %s
    return;
}
int main() {
    run() catch e {
        print(e.message);
        return 7;
    };
    return 0;
}
"""

# serves every client in a thread of its own until one of them says "q"
ECHO = """
import { tcpListen, Connection, Listener } from "net";
import { write } from "stderr";
void serve(c : Connection, server : Listener) {
    let part : byte[] = c.read(16) catch e {
        yield [];
    };
    c.write(part) catch e {
    };
    let _end : byte[] = c.read(16) catch e {
        yield [];
    };
    c.close();
    if (part.length == 1 && part[0] == 113 as byte) {
        server.close();
    }
}
int main() {
    let server : Listener = tcpListen("127.0.0.1", 0) catch e {
        print(e.message);
        return 1;
    };
    write(server.port as string + "\\n") catch e {
    }; // unbuffered, unlike `print` into a pipe
    while (true) {
        let c : Connection = server.accept() catch e {
            print(e.message);
            return 1;
        } else {
            break;
        };
        spawn serve(c, copy server);
    }
    print("served");
    return 0;
}
"""


def check(name, expected, got):
    if expected != got:
        FAILURES.append("%s: expected %r, got %r" % (name, expected, got))


def run(command, **environment):
    done = subprocess.run(command, capture_output=True, timeout=60,
                          env=dict(os.environ, **environment))
    return done.returncode, done.stdout.decode(), done.stderr.decode()


def unclosed_line(saqut, work):
    cases = {
        "one": ("c.close();", "1 listener was not closed\n"),
        "two": ("let _s : Connection = server.accept()? else { return; };",
                "2 connections and 1 listener were not closed\n"),
        "single": ("server.close();", "1 connection was not closed\n"),
        "none": ("c.close(); server.close();", ""),
    }
    for name, (body, line) in cases.items():
        source = work / (name + ".sqt")
        source.write_text((LEFT_OPEN % body).replace("NAME", "c" if "c.close" in body else "_c"))
        code, _, err = run([saqut, "run", "--debug", str(source)])
        check(name + " --debug exit", 0, code)
        check(name + " --debug line", line,
              "".join(x for x in err.splitlines(True) if "not closed" in x))
        code, _, err = run([saqut, "run", str(source)])
        check(name + " release", (0, ""), (code, err))
        binary = work / name
        code, _, err = run([saqut, "build", str(source), "-o", str(binary), "--debug"])
        check(name + " build", (0, ""), (code, err))
        code, _, err = run([str(binary)], SAQUT_RT_CHECKS="1")
        check(name + " executable line", (0, line),
              (code, "".join(x for x in err.splitlines(True) if "not closed" in x)))


def cpu_seconds(pid):
    fields = Path("/proc/%d/stat" % pid).read_text().rsplit(")", 1)[1].split()
    return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")


def out_of_descriptors(saqut, work):
    source = work / "echo.sqt"
    source.write_text(ECHO)
    # under `run`: an ahead-of-time executable has no mutation switches
    server = subprocess.Popen(
        [saqut, "run", str(source)], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_NOFILE, (24, 24)))
    clients = []
    try:
        ready, _, _ = select.select([server.stderr], [], [], 20)
        port = int(server.stderr.readline()) if ready else 0
        for _ in range(40):
            client = socket.create_connection(("127.0.0.1", port), timeout=10)
            client.sendall(b"x")
            clients.append(client)
        time.sleep(0.3)
        check("emfile: the server goes on", None, server.poll())
        before = cpu_seconds(server.pid)
        time.sleep(1.0)
        check("emfile: it does not spin", True, cpu_seconds(server.pid) - before < 0.3)
        # every client that is served and closed makes room for one that waits
        served = 0
        for client in clients:
            if client.recv(16) == b"x":
                served += 1
            client.close()
        check("emfile: all served", 40, served)
        with socket.create_connection(("127.0.0.1", port), timeout=10) as last:
            last.sendall(b"q")
            last.recv(16)
        out, err = server.communicate(timeout=20)
        check("emfile: end", (0, "served\n", ""), (server.returncode, out.decode(), err.decode()))
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        FAILURES.append("emfile: %s" % error)
    finally:
        for client in clients:
            client.close()
        if server.poll() is None:
            server.kill()
            server.wait()


# a thread opens three connections and, once told, dies of a panic
THREE = """
import { tcpConnect, Connection } from "net";
void die(port : int) {
    let a : Connection = tcpConnect("127.0.0.1", port, 5000) catch e { return; };
    let b : Connection = tcpConnect("127.0.0.1", port, 5000) catch e { return; };
    let c : Connection = tcpConnect("127.0.0.1", port, 5000) catch e { return; };
    a.write("a" as byte[]) catch e { };
    b.write("b" as byte[]) catch e { };
    c.write("c" as byte[]) catch e { };
    a.read(1) catch e { yield []; };
    let none : int[] = [];
    print(none[0]);
}
int main() {
    spawn die(%d);
    return 0;
}
"""


def newest_closed_first(saqut, work):
    """K-162: the order in which the ends of the connections arrive (epoll keeps it)."""
    with socket.create_server(("127.0.0.1", 0)) as server:
        server.settimeout(30)
        source = work / "three.sqt"
        source.write_text(THREE % server.getsockname()[1])
        process = subprocess.Popen([saqut, "run", str(source)], stdout=subprocess.DEVNULL,
                                   stderr=subprocess.DEVNULL)
        names = {}
        order = []
        poll = select.epoll()
        try:
            for _ in range(3):
                connection, _ = server.accept()
                connection.settimeout(30)
                names[connection.fileno()] = (connection.recv(1).decode(), connection)
            for descriptor in names:
                poll.register(descriptor, select.EPOLLIN)
            next(c for name, c in names.values() if name == "a").send(b"g")
            while len(order) < 3:
                events = poll.poll(30)
                if not events:
                    break
                for descriptor, _ in events:
                    order.append(names[descriptor][0])
                    poll.unregister(descriptor)
            check("newest closed first", ["c", "b", "a"], order)
            check("newest closed first: exit", 0, process.wait(30))
        finally:
            poll.close()
            for _, connection in names.values():
                connection.close()
            if process.poll() is None:
                process.kill()
                process.wait()


def eight_workers(saqut):
    for program in sorted(SQT.glob("net_*.sqt")):
        text = program.read_text()
        if '"netprobe"' in text:  # only saqut-tests has it
            continue
        wanted = re.findall(r"^// OUTPUT: (.*)$", text, re.M)
        environment = {"SAQUT_WORKERS": "8"}
        if "// LEAK_EXPECTED" in text:  # a dead thread leaves its memory: a report of ASan builds
            environment["ASAN_OPTIONS"] = "detect_leaks=0"
        code, out, err = run([saqut, "run", str(program)], **environment)
        got = out.splitlines()
        if "// ANY_ORDER" in text or "// KERNEL_ORDER" in text:
            wanted, got = sorted(wanted), sorted(got)
        check("8 workers: " + program.name, (0, wanted), (code, got))
        if code != 0:
            FAILURES.append("8 workers: %s: stderr: %s" % (program.name, err[:3000]))


def main():
    saqut = os.path.abspath(sys.argv[1])
    work = Path(tempfile.mkdtemp(prefix="saqut-net-"))
    try:
        unclosed_line(saqut, work)
        out_of_descriptors(saqut, work)
        newest_closed_first(saqut, work)
        eight_workers(saqut)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    for failure in FAILURES:
        print("  [FAIL] net: " + failure)
    print("net tests: %d failed" % len(FAILURES))
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())

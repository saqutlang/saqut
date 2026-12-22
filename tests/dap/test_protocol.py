"""Attempts to break `saqut dap`: test_protocol.py <saqut> [test name...].

Random requests (fixed seeds), cut off messages, fast control sequences and floods of output: the
adapter answers every request once, ends when its input ends and leaves no program behind."""
import json
import os
import random
import subprocess
import sys
import time

from client import Adapter
from test_dap import BINARY, LOOP, SPIN, breakpoints, frames, main, start, write

PRINTING = """int main() {
    let turns : int = 0;
    while (turns >= 0) {
        print("0123456789012345678901234567890123456789");
        turns = (turns + 1) % 1000;
    }
    return 0;
}
"""


def programs_of(directory):
    """The pids of debugged programs whose command line names a file below `directory`."""
    wanted = os.fsencode(directory)
    found = []
    for entry in os.listdir("/proc"):
        if not entry.isdigit():
            continue
        try:
            with open("/proc/%s/cmdline" % entry, "rb") as file:
                line = file.read()
        except OSError:
            continue
        if b"__debug-target" in line and wanted in line:
            found.append(int(entry))
    return found


def assert_nothing_left(directory):
    end = time.time() + 10
    while programs_of(directory):
        assert time.time() < end, "programs survived: %s" % programs_of(directory)
        time.sleep(0.05)


def junk(random_):
    return random_.choice([None, True, -1, 0, 1, 2, 3, 7, 1000000, 2 ** 62, -2 ** 62, 2 ** 70, 1.5,
                           "", "x", "a.b[0]", "items[", "ğ" * 40, [], [1, "a"], {}, {"x": None}])


def random_arguments(random_, command, path, directory):
    good = {
        "launch": {"program": path, "cwd": directory, "args": ["a"], "env": {"A": "1"},
                   "stopOnEntry": random_.random() < 0.5},
        "setBreakpoints": {"source": {"path": random_.choice([path, "program.sqt", "none.sqt",
                                                              "saqut-std:/array.sqt"])},
                           "breakpoints": [{"line": random_.randrange(-2, 20)}
                                           for _ in range(random_.randrange(4))]},
        "continue": {"threadId": 1}, "next": {"threadId": random_.choice([1, 1, 2, 99])},
        "stepIn": {"threadId": 1}, "stepOut": {"threadId": 1}, "pause": {"threadId": 1},
        "stackTrace": {"threadId": 1, "startFrame": 0, "levels": 5},
        "scopes": {"frameId": random_.randrange(0, 6)},
        "variables": {"variablesReference": random_.randrange(0, 8), "start": 0, "count": 10,
                      "filter": random_.choice(["indexed", "named"])},
        "evaluate": {"expression": random_.choice(["total", "name", "i", "a", "turns", "x.y[1]"]),
                     "frameId": random_.randrange(0, 4)},
    }.get(command, {})
    if random_.random() < 0.6:
        return good
    changed = dict(good)
    for key in list(changed):
        roll = random_.random()
        if roll < 0.25:
            del changed[key]
        elif roll < 0.55:
            changed[key] = junk(random_)
    if random_.random() < 0.1:
        return junk(random_)
    # never a program that is not the test's own
    if command == "launch" and isinstance(changed.get("program"), str):
        changed["program"] = random_.choice([path, path + ".none"])
    if command == "launch" and isinstance(changed.get("cwd"), str):
        changed["cwd"] = random_.choice([directory, directory + "/none", ""])
    return changed


COMMANDS = ["initialize", "launch", "setBreakpoints", "setExceptionBreakpoints",
            "configurationDone", "threads", "stackTrace", "scopes", "variables", "evaluate",
            "continue", "next", "stepIn", "stepOut", "pause", "exceptionInfo", "restart",
            "source", "terminate", "disconnect", "nonsense"]
WEIGHTS = [1, 4, 8, 1, 6, 4, 8, 6, 8, 6, 6, 5, 4, 3, 5, 1, 1, 1, 0.3, 0.2, 1]


def drain(adapter, sent, timeout=60):
    """Reads until every request has its response or the adapter ends; returns the answered."""
    answered = []
    end = time.time() + timeout
    while len(answered) < len(sent):
        try:
            message = adapter._take(end)
        except AssertionError as error:
            assert "the adapter ended" in str(error), error
            break
        if message["type"] == "response":
            answered.append(message["request_seq"])
    return answered


def test_random_requests(directory):
    total = 0
    for seed in range(60):
        random_ = random.Random(seed)
        source = random_.choice([LOOP, SPIN])
        path = write(directory, source)
        adapter = Adapter(BINARY, initialize=False)
        try:
            sent = []
            if random_.random() < 0.8:  # most sessions reach a loaded program
                sent.append(adapter.send("initialize", {}))
                sent.append(adapter.send("launch", {"program": path, "cwd": directory}))
                sent.append(adapter.send("configurationDone"))
            for _ in range(random_.randrange(20, 100)):
                command = random_.choices(COMMANDS, WEIGHTS)[0]
                sent.append(adapter.send(command,
                                         random_arguments(random_, command, path, directory)))
                if random_.random() < 0.05:
                    time.sleep(0.02)
                if command == "disconnect":
                    break
            answered = drain(adapter, sent)
            assert answered == sent, "seed %d: %d sent, %d answered; first missing %s" % (
                seed, len(sent), len(answered), sorted(set(sent) - set(answered))[:3])
            assert adapter.close() == 0, "seed %d: %s" % (seed, adapter.errors())
            total += len(sent)
        finally:
            adapter.kill()
    assert total > 3000, total
    assert_nothing_left(directory)


def test_cut_off_messages(directory):
    path = write(directory, SPIN)
    launch = json.dumps({"seq": 9, "type": "request", "command": "threads"}).encode()
    whole = b"Content-Length: %d\r\n\r\n%s" % (len(launch), launch)
    cuts = [whole[:n] for n in (1, 10, 15, 17, 19, 21, len(whole) - 1)]
    cuts += [b"Content-Length: 999999999999\r\n\r\n", b"Content-Length: -5\r\n\r\n{}",
             b"\r\n\r\n", b"x" * 100000, b"Content-Length: 5\r\n\r\n{}"]
    for cut in cuts:
        adapter = start(directory, SPIN)
        try:
            adapter.process.stdin.write(cut)
            assert adapter.close() == 0, (cut[:40], adapter.errors())
        finally:
            adapter.kill()
    # a message that arrives byte by byte is one message
    adapter = Adapter(BINARY, initialize=False)
    for byte in whole:
        adapter.process.stdin.write(bytes([byte]))
        adapter.process.stdin.flush()
    assert adapter.response(9)["success"]
    assert adapter.close() == 0
    assert os.path.exists(path)
    assert_nothing_left(directory)


def test_fast_control(directory):
    adapter = start(directory, SPIN)
    sent = []
    random_ = random.Random(1)
    for _ in range(600):
        command = random_.choice(["continue", "pause", "setBreakpoints", "next", "stackTrace"])
        arguments = {"threadId": 1}
        if command == "setBreakpoints":
            arguments = {"source": {"path": adapter.path},
                         "breakpoints": random_.choice([[], [{"line": 4}]])}
        sent.append(adapter.send(command, arguments))
    assert drain(adapter, sent) == sent
    # whatever state that left: the program can still be stopped and looked at
    breakpoints(adapter, [])
    adapter.ok("continue", {"threadId": 1})
    adapter.events.clear()
    adapter.ok("pause", {"threadId": 1})
    assert adapter.event("stopped")["reason"] == "pause"
    assert frames(adapter, 1)["stackFrames"][-1]["name"] == "main"
    adapter.ok("continue", {"threadId": 1})
    adapter.ok("disconnect")
    assert adapter.process.wait(timeout=20) == 0
    assert_nothing_left(directory)


def test_endless_output(directory):
    adapter = start(directory, PRINTING)
    while len(adapter.output["stdout"]) < 1000000:
        adapter._take(time.time() + 20)
    begun = time.time()
    adapter.ok("pause", {"threadId": 1})
    assert adapter.event("stopped")["reason"] == "pause"
    assert time.time() - begun < 10, "pause took %.1f s" % (time.time() - begun)
    adapter.ok("continue", {"threadId": 1})
    adapter.ok("disconnect")
    assert adapter.process.wait(timeout=20) == 0
    assert_nothing_left(directory)


def test_reader_gone(directory):
    """The client stops reading and closes its end while the program floods it; stdin stays open."""
    path = write(directory, PRINTING)
    process = subprocess.Popen([BINARY, "dap"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    try:
        for seq, (command, arguments) in enumerate(
                [("initialize", {}), ("launch", {"program": path, "cwd": directory}),
                 ("configurationDone", {})], 1):
            body = json.dumps({"seq": seq, "type": "request", "command": command,
                               "arguments": arguments}).encode()
            process.stdin.write(b"Content-Length: %d\r\n\r\n%s" % (len(body), body))
        process.stdin.flush()
        read = 0
        while read < 200000:
            read += len(process.stdout.read1(65536))
        process.stdout.close()
        assert process.wait(timeout=20) == 0
        assert_nothing_left(directory)
    finally:
        process.kill()
        process.wait()


if __name__ == "__main__":
    sys.exit(main({name: value for name, value in globals().items() if name != "main"}))

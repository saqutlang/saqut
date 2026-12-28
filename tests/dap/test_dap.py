#!/usr/bin/env python3
"""Tests of `saqut dap` over its real stdin/stdout: test_dap.py <saqut> [test name...]."""
import os
import sys
import tempfile
import time
import traceback

from client import Adapter

BINARY = os.path.abspath(sys.argv[1])

LOOP = """int add(a : int, b : int) {
    return a + b;
}

// comment
int main() {
    let total : int = 0;
    let name : string = "héllo";
    for (let i : int = 0; i < 3; i += 1) {
        total = add(total, i);
    }
    print(total as string);
    return 0;
}
"""

SPIN = """int main() {
    let turns : int = 0;
    while (turns >= 0) {
        turns = (turns + 1) % 1000;
    }
    return 0;
}
"""


def write(directory, source, name="program.sqt"):
    path = os.path.join(directory, name)
    with open(path, "w", encoding="utf-8") as file:
        file.write(source)
    return path


def start(directory, source, lines=(), name="program.sqt", launch=None, **initialize):
    """An adapter with the program launched, breakpoints set and configuration done."""
    adapter = Adapter(BINARY, **initialize)
    path = write(directory, source, name)
    adapter.ok("launch", dict({"program": path, "cwd": directory}, **(launch or {})))
    adapter.event("initialized")
    adapter.path = path
    adapter.breakpoints = []
    if lines:
        adapter.breakpoints = breakpoints(adapter, lines)
    adapter.ok("configurationDone")
    return adapter


def breakpoints(adapter, lines, path=None):
    return adapter.ok("setBreakpoints", {"source": {"path": path or adapter.path},
                                         "breakpoints": [{"line": line} for line in lines]}
                      )["breakpoints"]


def frames(adapter, thread, **more):
    return adapter.ok("stackTrace", dict(threadId=thread, **more))


def scope(adapter, frame, name="Locals"):
    scopes = adapter.ok("scopes", {"frameId": frame})["scopes"]
    reference = next(s["variablesReference"] for s in scopes if s["name"] == name)
    return variables(adapter, reference)


def variables(adapter, reference, **more):
    return adapter.ok("variables", dict(variablesReference=reference, **more))["variables"]


def named(items, name):
    return next(item for item in items if item["name"] == name)


def finish(adapter, code=0):
    assert adapter.event("exited") == {"exitCode": code}, adapter.output
    adapter.event("terminated")
    adapter.ok("disconnect")
    assert adapter.close() == 0, adapter.errors()


def test_session(directory):
    adapter = start(directory, LOOP, [10])
    assert adapter.capabilities["supportsConfigurationDoneRequest"]
    assert adapter.breakpoints[0]["verified"] and adapter.breakpoints[0]["line"] == 10
    stop = adapter.event("stopped")
    assert stop["reason"] == "breakpoint" and stop["allThreadsStopped"], stop
    assert stop["hitBreakpointIds"] == [adapter.breakpoints[0]["id"]]
    thread = stop["threadId"]
    assert adapter.ok("threads")["threads"][0]["name"].startswith("main")
    top = frames(adapter, thread)["stackFrames"][0]
    assert (top["name"], top["line"], top["source"]["path"]) == ("main", 10, adapter.path), top
    assert top["column"] >= 1
    local = scope(adapter, top["id"])
    assert named(local, "name")["value"] == '"héllo"', local
    assert named(local, "total") == dict(named(local, "total"), value="0", type="int",
                                         evaluateName="total")
    result = adapter.ok("evaluate", {"expression": "i", "frameId": top["id"], "context": "hover"})
    assert result["result"] == "0" and result["variablesReference"] == 0, result
    for bad in ("missing", "i + 1", "add(1, 2)", "", "name.x", "i[0]"):
        assert adapter.fails("evaluate", {"expression": bad, "frameId": top["id"]}), bad
    memory = scope(adapter, top["id"], "Memory")
    assert named(memory, "live objects")["value"].isdigit(), memory
    assert named(memory, "process memory")["value"].endswith("MiB)"), memory

    adapter.ok("stepIn", {"threadId": thread})
    assert adapter.event("continued")["threadId"] == thread
    assert adapter.event("stopped")["reason"] == "step"
    stack = frames(adapter, thread)
    assert [f["name"] for f in stack["stackFrames"]] == ["add", "main"], stack
    assert stack["totalFrames"] == 2
    second = frames(adapter, thread, startFrame=1, levels=1)
    assert [f["name"] for f in second["stackFrames"]] == ["main"] and second["totalFrames"] == 2
    assert frames(adapter, thread, startFrame=9)["stackFrames"] == []
    # a reference of the previous stop is gone
    adapter.fails("variables", {"variablesReference": 999})
    adapter.ok("stepOut", {"threadId": thread})
    assert adapter.event("stopped")["reason"] == "step"
    assert frames(adapter, thread)["stackFrames"][0]["name"] == "main"
    adapter.ok("next", {"threadId": thread})
    assert adapter.event("stopped")["reason"] == "step"
    breakpoints(adapter, [])
    adapter.ok("continue", {"threadId": thread})
    finish(adapter)
    assert adapter.output["stdout"] == "3\n", adapter.output


def test_stop_on_entry_and_bases(directory):
    adapter = start(directory, LOOP, launch={"stopOnEntry": True},
                    linesStartAt1=False, columnsStartAt1=False)
    stop = adapter.event("stopped")
    assert stop["reason"] == "entry", stop
    assert frames(adapter, stop["threadId"])["stackFrames"][0]["line"] == 6  # line 7, from 0
    moved = breakpoints(adapter, [4, 98])  # a comment slides down; after the end
    assert moved[0]["verified"] and moved[0]["line"] == 6, moved
    assert not moved[1]["verified"] and moved[1]["message"], moved
    breakpoints(adapter, [])
    adapter.ok("continue", {"threadId": 1})
    finish(adapter)


def test_launch_options_and_exit_code(directory):
    adapter = Adapter(BINARY)
    path = write(directory, "int main() {\n    print(\"a\");\n    return 7;\n}\n")
    adapter.ok("launch", {"program": "program.sqt", "cwd": directory, "args": ["x", "y z"],
                          "env": {"SAQUT_DAP_TEST": "1", "REMOVED": None}})
    adapter.event("initialized")
    breakpoints(adapter, [2], path)
    adapter.ok("configurationDone")
    adapter.ok("configurationDone")  # twice: the program is resumed once
    stop = adapter.event("stopped")
    top = frames(adapter, stop["threadId"])["stackFrames"][0]
    assert top["source"]["path"] == path, top  # relative to cwd
    adapter.ok("continue", {"threadId": stop["threadId"]})
    finish(adapter, 7)


def test_compile_error(directory):
    adapter = Adapter(BINARY)
    path = write(directory, "int main() {\n    return missing;\n}\n")
    message = adapter.fails("launch", {"program": path, "cwd": directory})
    assert "missing" in message and "program.sqt" in message, message
    assert adapter.fails("launch", {"program": path + ".none", "cwd": directory})
    assert adapter.fails("launch", {"cwd": directory})
    assert adapter.fails("launch", {"program": path, "cwd": directory + "/none"})
    assert adapter.output == {"stdout": "", "stderr": ""}, adapter.output
    adapter.ok("disconnect")
    assert adapter.close() == 0


def test_panic(directory):
    source = """int main() {
    let items : int[] = [1, 2, 3];
    let at : int = 5;
    print(items[at]);
    return 0;
}
"""
    adapter = start(directory, source)
    stop = adapter.event("stopped")
    assert stop["reason"] == "exception" and "out of bounds" in stop["text"], stop
    assert "out of bounds" in adapter.ok("exceptionInfo",
                                         {"threadId": stop["threadId"]})["description"]
    top = frames(adapter, stop["threadId"])["stackFrames"][0]
    assert (top["name"], top["line"]) == ("main", 4), top
    assert named(scope(adapter, top["id"]), "at")["value"] == "5"
    adapter.ok("continue", {"threadId": stop["threadId"]})
    code = adapter.event("exited")["exitCode"]
    assert code != 0 and "out of bounds" in adapter.output["stderr"], (code, adapter.output)
    adapter.event("terminated")
    adapter.ok("disconnect")
    assert adapter.close() == 0


def test_error_stack(directory):
    source = """Result<int> fail() {
    return Error("boom");
}
Result<int> pass() {
    let n : int = fail()?;
    return n;
}
int main() {
    let e : Error = Error("none");
    pass() catch error { e = error; };
    print(e.stack);
    return 0;
}
"""
    adapter = start(directory, source, [12])
    stop = adapter.event("stopped")
    top = frames(adapter, stop["threadId"])["stackFrames"][0]
    error = named(scope(adapter, top["id"]), "e")
    stack = named(variables(adapter, error["variablesReference"]), "stack")
    assert stack["value"].startswith('"fail (') and "\\npass (" in stack["value"], stack
    assert stack["type"] == "string" and stack["variablesReference"] == 0, stack
    adapter.ok("continue", {"threadId": stop["threadId"]})
    finish(adapter)
    assert stack["value"] == '"%s"' % adapter.output["stdout"].strip().replace("\n", "\\n"), stack


def test_error_type_name(directory):
    source = """struct Box { error : Error; }
int main() {
    let e : Error = Error("boom", ErrorType.LimitReached);
    let w : Error = Error("outer", e);
    let b : Box = {error = Error("first")};
    let kind : ErrorType = w.type;
    print(1);
    return 0;
}
"""
    adapter = start(directory, source, [7])
    stop = adapter.event("stopped")
    top = frames(adapter, stop["threadId"])["stackFrames"][0]
    local = scope(adapter, top["id"])
    assert named(local, "kind")["value"] == "ErrorType.LimitReached", local
    outer = variables(adapter, named(local, "w")["variablesReference"])
    kind = named(outer, "type")
    assert (kind["type"], kind["value"]) == ("ErrorType", "ErrorType.LimitReached"), kind
    cause = variables(adapter, named(outer, "cause")["variablesReference"])
    assert named(cause, "type")["value"] == "ErrorType.LimitReached", cause
    box = variables(adapter, named(local, "b")["variablesReference"])
    assert "type = ErrorType.Other" in named(box, "error")["value"], box
    assert 'stack = "main (' in named(box, "error")["value"], box
    adapter.ok("continue", {"threadId": stop["threadId"]})
    finish(adapter)


def test_standard_frame(directory):
    source = """int main() {
    let items : int[] = [1, 2, 3];
    print(items.removeAt(9));
    return 0;
}
"""
    adapter = start(directory, source)
    stop = adapter.event("stopped")
    assert stop["reason"] == "exception", stop
    stack = frames(adapter, stop["threadId"])["stackFrames"]
    inner, outer = stack[0], stack[-1]
    assert inner["source"]["path"] == "saqut-std:/array.sqt", stack
    assert inner["presentationHint"] == "subtle", inner
    assert outer["source"]["path"] == adapter.path and "presentationHint" not in outer, outer
    # a breakpoint set in the shown standard source
    placed = breakpoints(adapter, [inner["line"]], inner["source"]["path"])
    assert placed[0]["verified"], placed
    adapter.ok("terminate")
    adapter.event("exited")
    adapter.ok("disconnect")
    assert adapter.close() == 0


def test_array_ranges(directory):
    source = """int main() {
    let items : int[] = [];
    for (let i : int = 0; i < 1000; i += 1) {
        items.push(i * 2);
    }
    let none : int[] = [];
    print(items.length + none.length);
    return 0;
}
"""
    adapter = start(directory, source, [7])
    stop = adapter.event("stopped")
    top = frames(adapter, stop["threadId"])["stackFrames"][0]
    local = scope(adapter, top["id"])
    items = named(local, "items")
    assert items["indexedVariables"] == 1000, items
    assert named(local, "none").get("indexedVariables", 0) == 0
    memory = scope(adapter, top["id"], "Memory")
    assert int(named(memory, "live objects")["value"]) >= 2, memory
    part = variables(adapter, items["variablesReference"], filter="indexed", start=990, count=20)
    assert [v["name"] for v in part] == ["[%d]" % i for i in range(990, 1000)], part
    assert part[0]["value"] == "1980" and part[0]["evaluateName"] == "items[990]", part[0]
    assert variables(adapter, items["variablesReference"], filter="named") == []
    assert variables(adapter, items["variablesReference"], start=5000, count=10) == []
    result = adapter.ok("evaluate", {"expression": "items[999]", "frameId": top["id"]})
    assert result["result"] == "1998", result
    assert "range" in adapter.fails("evaluate", {"expression": "items[1000]", "frameId": top["id"]})
    adapter.ok("continue", {"threadId": stop["threadId"]})
    finish(adapter)


def test_pause_and_breakpoint_while_running(directory):
    adapter = start(directory, SPIN)
    time.sleep(0.3)
    # while running: what needs a stopped program fails, the rest answers
    assert adapter.fails("stackTrace", {"threadId": 1})
    assert adapter.fails("evaluate", {"expression": "turns", "frameId": 1})
    for command in ("next", "stepIn", "stepOut"):
        adapter.ok(command, {"threadId": 1})
    assert adapter.ok("threads")["threads"]
    adapter.ok("continue", {"threadId": 1})
    adapter.ok("pause", {"threadId": 1})
    stop = adapter.event("stopped")
    assert stop["reason"] == "pause", stop
    top = frames(adapter, stop["threadId"])["stackFrames"][0]
    assert top["name"] == "main" and 3 <= top["line"] <= 4, top
    adapter.ok("continue", {"threadId": 1})
    assert breakpoints(adapter, [4])[0]["verified"]
    stop = adapter.event("stopped")
    assert stop["reason"] == "breakpoint", stop
    breakpoints(adapter, [])
    adapter.ok("continue", {"threadId": 1})
    time.sleep(0.2)
    adapter.ok("terminate")
    adapter.event("exited")
    adapter.event("terminated")
    assert adapter.ok("disconnect") == {}
    assert adapter.close() == 0


def test_step_while_running(directory):
    adapter = start(directory, SPIN)
    time.sleep(0.3)
    for command in ("next", "stepIn", "stepOut"):
        response = adapter.request(command, {"threadId": 1})
        assert response["success"], response
    adapter.ok("pause", {"threadId": 1})
    assert adapter.event("stopped")["reason"] == "pause"
    adapter.ok("disconnect")


def test_length_and_quiet_hover(directory):
    source = """int main() {
    let numbers : int[] = [4, 5, 6];
    let none : int[] = [];
    let name : string = "h\u00e9llo";
    print(name);
    print(numbers.length + none.length);
    return 0;
}
"""
    adapter = start(directory, source, [5])
    stop = adapter.event("stopped")
    top = frames(adapter, stop["threadId"])["stackFrames"][0]
    for expression, length in (("numbers.length", "3"), ("none.length", "0"), ("name.length", "5")):
        result = adapter.ok("evaluate", {"expression": expression, "frameId": top["id"],
                                         "context": "hover"})
        assert result["result"] == length, (expression, result)
    for context, shown in (("hover", False), ("watch", True), ("repl", True)):
        response = adapter.request("evaluate", {"expression": "numbers.size",
                                                "frameId": top["id"], "context": context})
        assert not response["success"] and "size" in response["message"], response
        assert response["body"]["error"]["showUser"] is shown, (context, response)
    adapter.ok("disconnect")


def test_threads(directory):
    source = """void worker(id : int, done : channel<int>, never : channel<int>) {
    done.send(id);
    let value : int = never.receive() ?? 0;
    done.send(value);
}
int main() {
    let done : channel<int> = channel<int>(8);
    let never : channel<int> = channel<int>(0);
    for (let i : int = 0; i < 3; i += 1) {
        spawn worker(i, done, never);
    }
    let sum : int = 0;
    for (let i : int = 0; i < 3; i += 1) {
        sum += done.receive() ?? 0;
    }
    print(sum);
    never.close();
    return 0;
}
"""
    adapter = start(directory, source, [16])
    stop = adapter.event("stopped")
    threads = adapter.ok("threads")["threads"]
    assert len(threads) == 4 and len({t["id"] for t in threads}) == 4, threads
    workers = [t for t in threads if t["name"].startswith("worker #")]
    assert len(workers) == 3, threads
    for thread in workers:
        names = [f["name"] for f in frames(adapter, thread["id"])["stackFrames"]]
        assert "worker" in names, (thread, names)
    adapter.ok("continue", {"threadId": stop["threadId"]})
    finish(adapter)


def gone(pid, seconds=10):
    end = time.time() + seconds
    while time.time() < end:
        if not os.path.exists("/proc/%d" % pid):
            return True
        time.sleep(0.05)
    return False


def running(directory):
    adapter = start(directory, SPIN)
    time.sleep(0.3)
    children = adapter.children()
    assert len(children) == 1, children
    return adapter, children[0]


def test_stdin_closed(directory):
    adapter, child = running(directory)
    assert adapter.close() == 0, adapter.errors()
    assert gone(child), "the program survived"


def test_disconnect_kills(directory):
    adapter, child = running(directory)
    adapter.ok("disconnect", {"terminateDebuggee": True})
    assert adapter.process.wait(timeout=20) == 0  # without closing stdin
    assert gone(child), "the program survived"


def test_adapter_killed(directory):
    adapter, child = running(directory)
    adapter.kill()
    assert gone(child), "the program survived"


def test_early_and_broken_requests(directory):
    adapter = Adapter(BINARY, initialize=False)
    for command in ("stackTrace", "scopes", "variables", "evaluate", "continue", "next", "pause",
                    "configurationDone", "exceptionInfo", "terminate", "nonsense"):
        assert adapter.fails(command, {"threadId": 1}), command
    adapter.ok("initialize")
    assert adapter.ok("threads")["threads"] == [{"id": 1, "name": "main"}]
    path = write(directory, LOOP)
    early = adapter.ok("setBreakpoints", {"source": {"path": path},
                                          "breakpoints": [{"line": 2}]})["breakpoints"]
    assert not early[0]["verified"], early
    adapter.fails("setBreakpoints", {})
    adapter.ok("setExceptionBreakpoints", {"filters": []})
    # not JSON, not an object, not a request, no command
    for body in (b"{", b"[1,2]", b"17", b'{"type":"event"}', b'{"type":"request","seq":1}',
                 b"[" * 100000):
        adapter.send_body(body)
    adapter.ok("launch", {"program": path, "cwd": directory})
    adapter.fails("launch", {"program": path, "cwd": directory})
    adapter.fails("stackTrace", {"threadId": 1})  # loaded, not yet running
    adapter.ok("disconnect")
    assert adapter.close() == 0
    broken = Adapter(BINARY, initialize=False)
    broken.process.stdin.write(b"Content-Length: nonsense\r\n\r\n")
    assert broken.close() == 0


def test_path_with_spaces_and_turkish(directory):
    folder = os.path.join(directory, "çalışma dizini ğİş")
    os.mkdir(folder)
    adapter = start(folder, LOOP, [12], name="örnek programı.sqt")
    assert adapter.breakpoints[0]["verified"], adapter.breakpoints
    stop = adapter.event("stopped")
    top = frames(adapter, stop["threadId"])["stackFrames"][0]
    assert top["source"] == {"name": "örnek programı.sqt", "path": adapter.path}, top
    adapter.ok("continue", {"threadId": stop["threadId"]})
    finish(adapter)


def test_output_flood(directory):
    source = """int main() {
    for (let i : int = 0; i < 200000; i += 1) {
        print("0123456789012345678901234567890123456789");
    }
    return 0;
}
"""
    adapter = start(directory, source)
    adapter.event("exited", timeout=60)
    text = adapter.output["stdout"]
    assert text.startswith("0123456789") and len(text) <= 200000 * 41
    adapter.event("terminated")
    adapter.ok("disconnect")
    assert adapter.close() == 0


def test_breakpoint_through_other_names(directory):
    """A symbolic link, a relative path and `..` name the same file as the program's own path."""
    link = os.path.join(directory, "link.sqt")
    os.mkdir(os.path.join(directory, "sub"))
    adapter = start(directory, LOOP)
    breakpoints(adapter, [])
    adapter.ok("disconnect")
    assert adapter.close() == 0
    os.symlink(adapter.path, link)
    for other in (link, "program.sqt", os.path.join(directory, "sub", "..", "program.sqt")):
        for program in (adapter.path, link):
            session = Adapter(BINARY)
            session.ok("launch", {"program": program, "cwd": directory})
            session.event("initialized")
            placed = breakpoints(session, [12], other)
            assert placed[0]["verified"], (other, program, placed)
            session.ok("configurationDone")
            stop = session.event("stopped")
            assert stop["hitBreakpointIds"] == [placed[0]["id"]], (other, program, stop)
            # replaced, not added, when the file is named differently
            breakpoints(session, [], adapter.path)
            session.ok("continue", {"threadId": stop["threadId"]})
            finish(session)


def test_two_breakpoints_on_one_line(directory):
    adapter = start(directory, LOOP, [5, 7, 7])  # the comment line slides to line 7 too
    ids = [b["id"] for b in adapter.breakpoints]
    assert [b["line"] for b in adapter.breakpoints] == [7, 7, 7] and len(set(ids)) == 3, ids
    stop = adapter.event("stopped")
    assert sorted(stop["hitBreakpointIds"]) == sorted(ids), stop
    adapter.ok("continue", {"threadId": stop["threadId"]})
    finish(adapter)  # one stop, not three


def test_breakpoint_in_standard_source(directory):
    source = """int main() {
    let items : int[] = [1, 2, 3];
    print(items.removeAt(1));
    print(items.removeAt(9));
    return 0;
}
"""
    adapter = start(directory, source)
    stack = frames(adapter, adapter.event("stopped")["threadId"])["stackFrames"]
    inside = stack[0]
    adapter.ok("disconnect")
    assert adapter.close() == 0
    # the first line of the function that panicked: reached by the first call
    with open(os.path.join(os.path.dirname(__file__), "..", "..", "std", "array.sqt")) as file:
        lines = file.read().splitlines()
    head = next(i for i in range(inside["line"] - 1, -1, -1) if lines[i].startswith("export"))
    session = Adapter(BINARY)
    session.ok("launch", {"program": adapter.path, "cwd": directory})
    session.event("initialized")
    placed = breakpoints(session, [head + 2], inside["source"]["path"])
    assert placed[0]["verified"], placed
    session.ok("configurationDone")
    stop = session.event("stopped")
    assert stop["reason"] == "breakpoint", stop
    top = frames(session, stop["threadId"])["stackFrames"][0]
    assert top["source"]["path"] == "saqut-std:/array.sqt" and top["line"] == placed[0]["line"], top
    session.ok("next", {"threadId": stop["threadId"]})
    assert session.event("stopped")["reason"] == "step"
    session.ok("disconnect")
    assert session.close() == 0


def test_restart_is_a_new_session(directory):
    """There is no `restart` request: the editor ends the session and starts another one."""
    for _ in range(3):
        adapter = start(directory, LOOP, [12])
        assert "supportsRestartRequest" not in adapter.capabilities
        adapter.fails("restart", {})
        assert adapter.event("stopped")["reason"] == "breakpoint"
        adapter.ok("terminate")
        adapter.event("exited")
        adapter.event("terminated")
        adapter.ok("disconnect", {"restart": True})
        assert adapter.close() == 0


def test_bad_thread_and_line_numbers(directory):
    adapter = start(directory, LOOP, [7], linesStartAt1=False)
    stop = adapter.event("stopped") if adapter.breakpoints[0]["verified"] else None
    assert stop
    for command in ("next", "stepIn", "stepOut"):
        assert "thread" in adapter.fails(command, {"threadId": 99}), command
    # still stopped where it was
    assert frames(adapter, stop["threadId"])["stackFrames"][0]["name"] == "main"
    for line in (2 ** 63 - 1, -2 ** 63, 2 ** 32 + 7):
        assert not breakpoints(adapter, [line])[0]["verified"], line
    breakpoints(adapter, [])
    adapter.ok("continue", {"threadId": stop["threadId"]})
    finish(adapter)


def test_std_library_module(directory):
    # a std module over a C library under the debugger: the libraries load and steps work
    source = """import { openDatabase, Database } from "sqlite";
int main() {
    let db : Database = openDatabase(":memory:") catch e {
        return 2;
    };
    db.close();
    print("closed");
    return 0;
}
"""
    adapter = start(directory, source, [3])
    stop = adapter.event("stopped")
    thread = stop["threadId"]
    # as with every std module, a step into the call does not stop inside std/sqlite.sqt
    adapter.ok("stepIn", {"threadId": thread})
    assert adapter.event("stopped")["reason"] == "step"
    top = frames(adapter, thread)["stackFrames"][0]
    assert top["source"]["path"] == adapter.path and top["line"] == 6, top
    adapter.ok("next", {"threadId": thread})
    assert adapter.event("stopped")["reason"] == "step"
    assert frames(adapter, thread)["stackFrames"][0]["line"] == 7
    breakpoints(adapter, [])
    adapter.ok("continue", {"threadId": thread})
    finish(adapter)
    assert adapter.output["stdout"] == "closed\n", adapter.output


LOCKED = """enum Color { Red, Green = 22 }

int main() {
    let box : mutex<Color> = mutex<Color>(Color.Green);
    lock (box as held) {
        print("in");
    }
    return 0;
}
"""


def test_the_enum_a_lock_names_shows_its_name(directory):
    adapter = start(directory, LOCKED, [6])
    stop = adapter.event("stopped")
    top = frames(adapter, stop["threadId"])["stackFrames"][0]
    local = scope(adapter, top["id"])
    assert named(local, "held")["value"] == "Color.Green", local
    breakpoints(adapter, [])
    adapter.ok("continue", {"threadId": stop["threadId"]})
    finish(adapter)


def main(namespace):
    wanted = sys.argv[2:]
    tests = [(n, f) for n, f in sorted(namespace.items())
             if n.startswith("test_") and (not wanted or n in wanted)]
    failed = 0
    for name, test in tests:
        started = time.time()
        with tempfile.TemporaryDirectory() as directory:
            try:
                test(os.path.realpath(directory))
                print("ok   %s (%.1f s)" % (name, time.time() - started), flush=True)
            except Exception:
                failed += 1
                print("FAIL %s\n%s" % (name, traceback.format_exc()), flush=True)
    print("%d dap tests, %d failed" % (len(tests), failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(globals()))

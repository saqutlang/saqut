// Tests of the debugger engine through Debugger.h only: each writes a small program, drives the
// engine and checks what it reports. Every wait has a time limit.
#include "Sweep.h"
#include "debugger/Debuggee.h"
#include "debugger/Debugger.h"
#include "runtime/config.h"
#include "runtime/heap.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace saqut::debugger;
namespace rt = saqut::rt;

namespace {

int gChecks = 0, gFailures = 0;
std::string gTest, gDirectory;

void check(bool ok, const std::string &what) {
    ++gChecks;
    if (!ok) {
        ++gFailures;
        std::printf("  [FAIL] %s: %s\n", gTest.c_str(), what.c_str());
    }
}

void same(const std::string &got, const std::string &want, const std::string &what) {
    check(got == want, what + ": got '" + got + "', want '" + want + "'");
}

class Recorder : public Listener {
  public:
    void stopped(const Stop &stop) override {
        std::lock_guard<std::mutex> lock(lock_);
        stops_.push_back(stop);
        changed_.notify_all();
    }
    void output(const std::string &text, bool isError) override {
        std::lock_guard<std::mutex> lock(lock_);
        (isError ? errors : out) += text;
    }
    void exited(int code) override {
        std::lock_guard<std::mutex> lock(lock_);
        exitCode = code;
        changed_.notify_all();
    }
    // The next stop; nothing when the program ended instead or the time ran out.
    std::optional<Stop> wait(int seconds = 30) {
        std::unique_lock<std::mutex> lock(lock_);
        changed_.wait_for(lock, std::chrono::seconds(seconds),
                          [&] { return seen_ < stops_.size() || exitCode.has_value(); });
        if (seen_ >= stops_.size())
            return std::nullopt;
        return stops_[seen_++];
    }
    std::optional<int> waitExit(int seconds = 30) {
        std::unique_lock<std::mutex> lock(lock_);
        changed_.wait_for(lock, std::chrono::seconds(seconds),
                          [&] { return exitCode.has_value(); });
        return exitCode;
    }
    std::string out, errors;
    std::optional<int> exitCode;

  private:
    std::mutex lock_;
    std::condition_variable changed_;
    std::vector<Stop> stops_;
    size_t seen_ = 0;
};

// One program under one debugger.
struct Run {
    Recorder recorder;
    std::unique_ptr<Debugger> debugger = createDebugger(recorder);
    std::string file;

    explicit Run(const std::string &source, const std::string &name = "program.sqt") {
        file = gDirectory + "/" + name;
        std::ofstream(file) << source;
    }
    bool launch(bool stopOnEntry = false) {
        LaunchOptions options;
        options.program = file.substr(gDirectory.size() + 1);
        options.workingDirectory = gDirectory;
        options.stopOnEntry = stopOnEntry;
        std::string error;
        bool ok = debugger->launch(options, error);
        check(ok, "launch: " + error);
        return ok;
    }
    std::vector<Breakpoint> at(std::vector<unsigned> lines) {
        return debugger->setBreakpoints(file, lines);
    }
    Stop resumeToStop() {
        debugger->resume();
        return next();
    }
    Stop next() {
        auto stop = recorder.wait();
        check(stop.has_value(), "a stop was expected (" + recorder.errors + ")");
        return stop.value_or(Stop{});
    }
    Frame top(uint64_t thread) {
        auto frames = debugger->stack(thread);
        check(!frames.empty(), "the stack is empty");
        return frames.empty() ? Frame{} : frames[0];
    }
    std::string value(const Frame &frame, const std::string &name) {
        for (const Variable &variable : debugger->locals(frame.id))
            if (variable.name == name)
                return variable.value;
        return "<absent>";
    }
    void finish(int code = 0) {
        debugger->resume();
        auto exit = recorder.waitExit();
        check(exit.has_value() && *exit == code,
              "exit code " + std::to_string(exit.value_or(-1)) + " " + recorder.errors);
    }
};

const char *const kLoop = R"(int add(a : int, b : int) {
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
)";

void testBreakpointInLoop() {
    Run run(kLoop);
    if (!run.launch())
        return;
    auto set = run.at({10});
    check(set.size() == 1 && set[0].verified && set[0].line == 10, "breakpoint verified");
    for (int i = 0; i < 3; ++i) {
        Stop stop = run.resumeToStop();
        check(stop.reason == StopReason::Breakpoint && stop.breakpoints.size() == 1,
              "stopped at the breakpoint");
        Frame frame = run.top(stop.thread);
        same(frame.function, "main", "function");
        check(frame.line == 10, "line " + std::to_string(frame.line));
        same(run.value(frame, "i"), std::to_string(i), "i");
        same(run.value(frame, "total"), i == 0 ? "0" : std::to_string(i * (i - 1) / 2), "total");
        same(run.value(frame, "name"), "\"héllo\"", "name");
    }
    run.finish();
    same(run.recorder.out, "3\n", "output");
}

void testStackAndSlidLine() {
    Run run(kLoop);
    if (!run.launch())
        return;
    auto set = run.at({5, 2, 99});
    check(set.size() == 3 && set[0].verified && set[0].line == 7, "a comment slides to code");
    check(set.size() == 3 && set[1].verified, "line 2");
    check(set.size() == 3 && !set[2].verified && !set[2].message.empty(), "no code after the end");
    Stop stop = run.resumeToStop();
    Frame frame = run.top(stop.thread);
    check(frame.line == 7, "line " + std::to_string(frame.line));
    same(run.value(frame, "total"), "<not initialized>", "not yet assigned");
    stop = run.resumeToStop();
    auto frames = run.debugger->stack(stop.thread);
    check(frames.size() == 2, "frames: " + std::to_string(frames.size()));
    if (frames.size() == 2) {
        same(frames[0].function, "add", "inner");
        same(frames[1].function, "main", "outer");
        check(frames[1].line == 10, "caller line " + std::to_string(frames[1].line));
        same(run.value(frames[0], "b"), "0", "parameter");
        same(run.value(frames[1], "name"), "\"héllo\"", "caller local");
    }
    run.at({});
    run.finish();
}

void testCompileError() {
    Run run("int main() {\n    return missing;\n}\n");
    LaunchOptions options;
    options.program = run.file;
    std::string error;
    check(!run.debugger->launch(options, error), "launch must fail");
    check(error.find("missing") != std::string::npos, "compile error text: " + error);
}

int lineOf(const std::string &source, const std::string &text) {
    size_t at = source.find(text);
    check(at != std::string::npos, "test text not found: " + text);
    return 1 + static_cast<int>(std::count(source.begin(), source.begin() + at, '\n'));
}

// The stop after a step: the line it is in.
unsigned stepTo(Run &run, void (Debugger::*step)(uint64_t), uint64_t thread,
                std::string *function = nullptr) {
    ((*run.debugger).*step)(thread);
    Stop stop = run.next();
    check(stop.reason == StopReason::Step, "a step stop: " + stop.text);
    Frame frame = run.top(stop.thread);
    if (function != nullptr)
        *function = frame.function;
    return frame.line;
}

void expectLine(unsigned got, unsigned want, const std::string &what) {
    check(got == want, what + ": line " + std::to_string(got) + ", want " + std::to_string(want));
}

const char *const kSteps = R"(int fact(n : int) {
    if (n <= 1) {
        return 1;
    }
    let below : int = fact(n - 1);
    return n * below;
}
void each(values : int[], action : void(int)) {
    for (const v : int in values) {
        action(v);
    }
}
int main() {
    let a : int = fact(5);
    let sum : int = 0;
    each([1, 2], void(x : int) {
        sum += x;
    });
    let more : int[] = [3];
    more.forEach(void(x : int) {
        sum += x;
    });
    print(a + sum);
    return 0;
}
)";

void testEntryAndStepOver() {
    Run run(kSteps);
    if (!run.launch(true))
        return;
    Stop stop = run.resumeToStop();
    check(stop.reason == StopReason::Entry, "entry stop");
    expectLine(run.top(stop.thread).line, 14, "entry");
    expectLine(stepTo(run, &Debugger::stepOver, stop.thread), 15, "over a recursive call");
    same(run.value(run.top(stop.thread), "a"), "120", "a");
    expectLine(stepTo(run, &Debugger::stepOver, stop.thread), 16, "next");
    expectLine(stepTo(run, &Debugger::stepOver, stop.thread), 19, "over a call with a lambda");
    expectLine(stepTo(run, &Debugger::stepOver, stop.thread), 20, "next");
    expectLine(stepTo(run, &Debugger::stepOver, stop.thread), 23, "over a std call");
    run.finish();
    same(run.recorder.out, "126\n", "output");
}

// Leaves have no safepoint, and their panic code comes last with the line of an earlier statement.
void testLeafFunctions() {
    Run run(R"(int add(a : int, b : int) {
    let sum : int = a + b;
    return sum;
}
int pick(values : int[], at : int) {
    let found : int = values[at];
    let twice : int = found * 2;
    if (twice > 4) {
        twice -= found;
    }
    return twice;
}
int one() { return 1; }
int main() {
    let total : int = add(1, 2);
    print(pick([1, 5], 1) + one() + total);
    return 0;
}
)");
    if (!run.launch())
        return;
    for (const Breakpoint &breakpoint : run.at({2, 3, 6, 7, 9, 11, 13}))
        check(breakpoint.verified, "verified " + std::to_string(breakpoint.line));
    for (unsigned line : {2u, 3u, 6u, 7u, 9u, 11u, 13u}) {
        Stop stop = run.resumeToStop();
        Frame frame = run.top(stop.thread);
        expectLine(frame.line, line, "leaf");
        if (line == 3)
            same(run.value(frame, "sum"), "3", "sum");
        if (line == 11)
            same(run.value(frame, "twice"), "5", "twice");
    }
    run.finish();
}

void testStepRecursion() {
    Run run(kSteps);
    if (!run.launch())
        return;
    run.at({5});
    Stop stop = run.resumeToStop();
    run.at({});
    same(run.value(run.top(stop.thread), "n"), "5", "n");
    expectLine(stepTo(run, &Debugger::stepOver, stop.thread), 6, "over the recursion");
    same(run.value(run.top(stop.thread), "n"), "5", "still the same frame");
    same(run.value(run.top(stop.thread), "below"), "24", "below");
    run.finish();
}

void testStepIntoAndOut() {
    Run run(kSteps);
    if (!run.launch(true))
        return;
    Stop stop = run.resumeToStop();
    std::string function;
    expectLine(stepTo(run, &Debugger::stepInto, stop.thread, &function), 2, "into fact");
    same(function, "fact", "function");
    expectLine(stepTo(run, &Debugger::stepInto, stop.thread), 5, "next line");
    expectLine(stepTo(run, &Debugger::stepInto, stop.thread), 2, "into the recursion");
    same(run.value(run.top(stop.thread), "n"), "4", "n");
    expectLine(stepTo(run, &Debugger::stepOut, stop.thread), 5, "out of the recursion");
    same(run.value(run.top(stop.thread), "n"), "5", "outer n");
    expectLine(stepTo(run, &Debugger::stepOut, stop.thread, &function), 14, "out to main");
    same(function, "main", "function");
    stepTo(run, &Debugger::stepOver, stop.thread);
    stepTo(run, &Debugger::stepOver, stop.thread);
    expectLine(stepTo(run, &Debugger::stepInto, stop.thread, &function), 9, "into each");
    run.at({20});
    stop = run.resumeToStop();
    run.at({});
    unsigned line = stepTo(run, &Debugger::stepInto, stop.thread, &function);
    same(function, "lambda", "step into goes through std into the lambda");
    expectLine(line, 21, "the lambda");
    auto frames = run.debugger->stack(stop.thread);
    check(frames.size() == 3 && frames[1].isStandard && !frames[0].isStandard,
          "the std frame is marked: " + std::to_string(frames.size()));
    if (!frames.empty())
        same(run.value(frames[0], "sum"), "3", "a captured variable");
    run.finish();
}

const char *const kThreads = R"(import { setMaxRunning } from "thread";

void worker(id : int, done : channel<int>) {
    let a : int = id;
    let b : int = a + 1;
    let c : int = b + 1;
    done.send(c);
}
int main() {
    setMaxRunning(8);
    let done : channel<int> = channel<int>(1000);
    for (let i : int = 0; i < COUNT; i += 1) {
        spawn worker(i, done);
    }
    let sum : int = 0;
    for (let i : int = 0; i < COUNT; i += 1) {
        sum += done.receive() ?? 0;
    }
    print(sum);
    return 0;
}
)";

std::string threadProgram(int count) {
    std::string text = kThreads;
    for (size_t at; (at = text.find("COUNT")) != std::string::npos;)
        text.replace(at, 5, std::to_string(count));
    return text;
}

void testStepAmongThreads() {
    Run run(threadProgram(1000));
    if (!run.launch())
        return;
    run.at({4});
    Stop stop = run.resumeToStop();
    run.at({});
    std::string id = run.value(run.top(stop.thread), "id");
    for (unsigned line : {5u, 6u, 7u}) {
        expectLine(stepTo(run, &Debugger::stepOver, stop.thread), line, "step");
        same(run.value(run.top(stop.thread), "id"), id, "the same green thread");
    }
    run.finish();
    same(run.recorder.out, "501500\n", "output");
}

void testTwoThreadsOneBreakpoint() {
    Run run(threadProgram(50));
    if (!run.launch())
        return;
    run.at({5});
    std::set<uint64_t> threads;
    for (int i = 0; i < 50; ++i) {
        Stop stop = run.resumeToStop();
        check(stop.reason == StopReason::Breakpoint, "a breakpoint stop");
        threads.insert(stop.thread);
    }
    check(threads.size() == 50, "every thread once: " + std::to_string(threads.size()));
    run.finish();
    same(run.recorder.out, "1325\n", "output");
}

const char *const kValues = R"SQT(import { abs } from "math";

struct Point {
    x : int;
    y : int;
}
enum Color { RED, GREEN, BLUE }
class Base {
    public name : string;
    Base(name : string) {
        this.name = name;
    }
    public virtual string hello() {
        return this.name;
    }
}
class Derived extends Base {
    public extra : int;
    Derived(name : string) {
        super(name);
        this.extra = 42;
    }
    public override string hello() {
        return "d";
    }
}
void each(values : int[], action : void(int)) {
    for (const v : int in values) {
        action(v);
    }
}
T identity<T>(v : T) {
    return v;
}
Result<int> half(v : int) {
    if (v < 0) {
        return Error("neg");
    }
    return v / 2;
}
void consume(b : Point) {
    print(b.x as string);
}
int main() {
    let i : int = 5;
    let by : byte = 200;
    let u : uint = 7;
    let l : long = -9;
    let ul : ulong = 10;
    let d : double = 1.5;
    let flag : bool = true;
    let s : string = "héllo";
    let arr : int[] = [1, 2, 3];
    let p : Point = {x = 1, y = 2};
    let c : Color = Color.BLUE;
    let b : Base = new Derived("dd");
    let o : opt<int> = null;
    let o2 : opt<int> = 3;
    let op : opt<Point> = null;
    let os : opt<string> = "q";
    let r : Result<int> = half(10);
    let r2 : Result<int> = half(-1);
    let ch : channel<int> = channel<int>(3);
    ch.send(1);
    let m : mutex<Point> = mutex<Point>({x = 3, y = 4});
    let a : atomic<int> = atomic<int>(11);
    let strs : string[] = ["a", "b"];
    let pts : Point[] = [{x = 9, y = 8}];
    let moved : Point = {x = 7, y = 7};
    let cm : channel<Point> = channel<Point>(1);
    cm.send(move moved);
    let n : int = identity(3);
    let text : string = identity("z");
    each(arr, void(x : int) {
        n = n + x;
    });
    let w : mutex<int> = mutex<int>(5);
    let gone : Base = new Base("x");
    let done : bool = true;
    let cents : decimal = 19.90;
    let least : decimal = -170141183460469231731.687303715884105728;
    let owed : opt<decimal> = 0.000000000000000001;
    let sums : decimal[] = [2.5, -3];
    let dm : mutex<decimal> = mutex<decimal>(-18.446744073709551617);
    let da : atomic<decimal> = atomic<decimal>(170141183460469231731.687303715884105727);
    print(n as string);
    print(cents.toString() + least.toString() + (owed ?? 0).toString() + sums.toString());
    print(arr.length + p.x + strs.length + pts.length + ch.length + cm.length);
    print(b.hello() + gone.name + s + text);
    print(a.get() + (by as int) + (u as int) + (l as int) + (ul as int) + (d as<truncate> int));
    lock (m as held) {
        print(held.x);
    }
    lock (w as number) {
        print(number);
    }
    lock (dm as amount) {
        print(amount.toString() + da.get().toString());
    }
    if (flag && done && c == Color.BLUE && o == null && op == null) {
        print((o2 ?? 0) + (r ?? 0) + (r2 ?? 0) + i);
        print(os ?? "");
    }
    return 0;
}
)SQT";

void dump(Run &run, const std::vector<Variable> &variables, int depth) {
    for (const Variable &variable : variables) {
        std::printf("%*s%s : %s = %s\n", depth * 4, "", variable.name.c_str(),
                    variable.type.c_str(), variable.value.c_str());
        if (depth < 1 && variable.children != 0)
            dump(run, run.debugger->children(variable.children, 0, 5), depth + 1);
    }
}

void testValues() {
    Run run(kValues);
    if (!run.launch())
        return;
    run.at({unsigned(lineOf(kValues, "print(n as string);"))});
    Stop stop = run.resumeToStop();
    Frame frame = run.top(stop.thread);
    if (std::getenv("SAQUT_SHOW"))
        dump(run, run.debugger->locals(frame.id), 0);
    const std::pair<const char *, const char *> wanted[] = {
        {"i", "5"},
        {"by", "200"},
        {"u", "7"},
        {"l", "-9"},
        {"ul", "10"},
        {"d", "1.5"},
        {"flag", "true"},
        {"s", "\"héllo\""},
        {"arr", "int[3]"},
        {"p", "Point {x = 1, y = 2}"},
        {"c", "Color.BLUE"},
        {"b", "Derived {name = \"dd\", extra = 42}"},
        {"o", "null"},
        {"o2", "3"},
        {"op", "null"},
        {"os", "\"q\""},
        {"r", "5"},
        {"r2", "Error {message = \"neg\", type = ErrorType.Other, code = \"\", cause = null, stack "
               "= \"half (program.sqt:37:16)\"}"},
        {"ch", "channel (length 1, capacity 3)"},
        {"m", "mutex (unlocked)"},
        {"a", "atomic 11"},
        {"strs", "string[2]"},
        {"pts", "Point[1]"},
        {"moved", "<moved>"},
        {"text", "\"z\""},
        {"n", "9"},
        {"cents", "19.9"},
        {"least", "-170141183460469231731.687303715884105728"},
        {"owed", "0.000000000000000001"},
        {"sums", "decimal[2]"},
        {"dm", "mutex (unlocked)"},
        {"da", "atomic 170141183460469231731.687303715884105727"}};
    for (const auto &[name, value] : wanted)
        same(run.value(frame, name), value, name);
    std::string error;
    auto evaluate = [&](const char *path) {
        auto variable = run.debugger->evaluate(frame.id, path, error);
        return variable ? variable->value : "error: " + error;
    };
    same(evaluate("arr[2]"), "3", "element");
    same(evaluate("sums[1]"), "-3", "decimal element");
    same(evaluate("pts[0].y"), "8", "path");
    same(evaluate("b.name"), "\"dd\"", "field of the real class");
    same(evaluate("m.value.x"), "3", "inside a mutex");
    same(evaluate("dm.value"), "-18.446744073709551617", "a decimal inside a mutex");
    same(evaluate("arr[3]"), "error: index 3 is out of range", "range");
    same(evaluate("p.z"), "error: no member 'z' in p", "member");
    same(evaluate("nothing"), "error: undefined variable 'nothing'", "name");
    check(evaluate("p.x + 1").rfind("error: ", 0) == 0, "no operators");
    auto array = run.debugger->evaluate(frame.id, "arr", error);
    if (array) {
        auto range = run.debugger->children(array->children, 1, 1);
        check(range.size() == 1 && range[0].name == "[1]" && range[0].value == "2", "a range");
    }
    check(run.debugger->children(12345, 0, 0).empty(), "an unknown reference");
    MemoryUse use = run.debugger->memoryUse();
    check(use.liveObjects > 10 && use.residentBytes > 1000000,
          "memory use " + std::to_string(use.liveObjects) + " " + std::to_string(use.liveBytes));
#ifndef SAQUT_ASAN_BUILD // the ASan heap is malloc: the debugger counts the bytes of pool pages
    check(use.liveBytes > 100, "live bytes " + std::to_string(use.liveBytes));
#endif
    run.finish();
}

const char *const kWaiting = R"(import { sleep } from "thread";

void receiver(ch : channel<int>, out : channel<int>) {
    let value : int = ch.receive() ?? 0;
    out.send(value);
}
void locker(m : mutex<int>, out : channel<int>) {
    lock (m as held) {
        out.send(held);
    }
}
void sleeper(out : channel<int>) {
    sleep(600000);
    out.send(1);
}
void spin(turns : atomic<int>) {
    while (turns.get() >= 0) {
        turns.add(1);
    }
}
int main() {
    let ch : channel<int> = channel<int>(0);
    let out : channel<int> = channel<int>(1);
    let m : mutex<int> = mutex<int>(1);
    let turns : atomic<int> = atomic<int>(0);
    spawn receiver(ch, out);
    lock (m as held) {
        spawn locker(m, out);
        spawn sleeper(out);
        spawn spin(turns);
        let never : int = out.receive() ?? 0;
        print(never);
    }
    return 0;
}
)";

void testThreadsAndPause() {
    Run run(kWaiting);
    if (!run.launch())
        return;
    run.debugger->resume();
    usleep(300000);
    run.debugger->pause();
    Stop stop = run.next();
    check(stop.reason == StopReason::Pause, "a pause stop");
    std::string seen;
    for (const Thread &thread : run.debugger->threads()) {
        seen += thread.name + "=" + thread.state + "; ";
        auto frames = run.debugger->stack(thread.id);
        check(!frames.empty(), "a stack for " + thread.name);
    }
    for (const char *wanted : {"main=waiting: receive", "receiver=waiting: receive",
                               "locker=waiting: mutex", "sleeper=sleeping", "spin="})
        check(seen.find(wanted) != std::string::npos, std::string(wanted) + " in " + seen);
    run.debugger->pause(); // while stopped: nothing
    run.debugger->terminate();
    check(run.recorder.waitExit().value_or(-1) == 137, "killed");
    run.debugger->resume();
    run.debugger->pause();
    check(run.debugger->threads().empty(), "nothing after the end");
    same(std::to_string(run.debugger->memoryUse().residentBytes), "0", "no process");
}

void testBreakpointsWhileRunning() {
    Run run("int main() {\n"
            "    let turns : long = 0;\n"
            "    while (turns >= 0) {\n"
            "        turns += 1;\n"
            "    }\n"
            "    return 0;\n"
            "}\n");
    if (!run.launch())
        return;
    run.debugger->resume();
    for (int i = 0; i < 20; ++i) {
        auto set = run.at({4});
        check(set.size() == 1 && set[0].verified, "added while running");
        Stop stop = run.next();
        check(stop.reason == StopReason::Breakpoint, "hit");
        run.at({});
        run.debugger->resume();
        usleep(1000);
    }
    run.debugger->terminate();
    check(run.recorder.waitExit().has_value(), "ended");
}

void panics(const std::string &source, const std::string &text, const std::string &function,
            unsigned line, int code) {
    Run run(source);
    if (!run.launch())
        return;
    Stop stop = run.resumeToStop();
    check(stop.reason == StopReason::Panic, "a panic stop");
    check(stop.text.find(text) != std::string::npos, "panic text: " + stop.text);
    auto frames = run.debugger->stack(stop.thread);
    size_t user = 0;
    while (user < frames.size() && frames[user].isStandard)
        ++user;
    check(user < frames.size(), "a user frame");
    if (user < frames.size()) {
        same(frames[user].function, function, "function");
        unsigned got = frames[user].line;
#if defined(SAQUT_ASAN_BUILD) || defined(SAQUT_TSAN_BUILD) || defined(SAQUT_UBSAN_BUILD)
        // the overflow is a fault of the guard page: the sanitizer's larger runtime frames move it
        // from the header of the deepest function into its body
        if (text == "stack overflow" && got == line + 1)
            got = line;
#endif
        expectLine(got, line, "panic");
    }
    run.finish(code);
}

void testPanics() {
    panics("int main() {\n    let a : int[] = [1];\n    let i : int = 3;\n"
           "    print(a[i]);\n    return 0;\n}\n",
           "out of bounds at program.sqt:4", "main", 4, 101);
    panics("int main() {\n    let a : int = 2147483647;\n    print(a + 1);\n    return 0;\n}\n",
           "integer overflow", "main", 3, 101);
    panics("int main() {\n    let a : int[] = [1];\n"
           "    a.forEach(void(x : int) {\n        print(1 / (x - 1));\n    });\n"
           "    return 0;\n}\n",
           "division by zero", "lambda", 4, 101);
    // in a spawned thread: only that thread dies and the program ends normally
    panics("void bad(done : channel<int>) {\n    let a : int[] = [1];\n    print(a[5]);\n}\n"
           "int main() {\n    let done : channel<int> = channel<int>(1);\n"
           "    spawn bad(done);\n    return 0;\n}\n",
           "out of bounds", "bad", 3, 0);
    const char *const deep = "int deep(n : int) {\n    return deep(n + 1) + 1;\n}\n";
    panics(std::string(deep) + "int main() {\n    return deep(0);\n}\n", "stack overflow", "deep",
           1, 101); // the frame that did not fit is still at its header
    panics(std::string(deep) + "void go() {\n    print(deep(0));\n}\n"
                               "int main() {\n    spawn go();\n    return 0;\n}\n",
           "stack overflow", "deep", 1, 0);
}

void testGenericMethodImport() {
    std::ofstream(gDirectory + "/other.sqt") << "export int twice(n : int) {\n"
                                                "    return n * 2;\n}\n";
    Run run("import { twice } from \"other.sqt\";\n"
            "T same<T>(v : T) {\n"
            "    return v;\n"
            "}\n"
            "class Box {\n"
            "    public n : int;\n"
            "    Box() {\n"
            "        this.n = 4;\n"
            "    }\n"
            "    public int get() {\n"
            "\n"
            "        return this.n;\n"
            "    }\n"
            "}\n"
            "class Node {\n"
            "    public next : opt<Node>;\n"
            "}\n"
            "int main() {\n"
            "    let node : Node = new Node();\n"
            "    node.next = node;\n"
            "    let box : Box = new Box();\n"
            "    let a : int = same(1);\n"
            "    let s : string = same(\"q\");\n"
            "    print(twice(a + box.get()));\n"
            "    print(s);\n"
            "    print(box.n);\n"
            "    return 0;\n"
            "}\n");
    if (!run.launch())
        return;
    auto generic = run.at({3});
    check(generic.size() == 1 && generic[0].verified, "one breakpoint for two instances");
    Stop stop = run.resumeToStop();
    Frame frame = run.top(stop.thread);
    same(frame.function, "same<int>", "first instance");
    same(run.value(frame, "v"), "1", "v");
    stop = run.resumeToStop();
    frame = run.top(stop.thread);
    same(frame.function, "same<string>", "second instance");
    same(run.value(frame, "v"), "\"q\"", "v");
    auto other = run.debugger->setBreakpoints(gDirectory + "/other.sqt", {2});
    check(other.size() == 1 && other[0].verified, "imported file");
    auto method = run.at({11});
    check(method.size() == 1 && method[0].verified && method[0].line == 12, "blank line slides");
    stop = run.resumeToStop();
    frame = run.top(stop.thread);
    same(frame.function, "Box.get", "method");
    same(run.value(frame, "this"), "Box {n = 4}", "this");
    auto frames = run.debugger->stack(stop.thread);
    if (frames.size() == 2) {
        std::string value = run.value(frames[1], "node");
        check(value.rfind("Node {next = Node", 0) == 0, "a cycle ends: " + value);
        std::string error;
        auto deep = run.debugger->evaluate(frames[1].id, "node.next.next.next.next", error);
        check(deep.has_value(), "walking the cycle: " + error);
    }
    stop = run.resumeToStop();
    frame = run.top(stop.thread);
    same(frame.path, "other.sqt", "path of the imported file");
    same(run.value(frame, "n"), "5", "n");
    run.finish();
    same(run.recorder.out, "10\nq\n4\n", "output");
}

size_t openDescriptors() {
    size_t count = 0;
    for ([[maybe_unused]] const auto &entry : std::filesystem::directory_iterator("/proc/self/fd"))
        ++count;
    return count;
}

// No process, thread or descriptor is left, however a session ends.
void testRepeatedSessions() {
    size_t before = openDescriptors();
    for (int i = 0; i < 50; ++i) {
        Run run(kLoop);
        if (!run.launch())
            return;
        if (i % 3 == 0)
            continue; // destroyed while stopped
        run.debugger->resume();
        if (i % 3 == 1) {
            run.debugger->pause(); // while the program ends by itself
            run.debugger->resume();
            check(run.recorder.waitExit().has_value(), "ended");
        }
    }
    check(openDescriptors() == before,
          "descriptors: " + std::to_string(before) + " -> " + std::to_string(openDescriptors()));
    check(waitpid(-1, nullptr, WNOHANG | __WALL) == -1 && errno == ECHILD, "no child is left");
}

std::string outputOf(const std::string &command, int &code) {
    std::string result;
    FILE *pipe = popen(command.c_str(), "r");
    char buffer[4096];
    for (size_t count; pipe && (count = fread(buffer, 1, sizeof buffer, pipe)) > 0;)
        result.append(buffer, count);
    int status = pipe ? pclose(pipe) : -1;
    code = WEXITSTATUS(status);
    return result;
}

void testSameOutput() {
    const std::string source = "int main() {\n    for (let i : int = 0; i < 20000; i += 1) {\n"
                               "        print(\"ş line \" + (i as string));\n    }\n"
                               "    return 7;\n}\n";
    Run run(source);
    int code = 0;
    std::string plain = outputOf(std::string(SAQUT_BINARY) + " " + run.file, code);
    if (!run.launch())
        return;
    run.finish(code);
    check(code == 7 && run.recorder.out == plain,
          "output: " + std::to_string(run.recorder.out.size()) + " vs " +
              std::to_string(plain.size()));
    check(run.recorder.errors.empty(), "stderr: " + run.recorder.errors);
}

// The program and its breakpoints named by absolute paths, as an editor does.
void testAbsolutePaths() {
    Run run(kLoop);
    LaunchOptions options;
    options.program = run.file;
    std::string error;
    check(run.debugger->launch(options, error), "launch: " + error);
    auto set = run.at({10});
    check(set.size() == 1 && set[0].verified, "verified");
    Stop stop = run.resumeToStop();
    same(run.top(stop.thread).path, run.file, "path");
    run.at({});
    run.finish();
}

// The code that joins branches and steps loops has no line: a body that does not run is never a
// place to stop.
void testDeadBodies() {
    const std::string source = "int main() {\n"
                               "    let n : int = 0;\n"
                               "    for (let i : int = 0; i < 2; i += 1) {\n"
                               "        if (i > 5) {\n"
                               "            n += 100;\n"
                               "        }\n"
                               "    }\n"
                               "    for (const c : uint in \"\") {\n"
                               "        print(c as int);\n"
                               "    }\n"
                               "    print(n);\n"
                               "    return 0;\n"
                               "}\n";
    Run run(source);
    if (!run.launch(true))
        return;
    Stop stop = run.resumeToStop();
    std::string lines;
    while (stop.reason == StopReason::Entry || stop.reason == StopReason::Step) {
        unsigned line = run.top(stop.thread).line;
        lines += std::to_string(line) + " ";
        if (line >= 12)
            break;
        run.debugger->stepOver(stop.thread);
        stop = run.next();
    }
    same(lines, "2 3 4 3 4 3 8 11 12 ", "stepped lines");
    run.finish();
}

// Every verified line that runs is hit (Sweep.h).
void testSweep() {
    for (const char *name : {"cycles_fuzz", "enums_switch", "foreach_strings", "globals_init_order",
                             "loop_expressions", "generics_basic"}) {
        SweepResult result =
            sweepBreakpoints(std::string(SAQUT_SOURCE_TESTS) + "/sqt/" + name + ".sqt");
        for (const std::string &failure : result.failures)
            check(false, failure);
        check(result.hit > 5 && result.out == result.oracleOut, std::string("sweep of ") + name);
    }
}

// ---- broken memory: the test writes into the stopped program and then asks for everything

struct Victim {
    pid_t pid = 0;
    std::vector<std::pair<uint64_t, uint64_t>> writable; // mappings

    Victim() {
        for (const auto &task : std::filesystem::directory_iterator("/proc/self/task")) {
            std::ifstream children(task.path() / "children");
            pid_t child = 0;
            if (children >> child)
                pid = child;
        }
        std::ifstream maps("/proc/" + std::to_string(pid) + "/maps");
        std::string line;
        while (std::getline(maps, line)) {
            unsigned long long low = 0, high = 0;
            char rights[8] = {};
            if (std::sscanf(line.c_str(), "%llx-%llx %4s", &low, &high, rights) == 3 &&
                rights[0] == 'r' && rights[1] == 'w' && high - low < (uint64_t(1) << 28))
                writable.push_back({low, high});
        }
    }
    bool read(uint64_t address, void *to, size_t size) const {
        iovec local{to, size}, remote{reinterpret_cast<void *>(address), size};
        return process_vm_readv(pid, &local, 1, &remote, 1, 0) == static_cast<ssize_t>(size);
    }
    bool write(uint64_t address, const void *from, size_t size) const {
        iovec local{const_cast<void *>(from), size},
            remote{reinterpret_cast<void *>(address), size};
        return process_vm_writev(pid, &local, 1, &remote, 1, 0) == static_cast<ssize_t>(size);
    }
    uint64_t word(uint64_t address) const {
        uint64_t value = 0;
        read(address, &value, sizeof value);
        return value;
    }
    void set(uint64_t address, uint64_t value) const { write(address, &value, sizeof value); }
    // Every address (8 byte aligned) where `bytes` are.
    std::vector<uint64_t> find(const void *bytes, size_t size) const {
        std::vector<uint64_t> found;
        for (auto [low, high] : writable) {
            std::vector<char> data(high - low);
            if (!read(low, data.data(), data.size()))
                continue;
            for (size_t i = 0; i + size <= data.size() && found.size() < 64; i += 8)
                if (std::memcmp(data.data() + i, bytes, size) == 0)
                    found.push_back(low + i);
        }
        return found;
    }
    std::vector<uint64_t> findWord(uint64_t value) const { return find(&value, sizeof value); }
};

const char *const kVictim = R"(class Node {
    public next : opt<Node>;
    public tag : int = 0;
}
int main() {
    let x : int = 7;
    let s : string = "VICTIM-" + (x as string);
    let a : int[] = [1111111, 2222222, 3333333];
    let n : Node = new Node();
    n.tag = 7777777;
    let ch : channel<int> = channel<int>(4);
    ch.send(5);
    let m : mutex<int> = mutex<int>(3);
    let done : int = 1;
    print(s.length + a.length + n.tag + ch.length + done);
    lock (m as held) {
        print(held);
    }
    return 0;
}
)";

// Everything an editor may ask while stopped, with children down to some depth. Returns the lines
// `name=value`.
std::string askEverything(Run &run, uint64_t thread) {
    std::string seen;
    auto walk = [&](auto &self, const std::vector<Variable> &variables, int depth) -> void {
        for (const Variable &variable : variables) {
            seen += variable.name + "=" + variable.value + "\n";
            if (depth < 4 && variable.children != 0)
                self(self, run.debugger->children(variable.children, 0, 8), depth + 1);
        }
    };
    auto start = std::chrono::steady_clock::now();
    for (const Thread &one : run.debugger->threads())
        run.debugger->stack(one.id);
    for (const Frame &frame : run.debugger->stack(thread)) {
        walk(walk, run.debugger->locals(frame.id), 0);
        std::string error;
        for (const char *path : {"s", "a[2]", "a[1000000000]", "n.next.next.next.tag", "m.value"})
            run.debugger->evaluate(frame.id, path, error);
    }
    run.debugger->memoryUse();
    auto took = std::chrono::steady_clock::now() - start;
    check(took < std::chrono::seconds(20), "answered in time");
    return seen;
}

void has(const std::string &seen, const std::string &text, const std::string &what) {
    check(seen.find(text) != std::string::npos, what + ": no '" + text + "' in\n" + seen);
}

void testBrokenMemory() {
    Run run(kVictim);
    if (!run.launch())
        return;
    run.at({unsigned(lineOf(kVictim, "print(s.length"))});
    Stop stop = run.resumeToStop();
    Victim victim;
    check(victim.pid > 0, "the debuggee");
    std::string before = askEverything(run, stop.thread);
    has(before, "s=\"VICTIM-7\"", "the string");
    // the objects and the slots that point to them
    int32_t numbers[3] = {1111111, 2222222, 3333333};
    uint64_t data = 0, array = 0, text = 0, node = 0, slot = 0;
    for (uint64_t at : victim.find(numbers, sizeof numbers))
        for (uint64_t holder : victim.findWord(at))
            if (victim.word(holder - 16) == 3)
                data = at, array = holder - 32;
    char letters[8] = {'V', 'I', 'C', 'T', 'I', 'M', '-', '7'};
    for (uint64_t at : victim.find(letters, sizeof letters))
        if (victim.word(at - 16) == 8)
            text = at - 32;
    int32_t tag = 7777777;
    for (uint64_t at : victim.find(&tag, sizeof tag))
        if (!victim.findWord(at - 24).empty()) {
            // the number may be elsewhere too: the object is where damage changes what `n` shows
            uint64_t descriptor = victim.word(at - 16);
            victim.set(at - 16, 0x1234000);
            if (run.value(run.top(stop.thread), "n").rfind("<invalid", 0) == 0)
                node = at - 24;
            victim.set(at - 16, descriptor);
        }
    check(array != 0 && text != 0 && node != 0, "found the objects");
    if (array == 0 || text == 0 || node == 0)
        return;
    std::vector<uint64_t> arraySlots = victim.findWord(array);
    check(!arraySlots.empty(), "a slot of the array");
    if (arraySlots.empty())
        return;
    // the local `a`: the one holder of the pointer whose damage the debugger shows
    for (uint64_t candidate : arraySlots) {
        victim.set(candidate, 3);
        if (run.value(run.top(stop.thread), "a").rfind("<invalid", 0) == 0)
            slot = candidate;
        victim.set(candidate, array);
    }
    check(slot != 0, "the slot of the local");
    if (slot == 0)
        return;

    auto broken = [&](const std::string &what, uint64_t address, uint64_t value,
                      const std::string &expected) {
        uint64_t old = victim.word(address);
        victim.set(address, value);
        std::string seen = askEverything(run, stop.thread);
        if (!expected.empty())
            has(seen, expected, what);
        victim.set(address, old);
    };
    // a kernel address: never readable (a low address may be ASan shadow)
    broken("an unmapped pointer", slot, 0xffff800000000000, "a=<invalid");
    broken("an unaligned pointer", slot, 3, "a=<invalid");
    broken("a huge length", array + 16, uint64_t(1) << 60, "a=<invalid");
    broken("length past the capacity", array + 16, 4, "a=<invalid object>");
    victim.set(array + 24, uint64_t(1) << 62); // capacity
    broken("a huge array", array + 16, uint64_t(1) << 61, "[0]=1111111");
    victim.set(array + 24, 3);
    broken("data nowhere", array + 32, 0x10, "[0]=<invalid memory>");
    broken("a huge string", text + 16, uint64_t(1) << 50, "s=<invalid object>");
    broken("a long string", text + 16, uint64_t(1) << 30, "(1073741824 bytes)");
    broken("no descriptor", node + 8, 0x1234000, "n=<invalid object>");
    broken("a descriptor that is data", node + 8, data, "n=<invalid object>");
    broken("a cycle", node + 16, node, "next=Node");
    // a freed block: the free list's marker and pointer in the header
    uint64_t header[2] = {victim.word(node), victim.word(node + 8)};
    victim.set(node, 0xF7EEF7EEF7EEF7EE);
    broken("a freed object", node + 8, node + 64, "n=<invalid object>");
    victim.set(node, header[0]);
    victim.set(node + 8, header[1]);

    // random damage all over the objects and the stack of the thread
    std::vector<uint64_t> targets;
    for (uint64_t object : {array, text, node})
        for (int i = 0; i < 6; ++i)
            targets.push_back(object + 8 * i);
    for (int i = -64; i < 256; ++i)
        targets.push_back(slot + 8 * i);
    std::mt19937_64 random(1);
    const uint64_t interesting[] = {0, 1, ~uint64_t(0), uint64_t(1) << 63, array, node, slot};
    for (int round = 0; round < 150; ++round) {
        std::vector<std::pair<uint64_t, uint64_t>> saved;
        for (int i = 0; i < 8; ++i) {
            uint64_t address = targets[random() % targets.size()];
            saved.push_back({address, victim.word(address)});
            victim.set(address, random() % 3 == 0 ? random()
                                                  : interesting[random() % std::size(interesting)]);
        }
        askEverything(run, stop.thread);
        for (auto it = saved.rbegin(); it != saved.rend(); ++it)
            victim.set(it->first, it->second);
    }
    same(askEverything(run, stop.thread), before, "after the damage was undone");

    // the runtime's own lists, looped: the page list and the live threads
    uint64_t page = node & ~uint64_t(rt::kPage - 1);
    broken("a looped page list", page + offsetof(rt::Page, next), page, "");
    uint64_t record = slot & ~uint64_t(rt::config::kStackAlignBytes - 1);
    int looped = 0;
    for (uint64_t at : victim.findWord(record))
        if (victim.word(at - 8) == 1) { // the node {next, id, record} of the live threads
            uint64_t old = victim.word(at - 16);
            victim.set(at - 16, at - 16);
            size_t count = run.debugger->threads().size();
            check(count == 1, "a looped thread list: " + std::to_string(count));
            victim.set(at - 16, old);
            ++looped;
        }
    if (looped == 0) { // rare and not explained yet: say where the record was seen
        std::string where;
        for (uint64_t at : victim.findWord(record))
            where += " [" + std::to_string(victim.word(at - 16)) + " " +
                     std::to_string(victim.word(at - 8)) + "]";
        check(false, "found the thread list: record " + std::to_string(record) + ", slot " +
                         std::to_string(slot) + ", " + std::to_string(victim.writable.size()) +
                         " mappings, seen at" + where);
    } else {
        check(true, "found the thread list");
    }
    run.finish();
}

// Another thread reaches the next line of the step first: it does not end the step. Both ways
// round, so that once the other thread's stack lies above the stepped one.
void testStepIgnoresOtherThreads() {
    const std::string source = R"(import { sleep } from "thread";

void work(id : int, stepped : int, done : channel<int>) {
    if (id != stepped) {
        sleep(150);
    }
    if (id == stepped) {
        sleep(600);
    }
    let after : int = id;
    done.send(after);
}
int main() {
    let done : channel<int> = channel<int>(2);
    spawn work(1, STEPPED, done);
    spawn work(2, STEPPED, done);
    print((done.receive() ?? 0) + (done.receive() ?? 0));
    return 0;
}
)";
    for (const char *stepped : {"1", "2"}) {
        std::string text = source;
        for (size_t at; (at = text.find("STEPPED")) != std::string::npos;)
            text.replace(at, 7, stepped);
        Run run(text);
        if (!run.launch())
            return;
        run.at({8});
        Stop stop = run.resumeToStop();
        run.at({});
        expectLine(stepTo(run, &Debugger::stepOver, stop.thread), 10, "over the sleep");
        same(run.value(run.top(stop.thread), "id"), stepped, "the stepped thread");
        run.finish();
    }
}

// The temporary breakpoints of a step are gone after it: the program runs at full speed again.
void testStepLeavesNothing() {
    Run run("int main() {\n"
            "    let total : long = 0;\n"
            "    for (let i : int = 0; i < 300000; i += 1) {\n"
            "        total += 1;\n"
            "        total += 2;\n"
            "    }\n"
            "    print(total as string);\n"
            "    return 0;\n"
            "}\n");
    if (!run.launch())
        return;
    run.at({4});
    Stop stop = run.resumeToStop();
    run.at({});
    expectLine(stepTo(run, &Debugger::stepOver, stop.thread), 5, "one step");
    auto start = std::chrono::steady_clock::now();
    run.debugger->resume();
    check(run.recorder.waitExit(120).has_value(), "ended");
    check(std::chrono::steady_clock::now() - start < std::chrono::seconds(8), "at full speed");
    same(run.recorder.out, "900000\n", "output");
}

struct Case {
    const char *name;
    void (*run)();
};

const Case kCases[] = {
    {"breakpoint_in_loop", testBreakpointInLoop},
    {"leaf_functions", testLeafFunctions},
    {"stack_and_slid_line", testStackAndSlidLine},
    {"compile_error", testCompileError},
    {"entry_and_step_over", testEntryAndStepOver},
    {"step_recursion", testStepRecursion},
    {"step_into_and_out", testStepIntoAndOut},
    {"values", testValues},
    {"threads_and_pause", testThreadsAndPause},
    {"breakpoints_while_running", testBreakpointsWhileRunning},
    {"panics", testPanics},
    {"generic_method_import", testGenericMethodImport},
    {"repeated_sessions", testRepeatedSessions},
    {"same_output", testSameOutput},
    {"absolute_paths", testAbsolutePaths},
    {"dead_bodies", testDeadBodies},
    {"sweep", testSweep},
    {"broken_memory", testBrokenMemory},
    {"step_ignores_other_threads", testStepIgnoresOtherThreads},
    {"step_leaves_nothing", testStepLeavesNothing},
    {"step_among_threads", testStepAmongThreads},
    {"two_threads_one_breakpoint", testTwoThreadsOneBreakpoint},
};

// `--sweep <file>`: a breakpoint on every line (Sweep.h); exit 1 when a line is missed.
int sweep(const std::string &file) {
    SweepResult result = sweepBreakpoints(file);
    for (const std::string &failure : result.failures)
        std::printf("SWEEP FAIL %s\n", failure.c_str());
    if (result.out != result.oracleOut)
        std::printf("SWEEP DIFF output of %s\n--- recorder\n%s--- engine\n%s", file.c_str(),
                    result.oracleOut.c_str(), result.out.c_str());
    std::printf("SWEEP %s: %zu lines ran, %zu set, %zu hit, exit %d\n", file.c_str(),
                result.executed, result.verified, result.hit, result.code);
    return result.failures.empty() && result.out == result.oracleOut ? 0 : 1;
}

// `--measure <file> [line]`: the time of a run under the engine (with a line: of every hit of a
// breakpoint there). Compare with `<this> __debug-target <file>`, the same code without a tracer.
int measure(const std::string &file, unsigned line) {
    Recorder recorder;
    auto debugger = createDebugger(recorder);
    LaunchOptions options;
    options.program = std::filesystem::absolute(file).string();
    std::string error;
    if (!debugger->launch(options, error)) {
        std::printf("%s\n", error.c_str());
        return 2;
    }
    if (line != 0)
        debugger->setBreakpoints(options.program, {line});
    auto start = std::chrono::steady_clock::now();
    int hits = 0;
    debugger->resume();
    while (recorder.wait(600)) {
        ++hits;
        debugger->resume();
    }
    double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("%s", recorder.out.c_str());
    std::printf("measured: %.3f s, %d stops\n", seconds, hits);
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (int code = 0; runDebuggeeIfRequested(argc, argv, code))
        return code;
    if (argc > 2 && std::strcmp(argv[1], "--sweep") == 0)
        return sweep(argv[2]);
    if (argc > 2 && std::strcmp(argv[1], "--measure") == 0)
        return measure(argv[2], argc > 3 ? std::atoi(argv[3]) : 0);
    char pattern[] = "/tmp/saqut-debugger-XXXXXX";
    if (mkdtemp(pattern) == nullptr)
        return 2;
    gDirectory = pattern;
    alarm(500); // a hang fails the run
    for (const Case &test : kCases) {
        if (argc > 1 && std::strstr(test.name, argv[1]) == nullptr)
            continue;
        gTest = test.name;
        test.run();
    }
    std::filesystem::remove_all(gDirectory);
    std::printf("debugger tests: %d/%d checks passed\n", gChecks - gFailures, gChecks);
    return gFailures == 0 ? 0 : 1;
}

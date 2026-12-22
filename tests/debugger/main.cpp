// Tests of the debugger engine through Debugger.h only: each writes a small program, drives the
// engine and checks what it reports. Every wait has a time limit.
#include "debugger/Debuggee.h"
#include "debugger/Debugger.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <unistd.h>
#include <vector>

using namespace saqut::debugger;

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

struct Case {
    const char *name;
    void (*run)();
};

const Case kCases[] = {
    {"breakpoint_in_loop", testBreakpointInLoop},
    {"stack_and_slid_line", testStackAndSlidLine},
    {"compile_error", testCompileError},
    {"entry_and_step_over", testEntryAndStepOver},
    {"step_recursion", testStepRecursion},
    {"step_into_and_out", testStepIntoAndOut},
    {"step_among_threads", testStepAmongThreads},
    {"two_threads_one_breakpoint", testTwoThreadsOneBreakpoint},
};

} // namespace

int main(int argc, char **argv) {
    if (int code = 0; runDebuggeeIfRequested(argc, argv, code))
        return code;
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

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

struct Case {
    const char *name;
    void (*run)();
};

const Case kCases[] = {
    {"breakpoint_in_loop", testBreakpointInLoop},
    {"stack_and_slid_line", testStackAndSlidLine},
    {"compile_error", testCompileError},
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

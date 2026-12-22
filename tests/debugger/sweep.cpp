// The breakpoint sweep (Sweep.h).
#include "Sweep.h"

#include "debugger/Debuggee.h"
#include "debugger/Debugger.h"
#include "debugger/SourceIndex.h"
#include "debugger/Symbols.h"
#include "debugger/TracedProcess.h"

#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

namespace saqut::debugger {

namespace {

using Line = std::pair<std::string, unsigned>; // absolute path, line

struct Execution {
    std::set<Line> lines;   // lines of which an instruction ran
    std::set<Line> headers; // first lines of functions (only their safepoint)
    std::set<std::string> files;
    int code = -1;
    std::string out;
};

std::string absolute(const std::string &path) {
    return std::filesystem::weakly_canonical(path).string();
}

// Puts an `int3` on every row of the user's functions, takes each one away at its first hit and
// records its line. It uses neither the engine's line resolution nor its idea of where a body
// starts.
class Oracle {
  public:
    bool run(const std::string &program, Execution &result, std::string &error) {
        TracedProcess process(queue_);
        ProcessSpecification specification;
        specification.arguments = {kDebuggeeCommand, "--trap", program};
        if (!process.start(specification, error))
            return false;
        while (process.alive()) {
            Event event = queue_.pop();
            if (event.kind == Event::Kind::Output) {
                if (!event.isError)
                    result.out += event.text;
                continue;
            }
            Trace trace = process.decode(event.thread, event.status);
            if (trace.kind == Trace::Kind::Breakpoint)
                trap(process, trace.thread, result);
            else if (trace.kind == Trace::Kind::Signal && trace.signal != SIGSTOP)
                process.threads()[trace.thread].pendingSignal = trace.signal;
            if (trace.kind != Trace::Kind::ProcessExit && trace.kind != Trace::Kind::ThreadExit &&
                process.alive())
                process.continueThread(trace.thread);
        }
        result.code = process.exitCode();
        process.output().finish();
        for (Event &event : queue_.takeOutput())
            if (!event.isError)
                result.out += event.text;
        if (!loaded_)
            error = "the program did not start";
        return loaded_;
    }

  private:
    void trap(TracedProcess &process, pid_t thread, Execution &result) {
        Registers registers;
        if (!readRegisters(thread, registers))
            return;
        uint64_t address = breakpointAddress(registers.pc());
        if (!loaded_) {
            load(process, trapInformation(registers), result);
            return;
        }
        auto site = sites_.find(address);
        uint8_t byte = 0;
        if (site != sites_.end()) {
            for (const Line &line : site->second.lines)
                result.lines.insert(line);
            if (!site->second.removed)
                process.writeByte(address, site->second.original, nullptr);
            site->second.removed = true;
            writeProgramCounter(thread, address);
        } else if (process.read(address, byte) && byte != kBreakpointByte) {
            writeProgramCounter(thread, address);
        }
    }

    void load(TracedProcess &process, uint64_t informationAddress, Execution &result) {
        DebuggeeInformation information{};
        std::string error;
        if (!process.read(informationAddress, information) ||
            !symbols_.load(process, reinterpret_cast<uint64_t>(information.jitDescriptor), error))
            return;
        loaded_ = true;
        SourceIndex sources;
        std::set<unsigned> files;
        for (const auto &function : symbols_.functions())
            if (!function->standard && files.insert(function->file).second)
                sources.load(symbols_.path(function->file),
                             absolute(symbols_.path(function->file)));
        symbols_.resolveDeclarations(sources);
        for (const auto &function : symbols_.functions()) {
            if (function->standard)
                continue;
            for (const LineRow &row : function->rows) {
                if (row.line == 0 || !row.statement)
                    continue;
                Line line{absolute(symbols_.path(row.file)), row.line};
                result.files.insert(line.first);
                if (row.line == function->line && function->lastLine() != function->line)
                    result.headers.insert(line);
                Site &site = sites_[row.address];
                site.lines.insert(line);
                if (site.lines.size() == 1)
                    process.writeByte(row.address, kBreakpointByte, &site.original);
            }
        }
    }

    struct Site {
        uint8_t original = 0;
        bool removed = false;
        std::set<Line> lines;
    };
    EventQueue queue_;
    Symbols symbols_;
    std::map<uint64_t, Site> sites_;
    bool loaded_ = false;
};

class Collector : public Listener {
  public:
    void stopped(const Stop &stop) override {
        std::lock_guard<std::mutex> lock(lock_);
        stops_.push_back(stop);
        ready_.notify_all();
    }
    void output(const std::string &text, bool isError) override {
        std::lock_guard<std::mutex> lock(lock_);
        if (!isError)
            out_ += text;
    }
    void exited(int code) override {
        std::lock_guard<std::mutex> lock(lock_);
        code_ = code;
        ready_.notify_all();
    }
    // The next stop; nothing when the program ended (code()) or is silent for too long.
    std::optional<Stop> next(int seconds) {
        std::unique_lock<std::mutex> lock(lock_);
        ready_.wait_for(lock, std::chrono::seconds(seconds),
                        [this] { return !stops_.empty() || code_.has_value(); });
        if (stops_.empty())
            return std::nullopt;
        Stop stop = stops_.front();
        stops_.pop_front();
        return stop;
    }
    std::optional<int> code() {
        std::lock_guard<std::mutex> lock(lock_);
        return code_;
    }
    std::string out() {
        std::lock_guard<std::mutex> lock(lock_);
        return out_;
    }

  private:
    std::mutex lock_;
    std::condition_variable ready_;
    std::deque<Stop> stops_;
    std::optional<int> code_;
    std::string out_;
};

// Breakpoints on every line of every user file; each line is taken away once it was hit.
class Sweep {
  public:
    Sweep(const std::string &program, const Execution &oracle, SweepResult &result)
        : program_(program), oracle_(oracle), result_(result) {}

    void run() {
        Collector collector;
        auto debugger = createDebugger(collector);
        LaunchOptions options;
        options.program = program_;
        std::string error;
        if (!debugger->launch(options, error))
            return fail("launch: " + error);
        for (const std::string &file : oracle_.files)
            setAll(*debugger, file);
        debugger->resume();
        for (int stops = 0; !collector.code() && stops < 100000; ++stops) {
            std::optional<Stop> stop = collector.next(60);
            if (!stop)
                break;
            if (stop->reason == StopReason::Breakpoint)
                hit(*debugger, stop->breakpoints);
            debugger->resume();
        }
        compare(collector);
    }

  private:
    void fail(const std::string &text) { result_.failures.push_back(program_ + ": " + text); }

    void set(Debugger &debugger, const std::string &file, const std::vector<unsigned> &lines) {
        for (const auto &[id, line] : ids_)
            if (line.first == file)
                stale_.insert(id);
        std::vector<Breakpoint> placed = debugger.setBreakpoints(file, lines);
        for (size_t i = 0; i < placed.size(); ++i)
            if (placed[i].verified)
                ids_[placed[i].id] = {file, placed[i].line};
    }

    void setAll(Debugger &debugger, const std::string &file) {
        std::ifstream stream(file);
        std::vector<unsigned> lines;
        std::string text;
        for (unsigned line = 1; std::getline(stream, text); ++line)
            lines.push_back(line);
        std::vector<Breakpoint> placed = debugger.setBreakpoints(file, lines);
        std::set<unsigned> targets;
        for (const Breakpoint &breakpoint : placed)
            if (breakpoint.verified)
                targets.insert(breakpoint.line);
        for (unsigned line : targets)
            verified_.insert({file, line});
        waiting_[file] = targets;
        set(debugger, file, {targets.begin(), targets.end()});
    }

    void hit(Debugger &debugger, const std::vector<int> &ids) {
        std::set<std::string> changed;
        for (int id : ids) {
            auto found = ids_.find(id);
            if (found == ids_.end() || stale_.count(id) != 0)
                continue;
            const Line &line = found->second;
            hits_.insert(line);
            waiting_[line.first].erase(line.second);
            changed.insert(line.first);
        }
        for (const std::string &file : changed)
            set(debugger, file, {waiting_[file].begin(), waiting_[file].end()});
    }

    void compare(Collector &collector) {
        if (!collector.code())
            return fail("did not end");
        if (*collector.code() != oracle_.code)
            fail("exit code " + std::to_string(*collector.code()) + ", oracle " +
                 std::to_string(oracle_.code));
        result_.out = collector.out();
        result_.code = *collector.code();
        result_.verified += verified_.size();
        result_.hit += hits_.size();
        for (const Line &line : verified_)
            if (oracle_.lines.count(line) != 0 && hits_.count(line) == 0)
                fail("ran but not hit: " + line.first + ":" + std::to_string(line.second));
        for (const Line &line : hits_)
            if (oracle_.lines.count(line) == 0)
                fail("hit but did not run: " + line.first + ":" + std::to_string(line.second));
        for (const Line &line : oracle_.lines)
            if (verified_.count(line) == 0 && oracle_.headers.count(line) == 0)
                fail("ran but cannot be set: " + line.first + ":" + std::to_string(line.second));
    }

    std::string program_;
    const Execution &oracle_;
    SweepResult &result_;
    std::set<Line> verified_, hits_;
    std::map<std::string, std::set<unsigned>> waiting_;
    std::map<int, Line> ids_;
    std::set<int> stale_;
};

} // namespace

SweepResult sweepBreakpoints(const std::string &program) {
    SweepResult result;
    Execution oracle;
    std::string error;
    Oracle tracer;
    if (!tracer.run(absolute(program), oracle, error)) {
        result.failures.push_back(program + ": oracle: " + error);
        return result;
    }
    result.executed = oracle.lines.size();
    Sweep(absolute(program), oracle, result).run();
    result.oracleOut = oracle.out;
    return result;
}

} // namespace saqut::debugger

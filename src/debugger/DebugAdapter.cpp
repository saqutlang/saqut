// Requests that control the program, and the events (DebugAdapter.h).
#include "debugger/DebugAdapter.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace saqut::debugger {

namespace json = llvm::json;

namespace {

// A program that prints faster than the client reads must not fill the memory.
constexpr size_t kMaxPendingOutput = size_t{4} << 20;
constexpr size_t kOutputChunk = size_t{64} << 10;
constexpr llvm::StringLiteral kStandardScheme = "saqut-std:/";

std::vector<std::string> strings(const json::Array *array) {
    std::vector<std::string> result;
    if (array != nullptr)
        for (const json::Value &value : *array)
            if (auto text = value.getAsString())
                result.push_back(text->str());
    return result;
}

const char *reasonText(StopReason reason) {
    switch (reason) {
    case StopReason::Entry:
        return "entry";
    case StopReason::Breakpoint:
        return "breakpoint";
    case StopReason::Step:
        return "step";
    case StopReason::Pause:
        return "pause";
    case StopReason::Panic:
        return "exception";
    }
    return "pause";
}

} // namespace

void DebugAdapter::queue(Event event) {
    {
        std::lock_guard<std::mutex> guard(eventLock_);
        events_.push_back(std::move(event));
    }
    if (wake_)
        wake_();
}

void DebugAdapter::stopped(const Stop &stop) {
    Event event{Event::Kind::Stopped, stop, {}, false, 0};
    queue(std::move(event));
}

void DebugAdapter::output(const std::string &text, bool isError) {
    {
        std::lock_guard<std::mutex> guard(eventLock_);
        if (pendingOutput_ + text.size() > kMaxPendingOutput) {
            if (!outputDropped_)
                events_.push_back({Event::Kind::Output, {}, "\n[output dropped]\n", true, 0});
            outputDropped_ = true;
            return;
        }
        pendingOutput_ += text.size();
        if (!events_.empty() && events_.back().kind == Event::Kind::Output &&
            events_.back().isError == isError && events_.back().text.size() < kOutputChunk)
            events_.back().text += text;
        else
            events_.push_back({Event::Kind::Output, {}, text, isError, 0});
    }
    if (wake_)
        wake_();
}

void DebugAdapter::exited(int code) { queue({Event::Kind::Exited, {}, {}, false, code}); }

bool DebugAdapter::hasEvents() {
    std::lock_guard<std::mutex> guard(eventLock_);
    return !events_.empty();
}

void DebugAdapter::sendEvent(llvm::StringRef name, json::Object body) {
    send_(json::Object{
        {"seq", ++sequence_}, {"type", "event"}, {"event", name}, {"body", std::move(body)}});
}

void DebugAdapter::deliverEvents() {
    std::vector<Event> events;
    {
        std::lock_guard<std::mutex> guard(eventLock_);
        events.swap(events_);
        pendingOutput_ = 0;
        outputDropped_ = false;
    }
    for (Event &event : events) {
        if (finished_)
            return;
        if (event.kind == Event::Kind::Output) {
            sendEvent("output", json::Object{{"category", event.isError ? "stderr" : "stdout"},
                                             {"output", json::fixUTF8(event.text)}});
        } else if (event.kind == Event::Kind::Exited) {
            forgetStop();
            ended_ = true;
            sendEvent("exited", json::Object{{"exitCode", event.code}});
            if (compilerMutation() != 301) // mutation 301: the session never ends
                sendEvent("terminated", json::Object());
        } else {
            forgetStop();
            stopped_ = true;
            const Stop &stop = event.stop;
            json::Object body{{"reason", reasonText(stop.reason)},
                              {"threadId", int64_t(stop.thread)},
                              {"allThreadsStopped", true}};
            if (!stop.breakpoints.empty())
                body["hitBreakpointIds"] = json::Array(stop.breakpoints);
            if (stop.reason == StopReason::Panic) {
                panic_ = json::fixUTF8(stop.text);
                body["description"] = "Paused on panic";
                body["text"] = panic_;
            }
            sendEvent("stopped", std::move(body));
        }
    }
}

void DebugAdapter::forgetStop() {
    stopped_ = false;
    panic_.clear();
    references_.clear();
    if (compilerMutation() != 304) // mutation 304: the stack of the previous stop is shown again
        stacks_.clear();
}

void DebugAdapter::handle(const json::Value &message) {
    const json::Object *request = message.getAsObject();
    if (request == nullptr || request->getString("type") != llvm::StringRef("request"))
        return;
    auto command = request->getString("command");
    auto sequence = request->getInteger("seq");
    if (!command || !sequence)
        return;
    static const json::Object kNone;
    const json::Object *arguments = request->getObject("arguments");
    Reply reply = dispatch(*command, arguments != nullptr ? *arguments : kNone);
    json::Object response{{"seq", ++sequence_},
                          {"type", "response"},
                          {"request_seq", *sequence},
                          {"command", *command},
                          {"success", reply.error.empty()}};
    if (!reply.error.empty()) {
        std::string error = json::fixUTF8(reply.error);
        response["message"] = error;
        response["body"] = json::Object{
            {"error", json::Object{{"id", 1}, {"format", error}, {"showUser", reply.showUser}}}};
    } else
        response["body"] = std::move(reply.body);
    if (reply.then && compilerMutation() == 300) // mutation 300: acting before answering
        std::exchange(reply.then, nullptr)(), deliverEvents();
    send_(std::move(response));
    if (reply.then)
        reply.then();
}

DebugAdapter::Reply DebugAdapter::dispatch(llvm::StringRef command, const json::Object &arguments) {
    if (command == "initialize")
        return initialize(arguments);
    if (command == "launch")
        return launch(arguments);
    if (command == "disconnect")
        return disconnect();
    if (command == "setBreakpoints")
        return setBreakpoints(arguments);
    if (command == "setExceptionBreakpoints")
        return success();
    if (command == "threads")
        return threads();
    if (debugger_ == nullptr)
        return failure("no program is loaded");
    if (command == "configurationDone")
        return configurationDone();
    if (command == "terminate") {
        debugger_->terminate();
        return success();
    }
    if (command == "continue" || command == "next" || command == "stepIn" || command == "stepOut")
        return resume(command, arguments);
    if (command == "pause") {
        debugger_->pause();
        return success();
    }
    if (command == "stackTrace")
        return stackTrace(arguments);
    if (command == "scopes")
        return scopes(arguments);
    if (command == "variables")
        return variables(arguments);
    if (command == "evaluate")
        return evaluate(arguments);
    if (command == "exceptionInfo")
        return exceptionInfo();
    return failure("unsupported request: " + command.str());
}

DebugAdapter::Reply DebugAdapter::initialize(const json::Object &arguments) {
    linesStartAt1_ = arguments.getBoolean("linesStartAt1").value_or(true);
    columnsStartAt1_ = arguments.getBoolean("columnsStartAt1").value_or(true);
    return success(json::Object{{"supportsConfigurationDoneRequest", true},
                                {"supportsEvaluateForHovers", true},
                                {"supportsTerminateRequest", true},
                                {"supportsDelayedStackTraceLoading", true},
                                {"supportsExceptionInfoRequest", true},
                                {"exceptionBreakpointFilters", json::Array{}}});
}

DebugAdapter::Reply DebugAdapter::launch(const json::Object &arguments) {
    if (debugger_ != nullptr)
        return failure("a program is already loaded");
    LaunchOptions options;
    options.program = arguments.getString("program").value_or("").str();
    if (options.program.empty())
        return failure("launch needs `program`: the .sqt file to debug");
    options.arguments = strings(arguments.getArray("args"));
    options.workingDirectory = arguments.getString("cwd").value_or("").str();
    options.stopOnEntry = arguments.getBoolean("stopOnEntry").value_or(false);
    if (const json::Object *environment = arguments.getObject("env"))
        for (const auto &[name, value] : *environment)
            if (auto text = value.getAsString())
                options.environment.push_back(llvm::StringRef(name).str() + "=" + text->str());
    std::error_code ignored;
    directory_ = options.workingDirectory.empty()
                     ? std::filesystem::current_path(ignored).string()
                     : std::filesystem::absolute(options.workingDirectory, ignored).string();
    auto debugger = factory_(*this);
    std::string error;
    if (!debugger->launch(options, error)) {
        debugger.reset();
        std::lock_guard<std::mutex> guard(eventLock_);
        events_.clear(); // what the compiler printed is the error
        return failure(error);
    }
    debugger_ = std::move(debugger);
    // breakpoints can be set from now on; the program waits for configurationDone
    Reply reply = success();
    reply.then = [this] { sendEvent("initialized", json::Object()); };
    return reply;
}

std::string DebugAdapter::enginePath(llvm::StringRef clientPath) const {
    if (clientPath.consume_front(kStandardScheme))
        return "std/" + clientPath.str();
    return clientPath.str();
}

DebugAdapter::Reply DebugAdapter::setBreakpoints(const json::Object &arguments) {
    const json::Object *source = arguments.getObject("source");
    auto path = source != nullptr ? source->getString("path") : std::nullopt;
    if (!path)
        return failure("setBreakpoints needs `source.path`");
    int64_t base = linesStartAt1_ ? 0 : 1;
    std::vector<unsigned> lines;
    if (const json::Array *wanted = arguments.getArray("breakpoints"))
        for (const json::Value &value : *wanted) {
            const json::Object *item = value.getAsObject();
            int64_t line = item != nullptr ? item->getInteger("line").value_or(0) : 0;
            // what is not a line number becomes one past every file: not verified
            constexpr int64_t kNoLine = 1 << 30;
            bool valid = line >= 1 - base && line < kNoLine;
            lines.push_back(unsigned(valid ? line + base : kNoLine));
        }
    std::vector<Breakpoint> placed;
    if (debugger_ != nullptr && !ended_)
        placed = debugger_->setBreakpoints(enginePath(*path), lines);
    json::Array result;
    for (size_t i = 0; i < lines.size(); ++i) {
        Breakpoint breakpoint;
        if (i < placed.size())
            breakpoint = placed[i];
        else
            breakpoint.message = "no program is running";
        unsigned line = breakpoint.verified ? breakpoint.line : lines[i];
        json::Object item{{"verified", breakpoint.verified},
                          {"line", std::max<int64_t>(int64_t(line) - base, 0)}};
        if (breakpoint.id != 0)
            item["id"] = breakpoint.id;
        if (!breakpoint.message.empty())
            item["message"] = json::fixUTF8(breakpoint.message);
        result.push_back(std::move(item));
    }
    return success(json::Object{{"breakpoints", std::move(result)}});
}

DebugAdapter::Reply DebugAdapter::configurationDone() {
    if (configured_)
        return success();
    configured_ = true;
    Reply reply = success();
    reply.then = [this] { debugger_->resume(); };
    return reply;
}

DebugAdapter::Reply DebugAdapter::resume(llvm::StringRef command, const json::Object &arguments) {
    bool step = command != "continue";
    Reply reply = success();
    if (!step)
        reply.body["allThreadsContinued"] = true;
    // a step asked of a running program does nothing, like `continue`: editors send it freely
    if (!stopped_)
        return reply;
    uint64_t thread = uint64_t(arguments.getInteger("threadId").value_or(1));
    // the engine would run on without ever stopping for a thread that does not exist
    if (step) {
        auto threads = debugger_->threads();
        if (std::none_of(threads.begin(), threads.end(),
                         [&](const Thread &known) { return known.id == thread; }))
            return failure("there is no thread " + std::to_string(thread));
    }
    forgetStop();
    reply.then = [this, command = command.str(), thread, step] {
        if (command == "continue")
            debugger_->resume();
        else if (command == "next")
            debugger_->stepOver(thread);
        else if (command == "stepIn")
            debugger_->stepInto(thread);
        else
            debugger_->stepOut(thread);
        // the other threads run during a step too
        if (step)
            sendEvent("continued",
                      json::Object{{"threadId", int64_t(thread)}, {"allThreadsContinued", true}});
    };
    return reply;
}

DebugAdapter::Reply DebugAdapter::disconnect() {
    Reply reply = success();
    reply.then = [this] { finished_ = true; };
    forgetStop();
    if (compilerMutation() != 302) // mutation 302: disconnect leaves the program running
        debugger_.reset();         // kills the program
    ended_ = true;
    return reply;
}

} // namespace saqut::debugger

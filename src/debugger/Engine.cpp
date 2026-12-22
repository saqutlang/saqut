// The life cycle of the debugger: the tracing thread, launching and ending a debuggee (Engine.h).
#include "debugger/Engine.h"

#include <csignal>
#include <filesystem>

namespace saqut::debugger {

std::unique_ptr<Debugger> createDebugger(Listener &listener) {
    return std::make_unique<Engine>(listener);
}

Engine::Engine(Listener &listener) : listener_(listener) {
    thread_ = std::thread([this] { run(); });
}

Engine::~Engine() {
    call([this] {
        session_.reset(); // kills the program
        quit_ = true;
    });
    thread_.join();
}

void Engine::run() {
    while (!quit_) {
        Event event = queue_.pop();
        handle(event);
    }
}

void Engine::handle(Event &event) {
    switch (event.kind) {
    case Event::Kind::Command:
        event.command();
        break;
    case Event::Kind::Output:
        deliverOutput(event);
        break;
    case Event::Kind::Wait:
        if (session_ != nullptr)
            handleWait(event.thread, event.status);
        break;
    }
}

void Engine::deliverOutput(Event &event) { listener_.output(event.text, event.isError); }

void Engine::flushOutput() {
    session_->process.output().drain();
    for (Event &event : queue_.takeOutput())
        deliverOutput(event);
}

bool Engine::launch(const LaunchOptions &options, std::string &error) {
    return call([&] { return launchNow(options, error); });
}

bool Engine::launchNow(const LaunchOptions &options, std::string &error) {
    if (session_ != nullptr) {
        error = "a program is already loaded";
        return false;
    }
    session_ = std::make_unique<Session>(queue_);
    session_->directory =
        std::filesystem::absolute(options.workingDirectory.empty()
                                      ? std::filesystem::current_path()
                                      : std::filesystem::path(options.workingDirectory))
            .string();
    ProcessSpecification specification;
    specification.arguments = {kDebuggeeCommand, "--trap", options.program};
    specification.arguments.insert(specification.arguments.end(), options.arguments.begin(),
                                   options.arguments.end());
    specification.workingDirectory = options.workingDirectory;
    specification.environment = options.environment;
    uint64_t information = 0;
    if (!session_->process.start(specification, error) || !waitForReady(error, information) ||
        !loadProgram(information, error)) {
        session_.reset();
        queue_.takeOutput();
        return false;
    }
    state_ = State::Stopped;
    if (options.stopOnEntry)
        for (const auto &function : session_->symbols.functions())
            if (function->linkage == "sqt.main")
                session_->stepper.startEntry(*function);
    return true;
}

// Runs the debuggee through compilation up to its trap. When it ends before, what it printed is
// the error.
bool Engine::waitForReady(std::string &error, uint64_t &informationAddress) {
    TracedProcess &process = session_->process;
    std::deque<Event> output;
    std::string errors;
    while (process.alive()) {
        Event event = queue_.pop();
        if (event.kind == Event::Kind::Output) {
            if (event.isError)
                errors += event.text;
            output.push_back(std::move(event));
            continue;
        }
        if (event.kind != Event::Kind::Wait)
            continue; // no call can arrive while this one runs
        Trace trace = process.decode(event.thread, event.status);
        if (trace.kind == Trace::Kind::Breakpoint) {
            Registers registers;
            if (!readRegisters(trace.thread, registers))
                break;
            informationAddress = trapInformation(registers);
            process.stopAll();
            for (Event &queued : output)
                deliverOutput(queued);
            return true;
        }
        if (trace.kind == Trace::Kind::Signal && trace.signal != SIGSTOP)
            process.threads()[trace.thread].pendingSignal = trace.signal;
        if (trace.kind != Trace::Kind::ProcessExit && trace.kind != Trace::Kind::ThreadExit)
            process.continueThread(trace.thread);
    }
    process.output().finish();
    for (Event &queued : queue_.takeOutput())
        output.push_back(std::move(queued));
    errors.clear();
    for (const Event &queued : output)
        errors += queued.text;
    error = errors.empty() ? "the program could not be started" : errors;
    return false;
}

bool Engine::loadProgram(uint64_t informationAddress, std::string &error) {
    Session &session = *session_;
    if (!session.process.read(informationAddress, session.information)) {
        error = "cannot read the program's memory";
        return false;
    }
    auto address = [](const void *pointer) { return reinterpret_cast<uint64_t>(pointer); };
    if (!session.symbols.load(session.process, address(session.information.jitDescriptor), error))
        return false;
    std::set<unsigned> loaded;
    for (const auto &function : session.symbols.functions())
        if (!function->standard && loaded.insert(function->file).second) {
            const std::string &path = session.symbols.path(function->file);
            session.sources.load(path, absolutePath(path));
        }
    session.symbols.resolveDeclarations(session.sources);
    Site *panic = session.breakpoints.insert(address(session.information.panicFunction));
    if (panic == nullptr) {
        error = "cannot set breakpoints in the program";
        return false;
    }
    panic->panic = true;
    session.runtime =
        std::make_unique<RemoteRuntime>(session.process, address(session.information.isolate));
    session.values = std::make_unique<Values>(session.process, session.symbols, session.sources,
                                              session.information);
    return true;
}

std::string Engine::absolutePath(const std::string &path) const {
    std::filesystem::path full = std::filesystem::path(session_->directory) / path;
    std::error_code error;
    auto canonical = std::filesystem::weakly_canonical(full, error);
    return error ? full.lexically_normal().string() : canonical.string();
}

void Engine::terminate() {
    call([this] { kill(); });
}

void Engine::kill() {
    if (session_ == nullptr || state_ == State::Exited)
        return;
    session_->process.kill();
    finishExit();
}

void Engine::finishExit() {
    if (state_ == State::Exited)
        return;
    state_ = State::Exited;
    frames_.clear();
    session_->process.output().finish();
    for (Event &event : queue_.takeOutput())
        deliverOutput(event);
    listener_.exited(session_->process.exitCode());
}

} // namespace saqut::debugger

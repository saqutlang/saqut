// Looking at a stopped program (Engine.h): threads, stacks, variables, memory.
#include "debugger/Engine.h"

#include "runtime/isolate.h"

#include <algorithm>
#include <cctype>

namespace saqut::debugger {

namespace {

std::string stateText(uint8_t state) {
    switch (static_cast<rt::ThreadState>(state)) {
    case rt::ThreadState::Ready:
        return "ready";
    case rt::ThreadState::Running:
        return "running";
    case rt::ThreadState::Sleeping:
        return "sleeping";
    case rt::ThreadState::Done:
        return "done";
    default:
        return "waiting";
    }
}

} // namespace

// A thread that runs on an OS thread has its registers there; any other one in its saved context.
std::vector<RawFrame> Engine::framesOf(const RemoteThread &thread) {
    Session &session = *session_;
    std::optional<Registers> registers;
    for (auto &[os, traced] : session.process.threads()) {
        Registers live;
        if (readRegisters(os, live) && live.stackPointer() >= thread.stackLow &&
            live.stackPointer() < thread.stackTop) {
            registers = live;
            break;
        }
    }
    if (!registers)
        registers = session.runtime->savedRegisters(thread);
    if (!registers)
        return {};
    return walkStack(session.process, session.symbols, session.native, *registers).frames;
}

std::string Engine::waitingState(const RemoteThread &thread) {
    Session &session = *session_;
    auto registers = session.runtime->savedRegisters(thread);
    if (!registers)
        return "waiting";
    static const std::pair<const char *, const char *> reasons[] = {
        {"rt_channel_receive", "waiting: receive"},
        {"rt_channel_send", "waiting: send"},
        {"rt_mutex_", "waiting: mutex"},
        {"rt_join", "waiting: join"},
        {"rt_wait_threads", "waiting: join"}};
    auto walk = walkStack(session.process, session.symbols, session.native, *registers, 1);
    for (const std::string &symbol : walk.nativeCalls)
        for (const auto &[prefix, text] : reasons)
            if (symbol.find(prefix) != std::string::npos)
                return text;
    return "waiting";
}

std::vector<Thread> Engine::listThreads() {
    Session &session = *session_;
    std::vector<Thread> result;
    for (const RemoteThread &remote : session.runtime->threads()) {
        Thread thread;
        thread.id = remote.id;
        thread.state = stateText(remote.state);
        if (rt::isParked(static_cast<rt::ThreadState>(remote.state)))
            thread.state = waitingState(remote);
        std::string entry = session.symbols.nameAt(remote.entry);
        thread.name = remote.id == 1 ? "main" : !entry.empty() ? entry : "thread";
        if (thread.name.rfind("spawn ", 0) == 0)
            thread.name = thread.name.substr(6);
        result.push_back(std::move(thread));
    }
    return result;
}

std::vector<Thread> Engine::threads() {
    return call(
        [this] { return state_ == State::Stopped ? listThreads() : std::vector<Thread>(); });
}

std::vector<Frame> Engine::stackNow(uint64_t id) {
    std::vector<Frame> result;
    Session &session = *session_;
    auto thread = session.runtime->thread(id);
    if (!thread)
        return result;
    for (const RawFrame &raw : framesOf(*thread)) {
        const Function &function = *raw.function;
        const LineRow *row = function.rowAt(raw.codeAddress);
        frames_.push_back(raw);
        Frame frame;
        frame.id = frames_.size();
        frame.function = function.name;
        frame.path = session.symbols.path(row != nullptr ? row->file : function.file);
        frame.line = row != nullptr ? row->line : function.line;
        frame.column = row != nullptr ? row->column : 0;
        frame.isStandard = function.standard;
        result.push_back(std::move(frame));
    }
    return result;
}

std::vector<Frame> Engine::stack(uint64_t thread) {
    return call([this, thread] {
        return state_ == State::Stopped ? stackNow(thread) : std::vector<Frame>();
    });
}

// The environment of a lambda holds references to the outer variables it uses: shown by name.
void Engine::addCaptures(std::vector<Variable> &result, const RawFrame &frame,
                         const LocalVariable &environment) {
    Session &session = *session_;
    uint64_t object = 0;
    if (!session.process.read(frame.framePointer + environment.frameOffset, object))
        return;
    for (const DebugMember &member : environment.type->target->members) {
        uint64_t target = 0;
        if (member.type == nullptr || member.type->kind != DebugType::Kind::Pointer ||
            !session.process.read(object + member.offset, target))
            continue;
        result.push_back(session.values->describe(member.name, {target, member.type->target, ""}));
    }
}

void Engine::addLocal(std::vector<Variable> &result, const RawFrame &frame,
                      const LocalVariable &local) {
    Session &session = *session_;
    const Function &function = *frame.function;
    const LineRow *row = function.rowAt(frame.codeAddress);
    unsigned line = row != nullptr ? row->line : function.line;
    const Declaration *declaration =
        function.standard
            ? nullptr
            : session.sources.variable(session.symbols.path(function.file), local.line, local.name);
    if (!local.parameter && declaration != nullptr && line > declaration->scopeEnd)
        return;
    // generic instances: the written type names a type parameter
    bool generic = function.name.find('<') != std::string::npos;
    std::string written = declaration != nullptr && !generic ? declaration->type : "";
    ValueSource source{frame.framePointer + local.frameOffset, local.type, written};
    Variable variable = session.values->describe(local.name, source);
    const char *replacement = nullptr;
    if (!local.parameter && line <= local.line)
        replacement = "<not initialized>";
    else if (declaration != nullptr && written.rfind("opt<", 0) != 0 &&
             session.values->isNullPointer(source))
        // a null reference in a variable that cannot be null: given away, not yet assigned, or
        // released by the compiler after its last use
        replacement = session.sources.movedBetween(session.symbols.path(function.file), local.name,
                                                   local.line, line)
                          ? "<moved>"
                      : declaration->initialized ? "<released>"
                                                 : "<not initialized>";
    if (replacement != nullptr) {
        variable.value = replacement;
        variable.children = variable.indexedCount = 0;
        variable.object = 0;
    }
    auto same = std::find_if(result.begin(), result.end(),
                             [&](const Variable &old) { return old.name == variable.name; });
    if (same != result.end())
        *same = std::move(variable);
    else
        result.push_back(std::move(variable));
}

std::vector<Variable> Engine::localsNow(uint64_t id) {
    std::vector<Variable> result;
    if (id == 0 || id > frames_.size())
        return result;
    RawFrame frame = frames_[id - 1];
    for (const LocalVariable &local : frame.function->variables) {
        const DebugType *type = local.type;
        bool environment = local.parameter && local.name == "env" && type != nullptr &&
                           type->target != nullptr &&
                           type->target->name.find(".env") != std::string::npos;
        if (environment)
            addCaptures(result, frame, local);
        else
            addLocal(result, frame, local);
    }
    return result;
}

std::vector<Variable> Engine::locals(uint64_t frame) {
    return call([this, frame] {
        return state_ == State::Stopped ? localsNow(frame) : std::vector<Variable>();
    });
}

std::vector<Variable> Engine::children(uint64_t reference, uint64_t first, uint64_t count) {
    return call([=, this] {
        return state_ == State::Stopped ? session_->values->children(reference, first, count)
                                        : std::vector<Variable>();
    });
}

// `name` followed by `.field` and `[index]`.
std::optional<Variable> Engine::evaluateNow(uint64_t frame, const std::string &path,
                                            std::string &error) {
    size_t at = 0;
    auto word = [&] {
        size_t begin = at;
        while (at < path.size() &&
               (std::isalnum(static_cast<unsigned char>(path[at])) || path[at] == '_'))
            ++at;
        return path.substr(begin, at - begin);
    };
    auto fail = [&](std::string text) {
        error = std::move(text);
        return std::nullopt;
    };
    std::string name = word();
    std::vector<Variable> scope = localsNow(frame);
    auto find = [&](const std::string &wanted) {
        return std::find_if(scope.begin(), scope.end(),
                            [&](const Variable &variable) { return variable.name == wanted; });
    };
    if (name.empty() || find(name) == scope.end())
        return fail("undefined variable '" + name + "'");
    Variable current = *find(name);
    while (at < path.size()) {
        char separator = path[at++];
        std::string part = word();
        if (separator == '[' && at < path.size() && path[at] == ']' && !part.empty() &&
            part.size() < 19 && std::all_of(part.begin(), part.end(), ::isdigit)) {
            ++at;
            uint64_t index = std::stoull(part);
            if (index >= current.indexedCount)
                return fail("index " + part + " is out of range");
            scope = session_->values->children(current.children, index, 1);
            part = "[" + part + "]";
        } else if (separator == '.' && part == "length" && current.object != 0) {
            auto length = session_->values->length(current);
            if (!length)
                return fail("cannot read the length of " + current.name);
            current = *length;
            continue;
        } else if (separator == '.' && !part.empty()) {
            scope = current.indexedCount != 0 || current.children == 0
                        ? std::vector<Variable>()
                        : session_->values->children(current.children, 0, 0);
        } else
            return fail("expected `.field` or `[index]` in '" + path + "'");
        if (find(part) == scope.end())
            return fail("no member '" + part + "' in " + current.name);
        current = *find(part);
    }
    return current;
}

std::optional<Variable> Engine::evaluate(uint64_t frame, const std::string &path,
                                         std::string &error) {
    return call([&]() -> std::optional<Variable> {
        if (state_ != State::Stopped) {
            error = "the program is not stopped";
            return std::nullopt;
        }
        return evaluateNow(frame, path, error);
    });
}

MemoryUse Engine::memoryUse() {
    return call([this] {
        MemoryUse use;
        if (session_ == nullptr || state_ == State::Exited)
            return use;
        if (state_ == State::Stopped)
            session_->runtime->memoryUse(use.liveObjects, use.liveBytes);
        use.residentBytes = session_->process.residentBytes();
        return use;
    });
}

} // namespace saqut::debugger

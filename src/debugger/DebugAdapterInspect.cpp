// Requests that look at the stopped program: threads, stacks, variables (DebugAdapter.h).
#include "debugger/DebugAdapter.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <filesystem>

namespace saqut::debugger {

namespace json = llvm::json;

namespace {

std::string memberPath(const std::string &parent, const std::string &name) {
    if (parent.empty())
        return name;
    return name.rfind('[', 0) == 0 ? parent + name : parent + "." + name;
}

std::string bytesText(uint64_t bytes) {
    std::string text = std::to_string(bytes) + " B";
    if (bytes >= (1u << 20))
        text += " (" + std::to_string(bytes >> 20) + " MiB)";
    else if (bytes >= (1u << 10))
        text += " (" + std::to_string(bytes >> 10) + " KiB)";
    return text;
}

} // namespace

int64_t DebugAdapter::reference(Reference reference) {
    references_.push_back(std::move(reference));
    // mutation 303: a reference stands for the value handed out before it
    return int64_t(references_.size()) - (compilerMutation() == 303 ? 1 : 0);
}

DebugAdapter::Reply DebugAdapter::threads() {
    if (debugger_ != nullptr && stopped_)
        lastThreads_ = debugger_->threads();
    json::Array result;
    for (const Thread &thread : lastThreads_) {
        std::string name = thread.name;
        if (thread.id != 1)
            name += " #" + std::to_string(thread.id);
        if (stopped_ && !thread.state.empty())
            name += " (" + thread.state + ")";
        result.push_back(json::Object{{"id", int64_t(thread.id)}, {"name", json::fixUTF8(name)}});
    }
    if (result.empty())
        result.push_back(json::Object{{"id", 1}, {"name", "main"}});
    return success(json::Object{{"threads", std::move(result)}});
}

json::Object DebugAdapter::frameObject(const Frame &frame) {
    std::filesystem::path path(frame.path);
    json::Object source{{"name", json::fixUTF8(path.filename().string())}};
    // the embedded standard sources have no file: the editor asks the extension for them
    llvm::StringRef standard = frame.path;
    if (frame.isStandard && standard.consume_front("std/")) {
        source["path"] = "saqut-std:/" + standard.str();
        source["presentationHint"] = "deemphasize";
    } else
        source["path"] =
            json::fixUTF8((std::filesystem::path(directory_) / path).lexically_normal().string());
    int64_t line = int64_t(frame.line) - (linesStartAt1_ ? 0 : 1);
    int64_t column = std::max<int64_t>(frame.column, 1) - (columnsStartAt1_ ? 0 : 1);
    json::Object result{{"id", int64_t(frame.id)},
                        {"name", json::fixUTF8(frame.function)},
                        {"source", std::move(source)},
                        {"line", std::max<int64_t>(line, 0)},
                        {"column", column}};
    if (frame.isStandard)
        result["presentationHint"] = "subtle";
    return result;
}

DebugAdapter::Reply DebugAdapter::stackTrace(const json::Object &arguments) {
    if (!stopped_)
        return failure("the program is not stopped");
    uint64_t thread = uint64_t(arguments.getInteger("threadId").value_or(1));
    auto found = stacks_.find(thread);
    if (found == stacks_.end())
        found = stacks_.emplace(thread, debugger_->stack(thread)).first;
    const std::vector<Frame> &frames = found->second;
    size_t first = size_t(std::max<int64_t>(arguments.getInteger("startFrame").value_or(0), 0));
    int64_t levels = arguments.getInteger("levels").value_or(0);
    json::Array result;
    for (size_t i = first; i < frames.size(); ++i) {
        if (levels > 0 && result.size() >= size_t(levels))
            break;
        result.push_back(frameObject(frames[i]));
    }
    return success(
        json::Object{{"stackFrames", std::move(result)}, {"totalFrames", int64_t(frames.size())}});
}

DebugAdapter::Reply DebugAdapter::scopes(const json::Object &arguments) {
    if (!stopped_)
        return failure("the program is not stopped");
    uint64_t frame = uint64_t(arguments.getInteger("frameId").value_or(0));
    json::Array result{
        json::Object{{"name", "Locals"},
                     {"presentationHint", "locals"},
                     {"variablesReference", reference({Reference::Kind::Locals, frame, false, ""})},
                     {"expensive", false}},
        json::Object{{"name", "Memory"},
                     {"variablesReference", reference({Reference::Kind::Memory, 0, false, ""})},
                     {"expensive", true}}};
    return success(json::Object{{"scopes", std::move(result)}});
}

json::Object DebugAdapter::variableObject(const Variable &variable, const std::string &path) {
    int64_t children = 0;
    if (variable.children != 0)
        children = reference(
            {Reference::Kind::Children, variable.children, variable.indexedCount != 0, path});
    json::Object result{{"name", json::fixUTF8(variable.name)},
                        {"value", json::fixUTF8(variable.value)},
                        {"type", json::fixUTF8(variable.type)},
                        {"variablesReference", children}};
    if (variable.indexedCount != 0 && children != 0)
        result["indexedVariables"] = int64_t(variable.indexedCount);
    return result;
}

DebugAdapter::Reply DebugAdapter::variables(const json::Object &arguments) {
    int64_t wanted = arguments.getInteger("variablesReference").value_or(0);
    if (!stopped_ || wanted <= 0 || size_t(wanted) > references_.size())
        return failure("these variables are no longer available");
    Reference source = references_[size_t(wanted) - 1]; // by value: new references are added
    uint64_t start = uint64_t(std::max<int64_t>(arguments.getInteger("start").value_or(0), 0));
    uint64_t count = uint64_t(std::max<int64_t>(arguments.getInteger("count").value_or(0), 0));
    auto filter = arguments.getString("filter");
    json::Array result;
    if (source.kind == Reference::Kind::Memory) {
        MemoryUse use = debugger_->memoryUse();
        std::pair<const char *, std::string> rows[] = {
            {"live objects", std::to_string(use.liveObjects)},
            {"live object bytes", bytesText(use.liveBytes)},
            {"process memory", bytesText(use.residentBytes)}};
        for (const auto &[name, value] : rows)
            result.push_back(
                json::Object{{"name", name}, {"value", value}, {"variablesReference", 0}});
    } else if (source.kind == Reference::Kind::Locals) {
        std::vector<Variable> locals = debugger_->locals(source.id);
        for (uint64_t i = start; i < locals.size() && (count == 0 || result.size() < count); ++i)
            result.push_back(variableObject(locals[i], locals[i].name));
    } else if (!filter || *filter != (source.array ? "named" : "indexed")) {
        for (const Variable &child : debugger_->children(source.id, start, count))
            result.push_back(variableObject(child, memberPath(source.path, child.name)));
    }
    // evaluateName lets the editor add a shown value to the watch list
    if (source.kind != Reference::Kind::Memory)
        for (json::Value &value : result) {
            json::Object &item = *value.getAsObject();
            item["evaluateName"] =
                memberPath(source.path, item.getString("name").value_or("").str());
        }
    return success(json::Object{{"variables", std::move(result)}});
}

// Resting the mouse on a word that cannot be evaluated is no mistake of the user's.
DebugAdapter::Reply DebugAdapter::evaluate(const json::Object &arguments) {
    Reply reply = evaluateExpression(arguments);
    reply.showUser = arguments.getString("context").value_or("") != "hover";
    return reply;
}

DebugAdapter::Reply DebugAdapter::evaluateExpression(const json::Object &arguments) {
    if (!stopped_)
        return failure("the program is not stopped");
    std::string expression = arguments.getString("expression").value_or("").trim().str();
    auto frame = arguments.getInteger("frameId");
    if (!frame)
        return failure("select a stack frame to evaluate in");
    std::string error;
    auto value = debugger_->evaluate(uint64_t(*frame), expression, error);
    if (!value)
        return failure(error.empty() ? "cannot evaluate '" + expression + "'" : error);
    json::Object described = variableObject(*value, expression);
    json::Object body{{"result", *described.get("value")},
                      {"type", *described.get("type")},
                      {"variablesReference", *described.get("variablesReference")}};
    if (const json::Value *indexed = described.get("indexedVariables"))
        body["indexedVariables"] = *indexed;
    return success(std::move(body));
}

DebugAdapter::Reply DebugAdapter::exceptionInfo() {
    if (panic_.empty())
        return failure("the program did not panic");
    return success(
        json::Object{{"exceptionId", "panic"}, {"description", panic_}, {"breakMode", "always"}});
}

} // namespace saqut::debugger

// The message loop, the lifecycle and the document notifications.
#include "language/LanguageServer.h"

#include "language/CrashReport.h"
#include "language/EditorFeatures.h"
#include "language/Uri.h"
#include "support/CompilerMutation.h"

#include <csignal>
#include <cstdio>
#include <exception>
#include <unistd.h>

namespace saqut::language {

namespace json = llvm::json;

namespace {

// Edits closer together than this are checked once.
constexpr std::chrono::milliseconds kQuiet{150};

constexpr int kInvalidRequest = -32600;
constexpr int kMethodNotFound = -32601;
constexpr int kInternalError = -32603;
constexpr int kServerNotInitialized = -32002;
constexpr int kRequestFailed = -32803;
constexpr int kRequestCancelled = -32800;

bool isQuery(llvm::StringRef method) {
    return method == "textDocument/definition" || method == "textDocument/hover" ||
           method == "textDocument/references" || method == "textDocument/documentSymbol" ||
           method == "textDocument/completion" || method == "textDocument/codeAction" ||
           method == "textDocument/signatureHelp";
}

} // namespace

int runLanguageServer() {
    std::signal(SIGPIPE, SIG_IGN);
    installCrashReport();
    int output = ::dup(STDOUT_FILENO);
    if (output < 0 || ::dup2(STDERR_FILENO, STDOUT_FILENO) < 0) {
        std::fprintf(stderr, "saqut lsp: cannot set up the output\n");
        return 1;
    }
    MessageStream stream(STDIN_FILENO, output);
    Inbox inbox;
    inbox.start(stream);
    int code = LanguageServer(stream, inbox).run();
    inbox.join();
    ::close(output);
    return code;
}

LanguageServer::LanguageServer(MessageStream &stream, Inbox &inbox)
    : stream_(stream), inbox_(inbox),
      publisher_(documents_, project_, [&stream](json::Value message) { stream.write(message); }) {}

int LanguageServer::run() {
    auto quietSince = std::chrono::steady_clock::now();
    for (;;) {
        std::optional<std::chrono::milliseconds> wait;
        if (publisher_.pending()) {
            auto passed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - quietSince);
            wait = passed < kQuiet ? kQuiet - passed : std::chrono::milliseconds(0);
        }
        bool ended = false;
        std::optional<json::Value> message = inbox_.take(wait, ended);
        if (!message) {
            if (ended)
                break;
            rememberWork("checking documents for diagnostics");
            flush();
            continue;
        }
        const json::Object *object = message->getAsObject();
        if (!object) {
            replyError(nullptr, kInvalidRequest, "a message must be an object");
            continue;
        }
        llvm::StringRef method = object->getString("method").value_or("");
        if (method == "exit")
            break;
        dispatch(*object);
        if (method.starts_with("textDocument/did") || method.starts_with("workspace/did"))
            quietSince = std::chrono::steady_clock::now();
    }
    return shutdown_ ? 0 : 1;
}

void LanguageServer::flush() {
    publisher_.flush([this] { return inbox_.hasPendingEdit(); });
}

void LanguageServer::dispatch(const json::Object &message) {
    const json::Value *id = message.get("id");
    std::optional<llvm::StringRef> method = message.getString("method");
    if (!method) {
        // a response to a request of ours needs nothing; anything else is not a request
        if (id && !message.get("result") && !message.get("error"))
            replyError(*id, kInvalidRequest, "no method");
        return;
    }
    static const json::Object kNoParams;
    const json::Object *params = message.getObject("params");
    if (!params)
        params = &kNoParams;
    rememberMessage(*method, params);
    try {
        if (id)
            handleRequest(*id, *method, *params);
        else
            handleNotification(*method, *params);
    } catch (const std::exception &failure) {
        std::fprintf(stderr, "saqut lsp: %s failed: %s\n", method->str().c_str(), failure.what());
        if (id)
            replyError(*id, kInternalError, "internal error");
    }
}

void LanguageServer::handleRequest(const json::Value &id, llvm::StringRef method,
                                   const json::Object &params) {
    if (inbox_.takeCancelled(id))
        return replyError(id, kRequestCancelled, "cancelled");
    if (method == "initialize") {
        if (initialized_)
            return replyError(id, kInvalidRequest, "already initialized");
        initialized_ = true;
        return reply(id, initialize(params));
    }
    if (!initialized_)
        return replyError(id, kServerNotInitialized, "not initialized");
    if (shutdown_)
        return replyError(id, kInvalidRequest, "shutting down");
    if (method == "shutdown") {
        shutdown_ = true;
        return reply(id, nullptr);
    }
    if (method == "textDocument/prepareRename" || method == "textDocument/rename") {
        flush();
        std::string refusal;
        json::Value result = rename(method, params, refusal);
        if (!refusal.empty())
            return replyError(id, kRequestFailed, refusal);
        return reply(id, std::move(result));
    }
    if (method == "textDocument/formatting")
        return reply(id, formatting(params));
    if (FeatureHandler feature = findFeature(method)) {
        flush();
        FeatureContext context{documents_, project_, publisher_};
        return reply(id, feature(context, params));
    }
    if (method == "saqut/standardSource" || isQuery(method)) {
        if (isQuery(method))
            flush();
        return reply(id, query(method, params));
    }
    replyError(id, kMethodNotFound, "unknown method");
}

void LanguageServer::handleNotification(llvm::StringRef method, const json::Object &params) {
    if (!initialized_ || shutdown_)
        return;
    if (method == "textDocument/didOpen")
        didOpen(params);
    else if (method == "textDocument/didChange")
        didChange(params);
    else if (method == "textDocument/didClose")
        didClose(params);
    else if (method == "textDocument/didSave" || method == "workspace/didChangeWatchedFiles")
        documents_.markAll(); // the disk changed
    else if (method == "workspace/didChangeWorkspaceFolders")
        didChangeFolders(params);
}

json::Value LanguageServer::initialize(const json::Object &params) {
    if (const json::Object *capabilities = params.getObject("capabilities"))
        if (const json::Object *text = capabilities->getObject("textDocument"))
            if (const json::Object *definition = text->getObject("definition"))
                linkSupport_ = definition->getBoolean("linkSupport").value_or(false);
    readRoots(params);
    json::Object sync{{"openClose", true}, {"change", 2}, {"save", true}};
    json::Object capabilities{
        {"positionEncoding", "utf-16"},
        {"textDocumentSync", std::move(sync)},
        {"definitionProvider", true},
        {"hoverProvider", true},
        {"referencesProvider", true},
        {"renameProvider", json::Object{{"prepareProvider", true}}},
        {"documentSymbolProvider", true},
        {"documentFormattingProvider", true},
        {"signatureHelpProvider", json::Object{{"triggerCharacters", json::Array{"(", ","}},
                                               {"retriggerCharacters", json::Array{")"}}}},
        {"codeActionProvider", json::Object{{"codeActionKinds", json::Array{"quickfix"}}}},
        {"completionProvider", json::Object{{"triggerCharacters", json::Array{".", "\"", "/"}}}}};
    addFeatureCapabilities(capabilities);
    capabilities["workspace"] = json::Object{
        {"workspaceFolders", json::Object{{"supported", true}, {"changeNotifications", true}}}};
    return json::Object{
        {"capabilities", std::move(capabilities)},
        {"serverInfo", json::Object{{"name", "saqut"}, {"version", SAQUT_VERSION}}}};
}

void LanguageServer::readRoots(const json::Object &params) {
    std::vector<std::string> roots;
    auto add = [&](std::optional<llvm::StringRef> uri) {
        if (uri)
            if (std::optional<std::string> path = pathFromUri(*uri))
                roots.push_back(*path);
    };
    if (const json::Array *folders = params.getArray("workspaceFolders"))
        for (const json::Value &folder : *folders)
            if (const json::Object *object = folder.getAsObject())
                add(object->getString("uri"));
    if (roots.empty())
        add(params.getString("rootUri"));
    roots_ = std::move(roots);
    if (compilerMutation() != 547) // mutation 547: the workspace is ignored
        project_.setRoots(roots_);
}

// Folders added to or removed from the window after `initialize`.
void LanguageServer::didChangeFolders(const json::Object &params) {
    const json::Object *event = params.getObject("event");
    if (!event)
        return;
    for (const char *kind : {"removed", "added"}) {
        const json::Array *folders = event->getArray(kind);
        if (!folders)
            continue;
        for (const json::Value &folder : *folders) {
            const json::Object *object = folder.getAsObject();
            std::optional<std::string> path =
                object ? pathFromUri(object->getString("uri").value_or("")) : std::nullopt;
            if (!path)
                continue;
            std::erase(roots_, *path);
            if (llvm::StringRef(kind) == "added")
                roots_.push_back(*path);
        }
    }
    project_.setRoots(roots_);
}

void LanguageServer::didOpen(const json::Object &params) {
    const json::Object *item = params.getObject("textDocument");
    if (!item)
        return;
    std::optional<llvm::StringRef> uri = item->getString("uri");
    std::optional<llvm::StringRef> text = item->getString("text");
    // the standard library is read only and already part of every program
    if (!uri || !text || uri->starts_with("saqut-std:"))
        return;
    Document &document =
        documents_.open(uri->str(), text->str(), item->getInteger("version").value_or(0));
    documents_.markDependents(document.key);
    for (auto &[other, open] : documents_.all())
        if (open.importFailed)
            open.dirty = true;
}

void LanguageServer::didChange(const json::Object &params) {
    const json::Object *item = params.getObject("textDocument");
    const json::Array *changes = params.getArray("contentChanges");
    if (!item || !changes)
        return;
    Document *document = documents_.find(item->getString("uri").value_or("").str());
    if (!document)
        return;
    for (const json::Value &change : *changes)
        if (!applyContentChange(document->text, change))
            std::fprintf(stderr, "saqut lsp: ignored a malformed change\n");
    document->version = item->getInteger("version").value_or(document->version);
    document->dirty = true;
    documents_.markDependents(document->key);
}

void LanguageServer::didClose(const json::Object &params) {
    const json::Object *item = params.getObject("textDocument");
    if (!item)
        return;
    std::string uri = item->getString("uri").value_or("").str();
    Document *document = documents_.find(uri);
    if (!document)
        return;
    std::string key = document->key;
    documents_.close(uri);
    documents_.markDependents(key); // they read the disk again
    publisher_.publish();
}

void LanguageServer::reply(const json::Value &id, json::Value result) {
    stream_.write(json::Object{{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}});
}

void LanguageServer::replyError(const json::Value &id, int code, llvm::StringRef message) {
    json::Object error{{"code", code}, {"message", message.str()}};
    stream_.write(json::Object{{"jsonrpc", "2.0"}, {"id", id}, {"error", std::move(error)}});
}

} // namespace saqut::language

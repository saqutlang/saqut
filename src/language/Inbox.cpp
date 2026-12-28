#include "language/Inbox.h"

#include <llvm/Support/raw_ostream.h>

#include <cstdio>

namespace saqut::language {

namespace json = llvm::json;

namespace {

std::string idKey(const json::Value &id) {
    std::string out;
    llvm::raw_string_ostream(out) << id;
    return out;
}

llvm::StringRef methodOf(const json::Value &message) {
    if (const json::Object *object = message.getAsObject())
        return object->getString("method").value_or("");
    return "";
}

} // namespace

void Inbox::start(MessageStream &stream) {
    reader_ = std::thread([this, &stream] { readAll(stream); });
}

void Inbox::join() {
    if (reader_.joinable())
        reader_.join();
}

void Inbox::readAll(MessageStream &stream) {
    size_t bad = 0;
    while (std::optional<json::Value> message = stream.read()) {
        if (stream.badMessages() != bad) {
            bad = stream.badMessages();
            std::fprintf(stderr, "saqut lsp: skipped a message that is not valid JSON\n");
        }
        llvm::StringRef method = methodOf(*message);
        bool last = method == "exit";
        {
            std::lock_guard<std::mutex> guard(lock_);
            if (method == "$/cancelRequest") {
                const json::Object *params = message->getAsObject()->getObject("params");
                if (params && params->get("id")) {
                    // an answered request leaves its id here: the oldest ones give way
                    if (cancelled_.size() == 1024)
                        cancelled_.pop_front();
                    cancelled_.push_back(idKey(*params->get("id")));
                }
                continue;
            }
            messages_.push_back(std::move(*message));
        }
        arrived_.notify_one();
        if (last)
            break;
    }
    {
        std::lock_guard<std::mutex> guard(lock_);
        ended_ = true;
    }
    arrived_.notify_one();
}

std::optional<json::Value> Inbox::take(std::optional<std::chrono::milliseconds> wait, bool &ended) {
    std::unique_lock<std::mutex> guard(lock_);
    auto ready = [this] { return ended_ || !messages_.empty(); };
    if (wait)
        arrived_.wait_for(guard, *wait, ready);
    else
        arrived_.wait(guard, ready);
    if (messages_.empty()) {
        ended = ended_;
        return std::nullopt;
    }
    json::Value message = std::move(messages_.front());
    messages_.pop_front();
    return message;
}

bool Inbox::hasPendingEdit() {
    std::lock_guard<std::mutex> guard(lock_);
    for (const json::Value &message : messages_) {
        llvm::StringRef method = methodOf(message);
        if (method == "textDocument/didChange" || method == "textDocument/didOpen" ||
            method == "textDocument/didClose")
            return true;
    }
    return false;
}

bool Inbox::takeCancelled(const json::Value &id) {
    std::lock_guard<std::mutex> guard(lock_);
    return std::erase(cancelled_, idKey(id)) != 0;
}

} // namespace saqut::language

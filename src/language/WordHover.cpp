// See WordHover.h.
#include "language/WordHover.h"

#include "frontend/Lexer.h"

#include <string_view>
#include <vector>

namespace saqut::language {

using frontend::Token;
using frontend::TokenKind;

namespace {

struct Word {
    std::string_view name;
    const char *signature; // the head and the members
    const char *summary;
};

constexpr Word kHandles[] = {
    {"channel",
     "channel<T>(capacity : int)\n{\n    length : int;\n    capacity : int;\n"
     "    bool send(value : T);\n    opt<T> receive();\n    void onMessage(callback : void(T));\n"
     "    void close();\n}",
     "A queue between threads. `send` waits for room and `receive` for a value; after `close`, "
     "`send` gives false and `receive` gives null once the queue is empty."},
    {"mutex", "mutex<T>(value : T)\nlock (mutex as value) { ... }",
     "One value that threads change in turn. It has no members: `lock` gives the value for the "
     "length of its block."},
    {"atomic",
     "atomic<T>(value : T)\n{\n    T get();\n    void set(next : T);\n"
     "    bool compareExchange(expected : T, desired : T);\n    void add(amount : T);\n"
     "    void sub(amount : T);\n}",
     "One value that threads change safely without a lock: `int`, `long`, `uint`, `bool` or "
     "`decimal` (`bool` has no `add` and `sub`)."},
};

constexpr Word kConstraints[] = {
    {"Equatable", "constraint Equatable", "The type argument has `==` and `!=`."},
    {"Comparable", "constraint Comparable",
     "The type argument has an order: `<`, `<=`, `>`, `>=`, and `==`."},
    {"Hashable", "constraint Hashable", "The type argument can be a key of a `Map` or a `Set`."},
    {"Serializable", "constraint Serializable",
     "The type argument can be written by `serialize` and read back."},
};

} // namespace

std::optional<Hover> wordHover(const frontend::SourceFile &file, size_t offset) {
    frontend::DiagnosticSink sink;
    std::vector<Token> tokens;
    for (const Token &token : frontend::lexAll(file, sink))
        if (!token.isTrivia() && token.kind != TokenKind::EndOfFile)
            tokens.push_back(token);
    for (size_t i = 0; i < tokens.size(); ++i) {
        const Token &token = tokens[i];
        if (offset < token.span.begin || offset >= token.span.end)
            continue;
        std::string_view before = i > 0 ? tokens[i - 1].text : "";
        std::string_view after = i + 1 < tokens.size() ? tokens[i + 1].text : "";
        for (const Word &word : kHandles)
            if (token.text == word.name && after == "<")
                return Hover{token.span, word.signature, word.summary, {}};
        for (const Word &word : kConstraints)
            if (token.text == word.name && before == ":")
                return Hover{token.span, word.signature, word.summary, {}};
    }
    return std::nullopt;
}

} // namespace saqut::language

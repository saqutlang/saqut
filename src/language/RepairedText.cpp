// See RepairedText.h.
#include "language/RepairedText.h"

#include "compiler/ProgramInfo.h"
#include "driver/ModuleLoader.h"
#include "frontend/Lexer.h"

#include <unordered_map>

namespace saqut::language {

using frontend::Token;

namespace {

bool isWordByte(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

// The closers for what `text` leaves open, innermost first. `braces`: `}` or `)` and `]`.
std::string closers(const std::string &text, bool braces) {
    frontend::DiagnosticSink sink;
    frontend::SourceFile file("completion", text);
    std::string open;
    for (const Token &token : frontend::lexAll(file, sink)) {
        if (token.isTrivia() || token.text.size() != 1)
            continue;
        char c = token.text[0];
        if (c == '(' || c == '[' || c == '{')
            open += c;
        else if ((c == ')' || c == ']' || c == '}') && !open.empty())
            open.pop_back();
    }
    std::string result;
    for (size_t i = open.size(); i-- > 0;) {
        if (braces && open[i] == '{')
            result += "}";
        if (!braces && open[i] == '{')
            break; // parentheses of an outer block do not belong to this statement
        if (!braces)
            result += open[i] == '(' ? ")" : "]";
    }
    return result;
}

} // namespace

std::vector<std::string> repairedTexts(std::string_view text, size_t offset) {
    size_t begin = offset, end = offset;
    while (begin > 0 && isWordByte(text[begin - 1]))
        --begin;
    while (end < text.size() && isWordByte(text[end]))
        ++end;
    std::string head = std::string(text.substr(0, begin)) + std::string(compiler::kProbeName);
    std::string tail(text.substr(end));
    std::string close = closers(head, false);
    std::vector<std::string> result;
    for (const std::string &middle :
         {std::string(), close + ";", std::string(";"), close + " {}", close + " = 0;"})
        result.push_back(head + middle + tail);
    result.push_back(head + close + ";"); // without what follows
    result.push_back(head + close + " {}");
    for (std::string &candidate : result)
        candidate += "\n" + closers(candidate, true);
    return result;
}

std::string bareStatementText(std::string_view text, size_t offset) {
    frontend::DiagnosticSink sink;
    frontend::SourceFile file("completion", std::string(text.substr(0, offset)));
    size_t start = 0;
    for (const Token &token : frontend::lexAll(file, sink))
        if (!token.isTrivia() && (token.text == ";" || token.text == "{" || token.text == "}"))
            start = token.span.end;
    std::string result =
        std::string(text.substr(0, start)) + " " + std::string(compiler::kProbeName) + ";";
    return result + "\n" + closers(result, true);
}

compiler::CheckedProgram checkWith(const compiler::CheckedProgram &original,
                                   const std::string &path, const std::string &replacement) {
    std::unordered_map<std::string, std::string> texts;
    for (const auto &file : original.sources().files)
        texts[file->name()] = std::string(file->text());
    texts[path] = replacement;
    auto reader = [&](const std::string &asked, std::string &error) -> std::optional<std::string> {
        auto found = texts.find(asked);
        if (found != texts.end())
            return found->second;
        error = "not part of the program";
        return std::nullopt;
    };
    frontend::DiagnosticSink sink;
    driver::ModuleLoader loader(sink, reader);
    loader.load(original.sources().files.front()->name(), true);
    compiler::CheckOptions options;
    options.editor = true;
    return compiler::checkProgram(loader.takeSources(), std::move(sink), options);
}

} // namespace saqut::language

// The text being typed rarely parses (`a.` and a line end, `foo(a.`, an open block), so a few
// repaired forms are tried until the checker reaches the placeholder.
#include "compiler/ProgramInfo.h"
#include "frontend/Lexer.h"
#include "language/Completion.h"
#include "language/CursorContext.h"
#include "support/CompilerMutation.h"

#include <algorithm>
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

// The cursor's word follows a `.`: only members belong there.
bool afterDot(std::string_view text, size_t offset) {
    while (offset > 0 && isWordByte(text[offset - 1]))
        --offset;
    while (offset > 0 && (text[offset - 1] == ' ' || text[offset - 1] == '\t' ||
                          text[offset - 1] == '\n' || text[offset - 1] == '\r'))
        --offset;
    return offset > 0 && text[offset - 1] == '.';
}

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

CompletionSlot slotOf(compiler::Probe::Kind kind) {
    if (kind == compiler::Probe::Kind::Name)
        return CompletionSlot::Value;
    if (kind == compiler::Probe::Kind::Type)
        return CompletionSlot::Type;
    return CompletionSlot::None;
}

} // namespace

std::vector<Completion> Analysis::completionsAt(const frontend::SourceFile &file, size_t offset,
                                                char typed, CompletionSlot *slot) const {
    CompletionSlot ignored;
    CompletionSlot &found = slot != nullptr ? *slot : ignored;
    found = CompletionSlot::None;
    offset = std::min(offset, file.size());
    if (auto paths = importPathCompletions(file, offset))
        return std::move(*paths);
    // elsewhere these open a string, a comment or a division
    if ((typed == '"' || typed == '/') &&
        compilerMutation() != 430) // mutation 430: they list names
        return {};
    if (checked_.sources().files.empty() || inCommentOrString(file, offset))
        return {};
    ImportPlace place = importPlace(file, offset);
    if (compilerMutation() == 427) // mutation 427: an import statement is like any other
        place = ImportPlace::None;
    if (place == ImportPlace::Nothing)
        return {};
    if (place == ImportPlace::From)
        return {{"from", "keyword", {}, SymbolKind::Keyword, {}, false}};
    std::vector<std::string> candidates = repairedTexts(file.text(), offset);
    for (const std::string &candidate : candidates) {
        compiler::CheckedProgram patched = checkWith(checked_, file.name(), candidate);
        std::vector<Completion> result = listCompletions(patched);
        CompletionSlot here = slotOf(patched.program().record.probe.kind);
        if (afterNew(file, offset) && here != CompletionSlot::None)
            here = CompletionSlot::NewType;
        if (here != CompletionSlot::None)
            found = here;
        if (afterNew(file, offset) &&
            compilerMutation() != 429) // mutation 429: any type after `new`
            std::erase_if(result, [](const Completion &item) {
                return item.kind != SymbolKind::Class && item.name != "channel";
            });
        if (!result.empty())
            return result;
    }
    // no list of names is better than a wrong one
    if (place == ImportPlace::Names || afterDot(file.text(), offset)) {
        found = CompletionSlot::None;
        return {};
    }
    if (found == CompletionSlot::None) // no placeholder was reached
        found = afterNew(file, offset) ? CompletionSlot::NewType : CompletionSlot::Value;
    return topLevelCompletions(checked_, file.id());
}

} // namespace saqut::language

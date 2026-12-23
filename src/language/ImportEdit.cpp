// See ImportEdit.h.
#include "language/ImportEdit.h"

#include "frontend/Lexer.h"
#include "frontend/Parser.h"
#include "language/Uri.h"
#include "support/CompilerMutation.h"

#include <filesystem>

namespace saqut::language {

using frontend::NodeKind;
using frontend::SyntaxNode;
using frontend::Token;
using frontend::TokenKind;

namespace {

struct Text {
    const frontend::SourceFile &file;
    std::vector<Token> tokens; // with trivia
    std::string newline;

    TextChange insert(size_t offset, std::string text) const {
        return {file.span(offset, offset), std::move(text)};
    }
    size_t lineEnd(size_t offset) const {
        size_t end = file.text().find_first_of("\r\n", offset);
        return end == std::string_view::npos ? file.size() : end;
    }
    size_t lineStart(size_t offset) const { return file.lineStart(file.lineColumn(offset).line); }
};

// The `{` and `}` of an import; false when the statement is too broken to extend.
bool braces(const Text &text, const SyntaxNode &import, size_t &open, size_t &close) {
    open = close = std::string_view::npos;
    for (const Token &token : text.tokens) {
        if (token.span.begin < import.span.begin || token.span.end > import.span.end)
            continue;
        if (token.kind == TokenKind::LeftBrace && open == std::string_view::npos)
            open = token.span.begin;
        if (token.kind == TokenKind::RightBrace && close == std::string_view::npos)
            close = token.span.begin;
    }
    return open != std::string_view::npos && close != std::string_view::npos && open < close;
}

bool isSameModule(const Text &text, const SyntaxNode &import, const ImportTarget &target) {
    if (import.children.empty() || import.children.back()->kind != NodeKind::String)
        return false;
    std::string written = frontend::decodeStringLiteral(import.children.back()->text);
    if (target.key.empty())
        return written == target.path;
    auto directory = std::filesystem::path(text.file.name()).parent_path();
    return written.ends_with(".sqt") &&
           canonicalPath((directory / written).lexically_normal().string()) == target.key;
}

// Behind the last name of the list.
std::vector<TextChange> extend(const Text &text, const SyntaxNode &import,
                               const std::string &name) {
    size_t open = 0, close = 0;
    if (!braces(text, import, open, close))
        return {};
    std::string_view source = text.file.text();
    const SyntaxNode *last = nullptr;
    for (const SyntaxNode *child : import.children)
        if (child->kind == NodeKind::ImportSpecifier)
            last = child;
    if (last == nullptr) {
        bool spaced = open + 1 < close && source[open + 1] == ' ';
        return {{text.file.span(open + 1, close), spaced ? " " + name + " " : name}};
    }
    size_t comma = std::string_view::npos;
    for (const Token &token : text.tokens)
        if (token.span.begin >= last->span.end && token.span.end <= close &&
            token.kind == TokenKind::Comma)
            comma = token.span.begin;
    // a list may not end with a comma, so a written one gets the name and no new one follows
    bool hasComma = comma != std::string_view::npos &&
                    compilerMutation() != 537; // mutation 537: the written comma is ignored
    size_t anchor = hasComma ? comma + 1 : last->span.end;
    bool multiline = source.substr(open, close - open).find('\n') != std::string_view::npos;
    if (!multiline || compilerMutation() == 538) // mutation 538: a long list stays on one line
        return {text.insert(anchor, (hasComma ? " " : ", ") + name)};

    size_t start = text.lineStart(last->span.begin);
    size_t first = source.find_first_not_of(" \t", start);
    std::string indent = first == last->span.begin
                             ? std::string(source.substr(start, first - start))
                             : std::string("    ");
    size_t rest = source.find_first_not_of(" \t", anchor);
    if (rest != std::string_view::npos && source.substr(rest, 2) == "//") {
        std::vector<TextChange> changes;
        if (!hasComma)
            changes.push_back(text.insert(anchor, ","));
        changes.push_back(text.insert(text.lineEnd(rest), text.newline + indent + name));
        return changes;
    }
    return {text.insert(anchor, (hasComma ? "" : ",") + text.newline + indent + name)};
}

bool isSpaced(const Text &text, const std::vector<const SyntaxNode *> &imports) {
    for (const SyntaxNode *import : imports) {
        size_t open = 0, close = 0;
        if (braces(text, *import, open, close) && open + 1 < close)
            return std::string_view(" \r\n").find(text.file.text()[open + 1]) !=
                   std::string_view::npos;
    }
    return true;
}

// A file without imports: behind the leading comments. A comment directly above the first
// declaration is that declaration's documentation and stays with it.
TextChange atTop(const Text &text, const std::string &line) {
    std::string_view source = text.file.text();
    size_t code = source.size();
    std::vector<const Token *> comments;
    for (const Token &token : text.tokens) {
        if (token.kind == TokenKind::EndOfFile)
            break;
        if (!token.isTrivia()) {
            code = token.span.begin;
            break;
        }
        if (token.kind == TokenKind::LineComment || token.kind == TokenKind::BlockComment)
            comments.push_back(&token);
    }
    if (compilerMutation() == 539) // mutation 539: the import goes above the comments
        return text.insert(0, line + text.newline);
    if (code == source.size()) {
        bool ended = source.empty() || source.back() == '\n';
        return text.insert(code, (ended ? "" : text.newline) + line + text.newline);
    }
    size_t at = text.lineStart(code);
    // walk up over the comments that touch the declaration
    for (size_t i = comments.size(); i-- > 0;) {
        size_t end = comments[i]->span.end;
        if (end > at || text.file.lineColumn(end).line + 1 != text.file.lineColumn(at).line)
            break;
        at = text.lineStart(comments[i]->span.begin);
    }
    return text.insert(at, line + text.newline + text.newline);
}

} // namespace

std::vector<TextChange> importChanges(const frontend::SourceFile &file,
                                      const ImportTarget &target) {
    frontend::DiagnosticSink sink;
    frontend::SyntaxTree tree = frontend::parseSourceUnit(file, sink);
    Text text{file, frontend::lexAll(file, sink),
              file.text().find("\r\n") != std::string_view::npos ? "\r\n" : "\n"};
    if (compilerMutation() == 540) // mutation 540: line ends are always LF
        text.newline = "\n";
    std::vector<const SyntaxNode *> imports;
    for (const SyntaxNode *item : tree.root->children)
        if (item->kind == NodeKind::Import)
            imports.push_back(item);
    for (const SyntaxNode *import : imports) {
        if (compilerMutation() == 541 || // mutation 541: every import gets its own line
            !isSameModule(text, *import, target))
            continue;
        std::vector<TextChange> changes = extend(text, *import, target.name);
        if (!changes.empty())
            return changes;
    }
    std::string inside = isSpaced(text, imports) ? " " + target.name + " " : target.name;
    std::string line = "import {" + inside + "} from \"" + target.path + "\";";
    if (imports.empty())
        return {atTop(text, line)};
    size_t end = imports.back()->span.end;
    return {text.insert(text.lineEnd(end == 0 ? 0 : end - 1), text.newline + line)};
}

} // namespace saqut::language

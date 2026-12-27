// Parses, lays out, writes the text and checks that only blanks changed.
#include "format/Formatter.h"

#include "format/Layout.h"
#include "frontend/Diagnostic.h"
#include "frontend/Lexer.h"
#include "frontend/Parser.h"
#include "support/CompilerMutation.h"

namespace saqut::format {

using frontend::Severity;
using frontend::SourceFile;
using frontend::TokenKind;

namespace {

constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";

std::string unixLineEnds(std::string_view bytes) {
    std::string text;
    text.reserve(bytes.size());
    for (size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] != '\r')
            text += bytes[i];
        else if (i + 1 == bytes.size() || bytes[i + 1] != '\n')
            text += '\n';
    }
    return text;
}

struct Parsed {
    std::unique_ptr<SourceFile> file;
    frontend::SyntaxTree tree;
    std::vector<Item> items;
    std::string error;
};

Parsed parse(std::string_view text, const std::string &name) {
    Parsed parsed;
    frontend::DiagnosticSink sink;
    parsed.file = std::make_unique<SourceFile>(SourceFile::load(name, text, sink));
    frontend::DiagnosticSink lexed;
    std::vector<frontend::Token> tokens = frontend::lexAll(*parsed.file, lexed);
    parsed.tree = frontend::parseSourceUnit(*parsed.file, sink);
    for (const frontend::Diagnostic &diagnostic : sink.diagnostics())
        if (diagnostic.severity == Severity::Error)
            parsed.error += frontend::formatDiagnostic(diagnostic, *parsed.file) + "\n";
    if (!parsed.error.empty())
        return parsed;
    parsed.items = makeItems(tokens, parsed.file->text());
    assignRoles(parsed.items, *parsed.tree.root);
    if (splitTypeClosers(parsed.items, tokens)) {
        parsed.items = makeItems(tokens, parsed.file->text());
        assignRoles(parsed.items, *parsed.tree.root);
    }
    return parsed;
}

std::string write(const std::vector<Item> &items, const std::vector<Placed> &placed) {
    std::string text;
    for (size_t i = 0; i < items.size(); ++i) {
        if (placed[i].breakBefore)
            text += placed[i].blankBefore ? "\n\n" : "\n";
        text.append(placed[i].spaces, ' ');
        text += items[i].text;
    }
    if (!text.empty())
        text += '\n';
    return text;
}

// The same tokens, comments and tree: nothing but blanks changed.
bool sameProgram(const Parsed &before, const Parsed &after) {
    if (before.items.size() != after.items.size())
        return false;
    for (size_t i = 0; i < before.items.size(); ++i)
        if (before.items[i].token.kind != after.items[i].token.kind ||
            before.items[i].text != after.items[i].text)
            return false;
    std::vector<const frontend::SyntaxNode *> left = frontend::collectNodes(*before.tree.root);
    std::vector<const frontend::SyntaxNode *> right = frontend::collectNodes(*after.tree.root);
    if (left.size() != right.size())
        return false;
    for (size_t i = 0; i < left.size(); ++i)
        if (left[i]->kind != right[i]->kind || left[i]->text != right[i]->text ||
            left[i]->children.size() != right[i]->children.size())
            return false;
    return true;
}

} // namespace

FormatResult formatSource(std::string_view bytes, const std::string &name) {
    FormatResult result;
    bool marked = bytes.starts_with(kByteOrderMark);
    std::string source = unixLineEnds(bytes.substr(marked ? kByteOrderMark.size() : 0));
    Parsed parsed = parse(source, name);
    if (!parsed.error.empty()) {
        result.error = parsed.error;
        return result;
    }
    Requests requests(parsed.items.size());
    std::vector<Placed> placed = layOut(parsed.items, requests);
    while (splitLongLines(parsed.items, placed, requests))
        placed = layOut(parsed.items, requests);
    std::string text = write(parsed.items, placed);
    if (compilerMutation() == 1236 && !text.empty()) // mutation 1236: the last token is lost
        text.erase(text.find_last_not_of(" \n"), 1);
    Parsed again = parse(text, name);
    if (!again.error.empty() || !sameProgram(parsed, again)) {
        result.error = name + ": error: the formatter would change the program; the file is left "
                              "as it is (this is a bug in saqut)\n";
        return result;
    }
    result.ok = true;
    result.text = (marked ? std::string(kByteOrderMark) : std::string()) + text;
    return result;
}

} // namespace saqut::format

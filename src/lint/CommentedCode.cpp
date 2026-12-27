// `commented-code`: at least two comment lines that are saQut statements or declarations. A block
// of comments is judged whole, so that an example inside a description is left alone; `///` and
// `/**` are documentation and never looked at.
#include "frontend/Diagnostic.h"
#include "frontend/Lexer.h"
#include "frontend/Parser.h"
#include "lint/Lint.h"
#include "support/CompilerMutation.h"

namespace saqut::lint {

namespace {

using frontend::Token;
using frontend::TokenKind;

struct CommentLine {
    size_t offset = 0;
    size_t line = 0;
    std::string text;
};

std::string_view trimmed(std::string_view text) {
    size_t begin = text.find_first_not_of(" \t\r");
    size_t end = text.find_last_not_of(" \t\r");
    return begin == std::string_view::npos ? std::string_view()
                                           : text.substr(begin, end - begin + 1);
}

// The end of a line of code; a sentence does not end like this.
bool endsLikeCode(std::string_view line) {
    size_t comment = line.find("//");
    if (comment != std::string_view::npos)
        line = trimmed(line.substr(0, comment));
    return !line.empty() && std::string_view(";{}").find(line.back()) != std::string_view::npos;
}

bool parses(const std::string &text) {
    frontend::SourceFile source("comment", text);
    frontend::DiagnosticSink sink;
    frontend::parseScript(source, sink);
    return sink.errorCount() == 0;
}

void judge(LintFile &file, const std::vector<CommentLine> &block) {
    std::string code;
    size_t lines = 0;
    for (const CommentLine &comment : block) {
        std::string_view line = trimmed(comment.text);
        if (line.empty())
            continue;
        // mutation 1289: a line of prose does not clear the block
        if (!endsLikeCode(line) && compilerMutation() != 1289)
            return;
        ++lines;
        code += std::string(line) + "\n";
    }
    // mutation 1371: one line is enough
    if (lines < (compilerMutation() == 1371 ? 1 : 2) || !parses(code))
        return;
    file.report(block.front().offset, "commented-code",
                std::to_string(lines) + " lines of commented out code; delete them");
}

// The lines of one comment token: `// x`, or the inside of `/* ... */`.
std::vector<CommentLine> linesOf(const LintFile &file, const Token &token) {
    std::string_view text = token.text;
    size_t offset = token.span.begin;
    size_t line = file.source.lineColumn(offset).line;
    if (token.kind == TokenKind::LineComment)
        return {{offset, line, std::string(text.substr(2))}};
    text = text.substr(2, text.size() >= 4 ? text.size() - 4 : 0);
    std::vector<CommentLine> lines;
    for (size_t start = 0; start <= text.size(); ++line) {
        size_t end = std::min(text.find('\n', start), text.size());
        std::string_view one = trimmed(text.substr(start, end - start));
        if (one.starts_with("*"))
            one.remove_prefix(1);
        lines.push_back({offset, line, std::string(one)});
        start = end + 1;
    }
    return lines;
}

} // namespace

void checkCommentedCode(LintFile &file) {
    frontend::DiagnosticSink sink;
    std::vector<CommentLine> block;
    size_t previousLine = 0;
    bool alone = true; // nothing but blanks since the start of the line
    auto close = [&] {
        if (!block.empty())
            judge(file, block);
        block.clear();
    };
    for (const Token &token : frontend::lexAll(file.source, sink)) {
        if (token.kind == TokenKind::Whitespace) {
            alone = alone || token.text.find('\n') != std::string_view::npos;
            continue;
        }
        if (token.kind != TokenKind::LineComment && token.kind != TokenKind::BlockComment) {
            alone = false;
            close();
            continue;
        }
        bool documentation = token.documentation || token.text.starts_with("/**");
        // mutation 1372: documentation comments are judged like the others
        if (!alone || (documentation && compilerMutation() != 1372)) {
            close();
            alone = false;
            continue;
        }
        std::vector<CommentLine> lines = linesOf(file, token);
        if (!block.empty() && lines.front().line != previousLine + 1)
            close();
        previousLine = lines.back().line;
        block.insert(block.end(), lines.begin(), lines.end());
        alone = false;
    }
    close();
}

} // namespace saqut::lint

// `textDocument/foldingRange`, from the tokens alone so that a broken file folds too: bracket
// pairs, block comments, runs of `//` lines and runs of `import`s.
#include "frontend/Lexer.h"
#include "language/FeatureSupport.h"
#include "language/Features.h"

#include <set>

namespace saqut::language {

namespace json = llvm::json;
using frontend::Token;
using frontend::TokenKind;

namespace {

class Folds {
  public:
    explicit Folds(std::string_view text) : lines_(text) {}

    uint32_t lineOf(size_t offset) const { return lines_.positionAt(offset).line; }

    void add(uint32_t first, uint32_t last, const char *kind = nullptr) {
        if (last <= first || !starts_.insert(first).second)
            return;
        json::Object range{{"startLine", first}, {"endLine", last}};
        if (kind)
            range["kind"] = kind;
        result.push_back(std::move(range));
    }

    json::Array result;

  private:
    LineIndex lines_;
    std::set<uint32_t> starts_;
};

// A run of lines that each begin with the same thing.
struct Run {
    uint32_t first = 0, last = 0;
    bool open = false;

    void extend(Folds &folds, uint32_t line, uint32_t end, const char *kind) {
        if (open && line <= last + 1) {
            last = end;
            return;
        }
        close(folds, kind);
        first = line;
        last = end;
        open = true;
    }

    void close(Folds &folds, const char *kind) {
        if (open)
            folds.add(first, last, kind);
        open = false;
    }
};

} // namespace

json::Value foldingRanges(FeatureContext &context, const json::Object &params) {
    Document *document = context.documents.find(uriOfRequest(params));
    if (!document)
        return nullptr;
    frontend::DiagnosticSink sink;
    frontend::SourceFile file = frontend::SourceFile::load(document->path, document->text, sink);
    std::vector<Token> tokens = frontend::lexAll(file, sink);
    Folds folds(file.text());
    std::vector<std::pair<TokenKind, uint32_t>> open;
    Run comments, imports;
    bool lineStart = true;
    bool inImport = false;
    uint32_t importLine = 0;
    for (const Token &token : tokens) {
        if (token.kind == TokenKind::Whitespace) {
            if (token.text.find_first_of("\r\n") != std::string_view::npos)
                lineStart = true;
            continue;
        }
        uint32_t line = folds.lineOf(token.span.begin);
        if (token.kind == TokenKind::LineComment) {
            if (lineStart)
                comments.extend(folds, line, line, "comment");
            lineStart = false;
            continue;
        }
        if (token.kind == TokenKind::BlockComment) {
            folds.add(line, folds.lineOf(token.span.end), "comment");
            lineStart = false;
            continue;
        }
        lineStart = false;
        switch (token.kind) {
        case TokenKind::Import:
            inImport = true;
            importLine = line;
            break;
        case TokenKind::Semicolon:
            if (inImport)
                imports.extend(folds, importLine, line, "imports");
            inImport = false;
            break;
        case TokenKind::LeftBrace:
        case TokenKind::LeftParen:
        case TokenKind::LeftBracket:
            open.push_back({token.kind, line});
            break;
        case TokenKind::RightBrace:
        case TokenKind::RightParen:
        case TokenKind::RightBracket: {
            TokenKind wanted = token.kind == TokenKind::RightBrace   ? TokenKind::LeftBrace
                               : token.kind == TokenKind::RightParen ? TokenKind::LeftParen
                                                                     : TokenKind::LeftBracket;
            // what was left open in a broken file is dropped
            size_t at = open.size();
            while (at > 0 && open[at - 1].first != wanted)
                --at;
            if (at == 0)
                break;
            uint32_t first = open[at - 1].second;
            open.resize(at - 1);
            if (line > first + 1) // the closing bracket stays visible
                folds.add(first, line - 1);
            break;
        }
        default:
            break;
        }
    }
    comments.close(folds, "comment");
    imports.close(folds, "imports");
    return std::move(folds.result);
}

} // namespace saqut::language

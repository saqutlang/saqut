// The program `saqut exec "text"` stands for, built on syntax trees: the statements of the text
// become the body of a function that returns a Result (so `?` works at the top), which `main`
// calls. Without a `return` the value of the last statement is printed.
#pragma once

#include "compiler/Types.h"
#include "frontend/Diagnostic.h"
#include "frontend/Parser.h"

#include <memory>
#include <string>

namespace saqut::driver {

class ExecProgram {
  public:
    // Parses the text. What is wrong with it is in `sink`.
    ExecProgram(const std::string &text, frontend::DiagnosticSink &sink);

    // The last statement whose value may be printed; null when nothing is to be printed. Its type
    // is known only after a check of the program as written.
    const frontend::SyntaxNode *value() const { return value_; }
    // Replaces the last statement by the one that prints its value of type `type`.
    void printValue(compiler::Ty type);

    // The entry module; the object keeps the text of the surrounding code alive.
    std::unique_ptr<frontend::SourceFile> takeFile() { return std::move(file_); }
    std::unique_ptr<frontend::SyntaxTree> takeTree() { return std::move(tree_); }

  private:
    void surround(bool returnsCode, frontend::DiagnosticSink &sink);
    frontend::SyntaxNode *node(frontend::NodeKind kind, std::string_view text,
                               std::initializer_list<const frontend::SyntaxNode *> children);
    const frontend::SyntaxNode *typeNode(compiler::Ty type);
    const frontend::SyntaxNode *print(const frontend::SyntaxNode *value);
    void printOptional(const frontend::SyntaxNode *value, compiler::Ty type);
    // An array of literals has no type of its own: it goes into a variable that does.
    void declareLiteralArray();

    std::unique_ptr<frontend::SourceFile> file_;
    std::unique_ptr<frontend::SourceFile> surroundingFile_;
    std::unique_ptr<frontend::SyntaxTree> surroundingTree_;
    std::unique_ptr<frontend::SyntaxTree> tree_;
    std::vector<const frontend::SyntaxNode *> *body_ = nullptr; // of the function around the text
    const frontend::SyntaxNode *value_ = nullptr;
    size_t valueAt_ = 0;        // its place in body_
    frontend::SourceSpan span_; // of the nodes the text did not write
};

} // namespace saqut::driver

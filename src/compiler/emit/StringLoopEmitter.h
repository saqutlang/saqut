// for-each over a string (DECISIONS.md K-76, K-77) and the UTF-8 step. `uint` gives code points,
// `byte` in `s.bytes()` bytes, `string` one-letter strings. A string cannot change, so there is no
// length check; the reads need no bounds check (K-77): the loop keeps 0 <= i < byteLength and looks
// at most one byte further, into the zero tail of the string. Its rounds are the letters `length`
// counts and `at` gives (runtime/letters.h), in invalid UTF-8 too.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CellEmitter;
class ExpressionEmitter;
class ExternEmitter;
class FlowEmitter;
class LocalEmitter;
class ScopeEmitter;
class StatementEmitter;
class StringEmitter;
class TypeEmitter;

class StringLoopEmitter {
  public:
    StringLoopEmitter(EmitterContext &context, CellEmitter &cells, ExpressionEmitter &expressions,
                      ExternEmitter &externs, FlowEmitter &flow, LocalEmitter &locals,
                      ScopeEmitter &scopes, StatementEmitter &statements, StringEmitter &strings,
                      TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), cells_(cells), expressions_(expressions), externs_(externs),
          flow_(flow), locals_(locals), scopes_(scopes), statements_(statements), strings_(strings),
          types_(types) {}
    void emitStringForEach(const frontend::SyntaxNode &node);

  private:
    // Sets `everyByteStarts` when the text has as many letters as bytes; when it does not, `length`
    // becomes where the rounds stop.
    void emitLoopEntry(hir::Value *text, hir::Var *length, hir::Var *everyByteStarts);
    void emitLetter(hir::Value *text, hir::Var *index, hir::Var *everyByteStarts, hir::Var *width,
                    hir::Var *current);
    void emitWellFormed(hir::Value *text, hir::Var *index, hir::Var *width, hir::Var *current,
                        hir::Block *other, hir::Block *done);
    hir::Value *byteBehind(hir::Value *text, hir::Var *index, int offset);
    hir::Value *isContinuationByte(hir::Value *byte);

    void emitRound(const frontend::SyntaxNode &node, Ty element, hir::Value *item,
                   Own itemOwnership);

    hir::Var *holdText(const frontend::SyntaxNode &source);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    CellEmitter &cells_;
    ExpressionEmitter &expressions_;
    ExternEmitter &externs_;
    FlowEmitter &flow_;
    LocalEmitter &locals_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    StringEmitter &strings_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

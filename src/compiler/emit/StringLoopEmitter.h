// for-each over a string (DECISIONS.md K-76, K-77) and the UTF-8 step. `uint` gives code points,
// `byte` in `s.bytes()` bytes, `string` one-letter strings. A string cannot change, so there is no
// length check; the reads need no bounds check (K-77): the loop keeps 0 <= i < byteLength, and a
// lead byte without all its continuation bytes still reads inside the block because every string
// carries a zero tail (docs/heavyir-lowering.md "String padding").
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CellEmitter;
class ExpressionEmitter;
class FlowEmitter;
class LocalEmitter;
class ScopeEmitter;
class StatementEmitter;
class StringEmitter;
class TypeEmitter;

class StringLoopEmitter {
  public:
    StringLoopEmitter(EmitterContext &context, CellEmitter &cells, ExpressionEmitter &expressions,
                      FlowEmitter &flow, LocalEmitter &locals, ScopeEmitter &scopes,
                      StatementEmitter &statements, StringEmitter &strings, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), cells_(cells), expressions_(expressions), flow_(flow),
          locals_(locals), scopes_(scopes), statements_(statements), strings_(strings),
          types_(types) {}
    void emitStringForEach(const frontend::SyntaxNode &node);

  private:
    void emitUtf8Decode(hir::Value *text, hir::Var *index, hir::Var *width, hir::Var *current);

    void emitRound(const frontend::SyntaxNode &node, Ty element, hir::Value *item,
                   Own itemOwnership);

    void emitLongSequences(hir::Value *text, hir::Var *index, hir::Var *width, hir::Var *current,
                           hir::Var *lead, hir::Block *three, hir::Block *four,
                           hir::Block *decoded);

    hir::Var *holdText(const frontend::SyntaxNode &source);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    CellEmitter &cells_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    LocalEmitter &locals_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    StringEmitter &strings_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

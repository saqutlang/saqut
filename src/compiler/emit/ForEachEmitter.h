// `for-each` over an array or a channel.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CallSiteEmitter;
class CellEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FlowEmitter;
class FunctionDeclarations;
class LocalEmitter;
class OptionalEmitter;
class ScopeEmitter;
class StatementEmitter;
class StringLoopEmitter;
class TypeEmitter;

class ForEachEmitter {
  public:
    ForEachEmitter(EmitterContext &context, CallSiteEmitter &callSites, CellEmitter &cells,
                   CountingEmitter &counting, ExpressionEmitter &expressions, FlowEmitter &flow,
                   FunctionDeclarations &functions, LocalEmitter &locals,
                   OptionalEmitter &optionals, ScopeEmitter &scopes, StatementEmitter &statements,
                   StringLoopEmitter &stringLoops, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), callSites_(callSites), cells_(cells), counting_(counting),
          expressions_(expressions), flow_(flow), functions_(functions), locals_(locals),
          optionals_(optionals), scopes_(scopes), statements_(statements),
          stringLoops_(stringLoops), types_(types) {}
    void emitForEach(const frontend::SyntaxNode &node);

  private:
    void emitChannelForEach(const frontend::SyntaxNode &node);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    CallSiteEmitter &callSites_;
    CellEmitter &cells_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    FunctionDeclarations &functions_;
    LocalEmitter &locals_;
    OptionalEmitter &optionals_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    StringLoopEmitter &stringLoops_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

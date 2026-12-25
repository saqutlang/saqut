// `for-each` over an array or a channel.
// `for (x in channel)` calls `receive` until it gives null.
#pragma once

#include "compiler/emit/EmitterContext.h"
#include "compiler/emit/FlowEmitter.h"

namespace saqut::compiler::emit {

class CallSiteEmitter;
class CellEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FunctionDeclarations;
class LocalEmitter;
class ObjectEmitter;
class OptionalEmitter;
class ScopeEmitter;
class StatementEmitter;
class StringLoopEmitter;
class TypeEmitter;

class ForEachEmitter {
  public:
    ForEachEmitter(EmitterContext &context, CallSiteEmitter &callSites, CellEmitter &cells,
                   CountingEmitter &counting, ExpressionEmitter &expressions, FlowEmitter &flow,
                   FunctionDeclarations &functions, LocalEmitter &locals, ObjectEmitter &objects,
                   OptionalEmitter &optionals, ScopeEmitter &scopes, StatementEmitter &statements,
                   StringLoopEmitter &stringLoops, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), callSites_(callSites), cells_(cells), counting_(counting),
          expressions_(expressions), flow_(flow), functions_(functions), locals_(locals),
          objects_(objects), optionals_(optionals), scopes_(scopes), statements_(statements),
          stringLoops_(stringLoops), types_(types) {}
    void emitForEach(const frontend::SyntaxNode &node);

  private:
    void emitChannelForEach(const frontend::SyntaxNode &node);
    void emitClassForEach(const frontend::SyntaxNode &node);
    hir::Var *holdObject(Val value, Ty declaredType, const char *name);
    void declareWalked(const frontend::SyntaxNode &binding, const MethodInfo &method,
                       hir::Var *walker, Ty walkerType);

    void checkRound(const frontend::SyntaxNode &node, Ty arrayType, hir::Var *array,
                    hir::Var *length, hir::Var *index, const FlowEmitter::Chunks &chunks,
                    hir::Block *body, hir::Block *end, hir::Block *condition, hir::Block *changed,
                    hir::Block *check);
    void emitRound(const frontend::SyntaxNode &node, Ty arrayType, hir::Var *array,
                   hir::Var *index);

    hir::Var *holdSequence(const frontend::SyntaxNode &source, Ty arrayType);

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
    ObjectEmitter &objects_;
    OptionalEmitter &optionals_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    StringLoopEmitter &stringLoops_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

// What crosses a thread boundary (DECISIONS.md K-120, K-121): `copy x` is a runtime deep copy of
// the object graph; a moved value is checked to be unreferenced elsewhere, then the local is
// emptied. The backend knows no threads or channels.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CallSiteEmitter;
class CellEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FlowEmitter;
class HandleEmitter;
class OptionalEmitter;
class ScopeEmitter;
class TypeEmitter;

class TransferEmitter {
  public:
    TransferEmitter(EmitterContext &context, CallSiteEmitter &callSites, CellEmitter &cells,
                    CountingEmitter &counting, ExpressionEmitter &expressions, FlowEmitter &flow,
                    HandleEmitter &handles, OptionalEmitter &optionals, ScopeEmitter &scopes,
                    TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), callSites_(callSites), cells_(cells), counting_(counting),
          expressions_(expressions), flow_(flow), handles_(handles), optionals_(optionals),
          scopes_(scopes), types_(types) {}
    Val emitCopy(const frontend::SyntaxNode &node);
    // Handles (HirEmitterHandle.cpp)
    // Every obj and array type reachable from a `share`d value of `type` (ADR-9/5)
    void markShareable(hir::Type *type, int depth = 0);
    void emitTransferCheck(const frontend::SyntaxNode &argument, const Val &value);
    bool isShareTransfer(const frontend::SyntaxNode &argument) const;
    void emptyMovedLocal(const frontend::SyntaxNode &argument);
    Val emitSend(const frontend::SyntaxNode &argument, const Val &channel, const Val &moved,
                 Val value);
    void holdOperand(const frontend::SyntaxNode &argument, Val &value);
    void releaseDeadLocals(const frontend::SyntaxNode &call,
                           const std::vector<const frontend::SyntaxNode *> &arguments);
    Val checkedCapacity(const frontend::SyntaxNode &node, const Val &capacity);

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    CallSiteEmitter &callSites_;
    CellEmitter &cells_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    HandleEmitter &handles_;
    OptionalEmitter &optionals_;
    ScopeEmitter &scopes_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

// How the parameters of a body are bound, and the owned constructor parameters on both sides of
// the call (DECISIONS.md K-39, K-111).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CellEmitter;
class CountingEmitter;
class LocalEmitter;

class ParameterEmitter {
  public:
    ParameterEmitter(EmitterContext &context, CellEmitter &cells, CountingEmitter &counting,
                     LocalEmitter &locals)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), cells_(cells), counting_(counting), locals_(locals) {}
    void bindParameter(const FunctionInfo &info, size_t index, hir::Value *parameter);
    void releaseUnmovedParameters();
    void releaseArgumentsAfterInit(const hir::Function *init, const std::vector<Val> &arguments);

  private:
    void bindOwnedParameter(const FunctionInfo &info, size_t index, hir::Param *parameter);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    CellEmitter &cells_;
    CountingEmitter &counting_;
    LocalEmitter &locals_;
};

} // namespace saqut::compiler::emit

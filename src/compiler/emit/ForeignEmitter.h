// The `extern` blocks: the pointer of every C function (a global, filled before `main`) and the
// calls through it (runtime/foreign_call.cpp). No code depends on the signature but the list of
// values handed over.
#pragma once

#include "compiler/emit/EmitterContext.h"

#include <unordered_map>

namespace saqut::compiler::emit {

class CellEmitter;
class LambdaEmitter;
class LocalEmitter;
class ScopeEmitter;
class TypeEmitter;

class ForeignEmitter {
  public:
    ForeignEmitter(EmitterContext &context, CellEmitter &cells, LambdaEmitter &lambdas,
                   LocalEmitter &locals, ScopeEmitter &scopes, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder), cells_(cells),
          lambdas_(lambdas), locals_(locals), scopes_(scopes), types_(types) {}
    // The globals and the function that loads the libraries; nothing without `extern` blocks.
    void emitLoader();
    hir::Function *loader() const { return loader_; }
    // `arguments` are the converted operands, in the order of the parameters.
    Val emitCall(const frontend::SyntaxNode &node, const FunctionInfo &target,
                 const std::vector<const frontend::SyntaxNode *> &argumentNodes,
                 const std::vector<Val> &arguments);

  private:
    hir::Value *number(int64_t value);
    hir::Value *word(const Val &value);
    void handOver(int index, const ForeignSignature::Parameter &parameter, const Val &value);
    Val call(const FunctionInfo &target, size_t count);
    void writeBack(int index, const ForeignSignature::Parameter &parameter,
                   const frontend::SyntaxNode &argument);
    Val fromWord(hir::Value *bits, Ty type);
    hir::Instruction *runtime(hir::Type *result, const std::string &symbol,
                              const std::vector<hir::Value *> &arguments);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    CellEmitter &cells_;
    LambdaEmitter &lambdas_;
    LocalEmitter &locals_;
    ScopeEmitter &scopes_;
    TypeEmitter &types_;
    hir::Function *loader_ = nullptr;
    std::unordered_map<const FunctionInfo *, hir::GlobalVariable *> pointers_;
};

} // namespace saqut::compiler::emit

// `spawn f(a, b)` packs the values into an obj, hands its reference to a new green thread as an
// i64 (ref_bits), and a thunk there calls `f` and releases it (DECISIONS.md K-120, K-121).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ConversionEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FunctionDeclarations;
class TransferEmitter;
class TypeEmitter;

class SpawnEmitter {
  public:
    SpawnEmitter(EmitterContext &context, ConversionEmitter &conversions, CountingEmitter &counting,
                 ExpressionEmitter &expressions, FunctionDeclarations &functions,
                 TransferEmitter &transfers, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          counter_(context.counter), roots_(context.roots), conversions_(conversions),
          counting_(counting), expressions_(expressions), functions_(functions),
          transfers_(transfers), types_(types) {}
    void emitSpawn(const frontend::SyntaxNode &node);
    void emitSpawnThunks();

  private:
    struct SpawnThunk {
        hir::Function *function = nullptr; // (i64 argument) -> void
        hir::TypeDef *arguments =
            nullptr; // obj with one field per parameter, null without parameters
        hir::Function *callee = nullptr;
    };
    std::vector<Ty> crossBoundary(const frontend::SyntaxNode &node, const FunctionInfo &target,
                                  const TypeBindings &callBindings,
                                  const std::vector<const frontend::SyntaxNode *> &nodes,
                                  std::vector<Val> &arguments);
    SpawnThunk declareThunk(FunctionInfo &target, const TypeBindings &callBindings);
    hir::Value *packArguments(SpawnThunk &thunk, const std::string &number,
                              const std::vector<Ty> &types, const std::vector<Val> &arguments);
    std::string birthSite(const frontend::SyntaxNode &node);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    unsigned &counter_;
    PanicRoots &roots_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FunctionDeclarations &functions_;
    TransferEmitter &transfers_;
    TypeEmitter &types_;
    std::vector<SpawnThunk> thunks_;
    const frontend::SyntaxNode *firstSpawn_ = nullptr; // of mutation 230
};

} // namespace saqut::compiler::emit

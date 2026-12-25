// The `extern` blocks: the pointer of every C function (a global, filled before `main`) and the
// calls through it (runtime/foreign_call.cpp). No code depends on the signature but the list of
// values handed over.
#pragma once

#include "compiler/emit/EmitterContext.h"

#include <unordered_map>

namespace saqut::compiler::emit {

class CellEmitter;
class ConversionEmitter;
class CountingEmitter;
class ErrorEmitter;
class FunctionDeclarations;
class LambdaEmitter;
class LocalEmitter;
class ScopeEmitter;
class TypeEmitter;

class ForeignEmitter {
  public:
    ForeignEmitter(EmitterContext &context, CellEmitter &cells, ConversionEmitter &conversions,
                   CountingEmitter &counting, ErrorEmitter &errors, FunctionDeclarations &functions,
                   LambdaEmitter &lambdas, LocalEmitter &locals, ScopeEmitter &scopes,
                   TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder), cells_(cells),
          conversions_(conversions), counting_(counting), errors_(errors), functions_(functions),
          lambdas_(lambdas), locals_(locals), scopes_(scopes), types_(types) {}
    // The globals and the function that loads the libraries; nothing without `extern` blocks.
    void emitLoader();
    hir::Function *loader() const { return loader_; }
    // `arguments` are the converted operands, in the order of the parameters.
    Val emitCall(const frontend::SyntaxNode &node, const FunctionInfo &target,
                 const std::vector<const frontend::SyntaxNode *> &argumentNodes,
                 const std::vector<Val> &arguments);

    // `name.load()`: a `Result<void>`.
    Val emitLoad(const frontend::SyntaxNode &node);
    // `handle.close()`.
    void emitClose(const frontend::SyntaxNode &node, const Val &handle);

  private:
    // Per `handle` type: what the runtime calls at a panic, and what makes a value of a pointer.
    void emitHandleHelpers();
    // The pointers of a block; `optional` ones are filled by a function of their own.
    void declarePointers(const TypedProgram::ExternLibrary &library);
    void emitBlockOpening(const TypedProgram::ExternLibrary &library, const char *open);
    hir::Function *emitOptionalLoader(size_t index);
    void emitCloserThunk(const StructInfo &handle);
    void emitMaker(const StructInfo &handle);
    Val makeHandle(int32_t type, hir::Value *pointer, bool optional, Ty resultType, int flags);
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
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ErrorEmitter &errors_;
    FunctionDeclarations &functions_;
    LambdaEmitter &lambdas_;
    LocalEmitter &locals_;
    ScopeEmitter &scopes_;
    TypeEmitter &types_;
    hir::Function *loader_ = nullptr;
    std::vector<hir::Function *> makers_;  // by handle type
    std::vector<hir::Function *> closers_; // by handle type; null without a closer
    std::unordered_map<size_t, hir::Function *> optionalLoaders_; // by library
    // the failure functions of `load()` calls, emitted after the bodies
    std::vector<std::pair<hir::Function *, const frontend::SyntaxNode *>> loadResults_;

  public:
    void emitLoadResults();

  private:
    std::unordered_map<const FunctionInfo *, hir::GlobalVariable *> pointers_;
    std::unordered_map<const FunctionInfo *, hir::GlobalVariable *> frees_; // of `frees f`
};

} // namespace saqut::compiler::emit

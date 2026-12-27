// The `extern` blocks: the pointer of every C function (a global, filled before `main`) and the
// calls through it (runtime/foreign_call.cpp). No code depends on the signature but the list of
// values handed over.
#pragma once

#include "compiler/emit/EmitterContext.h"
#include "compiler/emit/LocalEmitter.h"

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
    bool isLeftOut(const StructInfo &handle) const;
    // The pointers of a block; `optional` ones are filled by a function of their own.
    void declarePointers(const TypedProgram::ExternLibrary &library);
    void emitBlockOpening(const TypedProgram::ExternLibrary &library);
    // Looks up the functions of the block and tells the runtime their names.
    void emitBlockSymbols(const TypedProgram::ExternLibrary &library);
    // The address of the function, or of its `frees` function; 0 while it is not loaded.
    hir::Value *addressOf(const FunctionInfo &function, bool frees);
    hir::Function *emitOptionalLoader(size_t index);
    void emitCloserThunk(const StructInfo &handle);
    void emitMaker(const StructInfo &handle);
    // What a call gave that may not be NULL. It is looked at only once every handle of the call
    // is owned, so that a panic closes them (K-173/5).
    struct Required {
        hir::Value *value; // the number of a handle, the bits of a copied text or a C address
        bool text;
        int flags;
        std::string field = {}; // of a struct: the field that holds the text
    };
    // `required`: null where NULL is allowed.
    Val makeHandle(int32_t type, hir::Value *pointer, Ty resultType, int flags,
                   std::vector<Required> *required);
    void require(const std::vector<Required> &required);
    // The `struct`s of `extern` blocks, field by field; nested structs lie at their offsets. No
    // control flow: the runtime functions do nothing for a NULL struct.
    void packStruct(const StructInfo &info, hir::Value *object, hir::Value *address,
                    uint32_t start);
    Val unpackStruct(const StructInfo &info, hir::Value *address, uint32_t start,
                     std::vector<Required> &required);
    // A struct parameter: the memory C is given.
    void handOverStruct(int index, const ForeignSignature::Parameter &parameter, const Val &value);
    // What lies at `address`, which is 0 for NULL: `resultType` is `S` or `opt<S>`.
    Val structAt(hir::Value *address, Ty resultType, std::vector<Required> &required);
    hir::Value *number(int64_t value);
    hir::Value *word(const Val &value);
    void handOver(int index, const ForeignSignature::Parameter &parameter, const Val &value);
    Val call(const FunctionInfo &target, size_t count, std::vector<Required> &required);
    // What C wrote into the `out` parameter `index`, and the variable it goes to.
    Val written(int index, const ForeignSignature::Parameter &parameter, const Binding &binding,
                std::vector<Required> &required);
    void store(const Binding &binding, const Val &value);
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
    // Of an `optional` block, which any thread may load while others call: the number of the block
    // and of the function among its symbols. The runtime holds these addresses, not a global.
    struct Optional {
        int32_t block = 0;
        int32_t symbol = 0;
        int32_t frees = -1;
    };
    std::unordered_map<const FunctionInfo *, Optional> optional_;
};

} // namespace saqut::compiler::emit

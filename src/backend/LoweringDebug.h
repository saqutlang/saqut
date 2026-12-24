// DWARF: the debug types of the module and the scope of the function being translated.
#pragma once

#include "backend/Lowering.h"
#include "backend/LoweringContext.h"
#include <llvm/IR/DIBuilder.h>
#include <memory>
#include <vector>

namespace saqut::backend::lowering {

// LightIR types and the LightIR debug type model -> DWARF types
class DebugTypes {
  public:
    DebugTypes(const LoweringContext &context, llvm::DIBuilder &builder,
               llvm::DINamespace *const &ns, const std::vector<llvm::DIFile *> &files,
               llvm::DIFile *const &functionFile)
        : out_(context.out), types_(context.types), dib_(&builder), namespace_(ns), files_(files),
          functionFile_(functionFile) {}

    // the LightIR debug type model (what the upper layer described)
    llvm::DIType *diOf(const lir::DIType *t);
    // derived from a LightIR type
    llvm::DIType *diTy(const lir::Type *t);

  private:
    llvm::DIType *basicType(const lir::DIType *t);
    llvm::DIType *compositeType(const lir::DIType *t);
    std::vector<llvm::Metadata *> compositeMembers(const lir::DIType *t, llvm::DICompositeType *tmp,
                                                   llvm::StructType *st);
    llvm::DIType *arrayType(const lir::Type *t);
    llvm::DIType *structType(const lir::Type *t);

    llvm::Module &out_;
    TypeMapper &types_;
    llvm::DIBuilder *dib_;
    llvm::DINamespace *const &namespace_; // all saQut types live in this namespace
    const std::vector<llvm::DIFile *> &files_;
    llvm::DIFile *const &functionFile_;
    std::unordered_map<const lir::Type *, llvm::DIType *> diTypes_;
    std::unordered_map<const lir::DIType *, llvm::DIType *>
        diModel_; // LightIR debug types -> DWARF
};

class DebugInfo {
  public:
    // makes the compile unit; the module has at least one file
    DebugInfo(const LoweringContext &context, const lir::Module &source, const TargetAttrs &target);

    // the subprogram of a function and its named parameters
    void beginFunction(const lir::Function &f, llvm::Function *F, llvm::BasicBlock *entry);
    void declareLocal(const lir::Variable &v, llvm::AllocaInst *slot, llvm::BasicBlock *entry);
    void setLoc(const lir::SrcLoc &loc);
    void setNoStatement();
    // `bench --profile`: the instructions that follow are decimal arithmetic. They are shown to
    // the profiler as inlined from a function of that name; the code does not change.
    bool marksDecimal() const { return profile_; }
    // Joins and loop steps get no line, for the debugger's sake. `ir --why` wants a line there: a
    // loop whose branch has none is reported nowhere.
    bool unlinesJoins() const { return !forRemarks_; }
    void setDecimalLoc(const lir::SrcLoc &loc);
    void declareInstruction(const lir::Instruction &I, llvm::Value *address);
    void endFunction() { dib_->finalizeSubprogram(subprogram_); }
    void finalize() { dib_->finalize(); }

  private:
    llvm::DIFile *diFileFor(unsigned file);
    // Scope of a location: the subprogram if it is in the same file as the function, otherwise a
    // "lexical block file" attached to it
    llvm::DILocation *diLoc(const lir::SrcLoc &loc);
    llvm::DIType *argumentType(const lir::Function &f, size_t i);
    void describeParameters(const lir::Function &f, llvm::Function *F, llvm::BasicBlock *entry);

    llvm::LLVMContext &ctx_;
    llvm::Module &out_;
    llvm::IRBuilder<> &b_;
    const TargetAttrs &target_;
    std::unique_ptr<llvm::DIBuilder> dib_;
    std::unique_ptr<DebugTypes> types_;
    llvm::DINamespace *namespace_ = nullptr; // (the module name in the future)
    std::vector<llvm::DIFile *> files_;      // parallel to Module::files (0-based)
    llvm::DIFile *functionFile_ = nullptr;   // the function's file
    std::unordered_map<unsigned, llvm::DILexicalBlockFile *> lexFiles_; // other files' locations
    llvm::DISubprogram *subprogram_ = nullptr;
    llvm::DISubprogram *decimalSubprogram_ = nullptr;
    const bool lineTablesOnly_; // names and lines, no types and no variables
    const bool profile_;
    const bool forRemarks_;
    const lir::Function *current_ = nullptr;
};

} // namespace saqut::backend::lowering

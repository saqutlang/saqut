#include "backend/LoweringDebug.h"
#include <llvm/BinaryFormat/Dwarf.h>
#include <vector>

namespace saqut::backend::lowering {

using namespace saqut::lir;

DebugInfo::DebugInfo(const LoweringContext &context, const lir::Module &source,
                     const TargetAttrs &target)
    : ctx_(context.llvm), out_(context.out), b_(context.builder), target_(target),
      dib_(std::make_unique<llvm::DIBuilder>(context.out)), lineTablesOnly_(source.lineTablesOnly),
      profile_(source.profile), forRemarks_(source.linesForRemarks) {
    for (auto &path : source.files) {
        auto slash = path.find_last_of('/');
        std::string dir = slash == std::string::npos ? "." : path.substr(0, slash);
        std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        files_.push_back(dib_->createFile(name, dir));
    }
    namespace_ = dib_->createNameSpace(nullptr, "saqut", false);
    dib_->createCompileUnit(llvm::DISourceLanguageName(llvm::dwarf::DW_LANG_C), files_[0], "saqut",
                            target_.optimized, "", 0);
    out_.addModuleFlag(llvm::Module::Warning, "Debug Info Version", llvm::DEBUG_METADATA_VERSION);
    out_.addModuleFlag(llvm::Module::Warning, "Dwarf Version", 5);
    types_ = std::make_unique<DebugTypes>(context, *dib_, namespace_, files_, functionFile_);
}

llvm::DIFile *DebugInfo::diFileFor(unsigned file) {
    return file >= 1 && file <= files_.size() ? files_[file - 1] : files_[0];
}

// Scope of a location: the subprogram if it is in the same file as the function, otherwise a
// "lexical block file" attached to it
llvm::DILocation *DebugInfo::diLoc(const SrcLoc &loc) {
    if (!loc.valid())
        return llvm::DILocation::get(ctx_, current_->loc.line, 0, subprogram_);
    llvm::DIScope *scope = subprogram_;
    if (diFileFor(loc.file) != functionFile_) {
        auto &lb = lexFiles_[loc.file];
        if (!lb || lb->getScope() != subprogram_)
            lb = dib_->createLexicalBlockFile(subprogram_, diFileFor(loc.file));
        scope = lb;
    }
    return llvm::DILocation::get(ctx_, loc.line, loc.col, scope);
}

void DebugInfo::setLoc(const SrcLoc &loc) {
    if (!subprogram_)
        return;
    b_.SetCurrentDebugLocation(diLoc(loc));
}

void DebugInfo::setDecimalLoc(const SrcLoc &loc) {
    if (!subprogram_)
        return;
    if (!decimalSubprogram_) {
        llvm::DIFile *file = files_[0];
        decimalSubprogram_ = dib_->createFunction(
            file, "__saqut_decimal", "__saqut_decimal", file, 0,
            dib_->createSubroutineType(dib_->getOrCreateTypeArray({})), 0, llvm::DINode::FlagZero,
            llvm::DISubprogram::SPFlagDefinition | llvm::DISubprogram::SPFlagLocalToUnit);
        dib_->finalizeSubprogram(decimalSubprogram_);
    }
    b_.SetCurrentDebugLocation(llvm::DILocation::get(ctx_, 0, 0, decimalSubprogram_, diLoc(loc)));
}

void DebugInfo::beginFunction(const Function &f, llvm::Function *F, llvm::BasicBlock *entry) {
    current_ = &f;
    functionFile_ = diFileFor(f.loc.file);
    lexFiles_.clear();
    std::vector<llvm::Metadata *> sig;
    if (!lineTablesOnly_) {
        sig.push_back(f.dbgRet ? types_->diOf(f.dbgRet) : types_->diTy(f.retType));
        for (size_t i = 0; i < f.args.size(); ++i)
            sig.push_back(argumentType(f, i));
    }
    auto spFlags =
        llvm::DISubprogram::SPFlagDefinition |
        (target_.optimized ? llvm::DISubprogram::SPFlagOptimized : llvm::DISubprogram::SPFlagZero);
    if (f.linkage == Linkage::Internal)
        spFlags |= llvm::DISubprogram::SPFlagLocalToUnit;
    // name = visible name ("Panel.rect"), linkage name = the IR name; for a method the scope is the
    // owner class
    llvm::DIScope *scope =
        f.dbgOwner ? (llvm::DIScope *)types_->diOf(f.dbgOwner) : (llvm::DIScope *)functionFile_;
    subprogram_ = dib_->createFunction(scope, f.dbgName.empty() ? f.name : f.dbgName, f.name,
                                       functionFile_, f.loc.line,
                                       dib_->createSubroutineType(dib_->getOrCreateTypeArray(sig)),
                                       f.loc.line, llvm::DINode::FlagPrototyped, spFlags);
    F->setSubprogram(subprogram_);
    if (!lineTablesOnly_)
        describeParameters(f, F, entry);
}

// debug types: those the upper layer gave, otherwise derived from the LightIR type
llvm::DIType *DebugInfo::argumentType(const Function &f, size_t i) {
    llvm::DIType *t = i < f.dbgParams.size() && f.dbgParams[i] ? types_->diOf(f.dbgParams[i])
                                                               : types_->diTy(f.args[i]->type);
    if ((int)i == f.dbgSelf)
        t = dib_->createObjectPointerType(t, true); // like C++ 'this': artificial
    return t;
}

void DebugInfo::describeParameters(const Function &f, llvm::Function *F, llvm::BasicBlock *entry) {
    // named parameters: like Clang, written to a stack slot and bound with dbg.declare
    // (readable at every point at -O0; at -O1+ mem2reg removes the slot)
    llvm::IRBuilder<> pb(entry);
    for (size_t i = 0; i < f.args.size(); ++i)
        if (!f.args[i]->name.empty()) {
            auto flags = (int)i == f.dbgSelf
                             ? (llvm::DINode::FlagArtificial | llvm::DINode::FlagObjectPointer)
                             : llvm::DINode::FlagZero;
            auto *v =
                dib_->createParameterVariable(subprogram_, f.args[i]->name, i + 1, functionFile_,
                                              f.loc.line, argumentType(f, i), true, flags);
            auto *slot =
                pb.CreateAlloca(F->getArg(i)->getType(), nullptr, f.args[i]->name + ".addr");
            pb.CreateStore(F->getArg(i), slot);
            dib_->insertDeclare(slot, v, dib_->createExpression(),
                                llvm::DILocation::get(ctx_, f.loc.line, 0, subprogram_), entry);
        }
}

void DebugInfo::declareLocal(const Variable &v, llvm::AllocaInst *slot, llvm::BasicBlock *entry) {
    if (v.dbgArtificial || lineTablesOnly_) // artificial variables are never written to DWARF
        return;
    auto *dv = dib_->createAutoVariable(
        subprogram_, v.dbgName.empty() ? v.name : v.dbgName, diFileFor(v.loc.file),
        v.loc.valid() ? v.loc.line : current_->loc.line,
        v.dbgType ? types_->diOf(v.dbgType) : types_->diTy(v.type), true);
    dib_->insertDeclare(slot, dv, dib_->createExpression(), diLoc(v.loc), entry);
}

// The initial values belong to no statement (line 0): with the line of the declaration a
// debugger would take them for the body.
void DebugInfo::setNoStatement() {
    b_.SetCurrentDebugLocation(llvm::DILocation::get(ctx_, 0, 0, subprogram_));
}

// the `dbg.declare` instruction of LightIR
void DebugInfo::declareInstruction(const Instruction &I, llvm::Value *address) {
    if (lineTablesOnly_)
        return;
    auto *var = dib_->createAutoVariable(subprogram_, I.name, diFileFor(I.loc.file),
                                         I.loc.valid() ? I.loc.line : current_->loc.line,
                                         types_->diTy(I.auxType), true);
    dib_->insertDeclare(address, var, dib_->createExpression(), b_.getCurrentDebugLocation().get(),
                        b_.GetInsertBlock());
}

} // namespace saqut::backend::lowering

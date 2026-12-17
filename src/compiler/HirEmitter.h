// HIR generation (issue #312): turns a type-checked program into a HeavyIR module through the
// Builder (#310). RC follows docs/heavyir-ownership.md: strings are the only reference values of
// this milestone; every owned (+1) value is either moved into a variable/return value or released.
//
// Value model: an expression yields a Val {value, ownership}. Plain = no RC (numbers, bool);
// Borrowed = a reference somebody else owns (literal, parameter, local variable); Owned = a +1
// temporary (concat result, call result) that the consumer must release or move.
#pragma once

#include "compiler/CastRules.h"
#include "compiler/ProgramInfo.h"
#include "frontend/SourceFile.h"
#include "heavyir/Builder.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace saqut::compiler {

class HirEmitter {
  public:
    HirEmitter(const frontend::SourceFile &file, const TypedProgram &program, hir::Module &module);
    // Emits every function and the `main` wrapper; the caller runs hir::verify afterwards.
    void emit();

  private:
    enum class Own { Plain, Borrowed, Owned };
    struct Val {
        hir::Value *value = nullptr;
        Own own = Own::Plain;
        Ty type = Ty::Error;
    };
    struct Binding {
        hir::Value *value = nullptr; // a %parameter or a $variable
        Ty type = Ty::Error;
    };
    struct Scope {
        std::unordered_map<std::string, Binding> names;
        std::vector<hir::Var *> strings; // string locals declared here, in declaration order
    };
    struct Loop {
        hir::Block *breakTarget = nullptr;
        hir::Block *continueTarget = nullptr;
        size_t scopeDepth = 0; // scopes at or above this index die when the loop is left
    };
    struct LazyBlock { // a block that is only created when some branch really reaches it
        std::string name;
        hir::Block *block = nullptr;
    };

    // ---- HirEmitter.cpp: module level
    hir::Type *hirType(Ty type);
    hir::TypeDef *structDefinition(StructInfo *info);
    hir::Value *zeroValue(Ty type);
    void declareFunctions();
    void emitFunction(FunctionInfo &info);
    void emitMainWrapper();
    hir::Function *externFunction(const std::string &name, hir::Type *parameter);
    std::string uniqueName(const std::string &base);
    void locate(const frontend::SyntaxNode &node);

    // ---- HirEmitterRc.cpp: ownership helpers (the RC rules live here)
    void retainValue(const Val &value);
    void releaseValue(const Val &value);
    void releaseIfOwned(const Val &value);
    void
    releaseScopes(size_t fromDepth); // release string locals of scopes[fromDepth..] innermost first
    Val spill(const Val &value);
    hir::Var *aliasOf(Ty type, hir::Value *value, const std::string &name);
    void storeIntoVariable(hir::Var *variable, Val value, bool isDeclaration);
    void bindParameter(const FunctionInfo &info, size_t index, hir::Value *parameter);

    // ---- HirEmitterExpr.cpp
    Val emitExpression(const frontend::SyntaxNode &node);
    Val emitBinary(const frontend::SyntaxNode &node);
    Val emitLogical(const frontend::SyntaxNode &node);
    Val emitUnary(const frontend::SyntaxNode &node);
    Val emitCall(const frontend::SyntaxNode &node);
    Val applyBinary(const std::string &op, Ty operandType, const Val &left, const Val &right);
    std::vector<Val> emitOperands(const std::vector<const frontend::SyntaxNode *> &nodes);
    static bool mayBranch(const frontend::SyntaxNode &node);
    Ty typeOf(const frontend::SyntaxNode &node) const;

    // ---- HirEmitterCast.cpp: `as` (the rules are in CastRules.cpp)
    Val emitCast(const frontend::SyntaxNode &node);
    hir::Value *bitPattern(Ty from, hir::Value *value);
    hir::Value *wrapInteger(Ty from, Ty to, hir::Value *value);
    hir::Value *clampInteger(Ty from, Ty to, hir::Value *value);
    hir::Value *roundDouble(CastAction mode, Ty to, hir::Value *value);
    hir::Value *saturateToInteger(hir::Value *original, hir::Value *rounded, Ty to);

    // ---- HirEmitterStmt.cpp
    void emitStatement(const frontend::SyntaxNode &node);
    void emitBlock(const frontend::SyntaxNode &node, bool newScope);
    void emitDeclaration(const frontend::SyntaxNode &node);
    void emitAssignment(const frontend::SyntaxNode &node);
    void emitIf(const frontend::SyntaxNode &node);
    void emitWhile(const frontend::SyntaxNode &node);
    void emitFor(const frontend::SyntaxNode &node);
    void emitReturn(const frontend::SyntaxNode &node);
    void emitJump(bool isBreak);
    void pushScope() { scopes_.emplace_back(); }
    void popScope(); // releases the scope's string locals when control can still reach its end
    void startBlock(hir::Block *block);
    // Creates the block on first use (an unreferenced declared block would stay empty and fail
    // verification)
    hir::Block *useLazy(LazyBlock &lazy);
    const Binding *findBinding(const std::string &name) const;

    const frontend::SourceFile &file_;
    const TypedProgram &program_;
    hir::Module &module_;
    hir::Builder builder_;
    unsigned fileId_ = 0;
    FunctionInfo *info_ = nullptr;
    std::unordered_map<const FunctionInfo *, hir::Function *> hirFunctions_;
    std::unordered_map<const StructInfo *, hir::TypeDef *> structDefinitions_;
    std::vector<Scope> scopes_;
    std::vector<Loop> loops_;
    // owned copy of an assigned parameter -> its borrowed %parameter (only mutation 14 reads it)
    std::unordered_map<hir::Var *, hir::Value *> parameterCopies_;
    bool terminated_ = false; // the current block already has its terminator
    unsigned counter_ = 0;
};

} // namespace saqut::compiler

// Everything that is valid only while one HIR function is being emitted. Each body starts from a
// fresh value of this struct, so nothing of the previous function is seen.
#pragma once

#include "compiler/emit/EmitValues.h"
#include "frontend/SyntaxTree.h"

#include <unordered_set>

namespace saqut::compiler::emit {

struct FunctionState {
    FunctionInfo *info = nullptr;
    TypeBindings bindings;   // the type arguments of the body being emitted
    bool terminated = false; // the current block already has its terminator

    std::vector<Scope> scopes;
    std::vector<Loop> loops;
    std::vector<YieldTarget> yieldTargets;
    std::vector<hir::Var *> eachIndices; // the index variable of each open array for-each

    std::unordered_set<const hir::Var *> boxed; // $variables that are opt<T> slots
    // reference local -> its epoch stamp variable
    std::unordered_map<hir::Var *, hir::Var *> localStamps;
    // owned copy of an assigned parameter -> its borrowed %parameter (only mutation 14 reads it)
    std::unordered_map<hir::Var *, hir::Value *> parameterCopies;

    hir::Value *environment = nullptr;  // a lambda body: its stackref<environment>
    const LambdaShape *shape = nullptr; // a lambda body: its shape
    hir::Value *self = nullptr;         // a method body: the receiver (`this`)
    hir::Var *selfSlot = nullptr;       // a callback body: `this`, from its box
    int selfCapture = -1;               // a `defer` body: the environment field holding `this`

    // an init function
    const StructInfo *constructing = nullptr; // its class
    Ty constructingType;                      // ... with its type arguments
    std::vector<hir::Var *> fieldLocals;      // one local per field
    std::vector<bool> fieldWritten;           // ... which of them already hold a stored value
    // ... assignments at the body's top level
    std::unordered_set<const frontend::SyntaxNode *> topLevelAssignments;
    std::vector<OwnedParameter> constructorOwned; // ... the verdict for its parameters
    // owned %parameters of the init being emitted
    std::unordered_map<hir::Value *, MovableParameter> movableParameters;

    // The hidden call-site parameters of the std function being emitted (null elsewhere).
    hir::Value *siteFile = nullptr, *siteLine = nullptr, *siteColumn = nullptr;

    bool pollSuppressed = false; // loops of the current std body get no preemption poll (K-115)
    bool lockSetup = false;      // the values `lock` takes belong to its mutex block
    int lockDepth = 0;           // inside the body of a `lock` block
    std::unordered_set<const frontend::SyntaxNode *> readOnly; // reads that keep nothing
};

} // namespace saqut::compiler::emit

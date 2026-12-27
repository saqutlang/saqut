// The values the HIR emitter passes between its parts: what an expression yields, how a name is
// bound and the records of open scopes, loops and value forms. RC follows
// docs/heavyir-ownership.md.
//
// Value model: an expression yields a Val {value, ownership}. Plain = no RC (numbers, bool);
// Borrowed = a reference somebody else owns (literal, parameter, local variable); Owned = a +1
// temporary (concat result, call result) that the consumer must release or move. `fromContainer`:
// a borrowed value read out of an array element or a field; its owner can change it under us, so
// the rules 1 and 2 retain it around calls.
//
// Array/struct locals live in an `opt<T>` slot that starts as null (HIR demands an initial value
// and has no "empty array" constant; `uninit` cannot be declared in a branch or a loop, open
// question Q1). A declaration stores `opt_some` (the same pointer), a read is `opt_unwrap`.
#pragma once

#include "compiler/ProgramInfo.h"
#include "heavyir/Builder.h"

#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace saqut::compiler::emit {

enum class Own { Plain, Borrowed, Owned };

struct Val {
    hir::Value *value = nullptr;
    Own own = Own::Plain;
    Ty type = Ty::Error;
    bool fromContainer = false;
    bool fromField = false;    // the container is a struct (separate mutation hooks)
    hir::Var *stamp = nullptr; // a temporary borrow: the epoch stamp its release compares (K-109)
};

struct Binding {
    hir::Value *value = nullptr; // a %parameter or a $variable
    Ty type = Ty::Error;
    int capture = -1;  // in a lambda body: the index of the captured outer name (value is null)
    bool cell = false; // `value` holds the heap cell of a variable a callback captures
};

struct Local {
    hir::Var *variable = nullptr;
    Ty slotType; // the variable's type: T, or opt<T> for a boxed array/struct local
};

struct DeferredCall { // a `defer` reached in a scope (DECISIONS.md K-192)
    const frontend::SyntaxNode *node = nullptr;
    std::vector<Binding> captures; // as the names were bound where it is written
};

struct Scope {
    std::unordered_map<std::string, Binding> names;
    std::vector<DeferredCall> deferred; // in the order written
    std::vector<Local> references;      // reference locals declared here, in declaration order
    struct Unlock {                     // the scope of a `lock` block
        hir::Var *mutex = nullptr;
        Ty type = Ty::Error;
        std::string name;
        bool direct = false; // the lock variable's reference goes back to the mutex
        bool ownsMutex = false;
        std::string borrowedFrom; // the local whose reference of the mutex the block uses
    } unlock;
};
// A binding stays where it is while the list of scopes grows: `x = <value block>` relies on it.
static_assert(std::is_nothrow_move_constructible_v<Scope>);

struct Loop {
    hir::Block *breakTarget = nullptr;
    hir::Block *continueTarget = nullptr;
    size_t scopeDepth = 0;           // scopes at or above this index die when the loop is left
    bool continueIsBackEdge = false; // `continue` jumps straight back to the condition (while)
};

struct LazyBlock { // a block that is only created when some branch really reaches it
    std::string name;
    hir::Block *block = nullptr;
};

struct YieldTarget { // the value form a `yield` gives its value to (ChoiceEmitter.cpp)
    hir::Var *slot = nullptr;
    Ty type;             // the form's type (a loop: the array type)
    bool isLoop = false; // push into the array instead of leaving the branch
    LazyBlock *end = nullptr;
    size_t scopeDepth = 0; // scopes at or above this index die when the branch is left
};

struct OwnedParameter {
    bool owned = false;  // the init function takes this parameter with a +1
    bool direct = false; // moved at its one top-level use; false: a local copy owns it
};

struct MovableParameter {
    Ty type;
    bool moved = false;
};

struct LambdaShape {
    hir::TypeDef *environment = nullptr; // one field per capture
    hir::Function *function = nullptr;   // (stackref<environment>, parameters...)
    std::vector<bool> cells;             // capture i is the variable that holds a heap cell
    Ty self = Ty::Error;                 // a `defer` in a method that uses `this`: the last field
};

// A body to emit: a function, method, lambda or init function with its type bindings
// (generics: one copy per set of type arguments, DECISIONS.md K-41).
struct PendingBody {
    FunctionInfo *info = nullptr; // null: the implicit init of `classType`
    hir::Function *function = nullptr;
    TypeBindings bindings;
    const LambdaShape *shape = nullptr;
    Ty classType;   // init functions
    Ty callbackBox; // a callback body: the obj with the channel and the captured cells
};

// What a generic instance or a lambda shape is looked up by.
using InstanceKey = std::pair<const void *, std::vector<const void *>>;

inline InstanceKey instanceKey(const void *owner, const std::vector<Ty> &types) {
    std::vector<const void *> data;
    for (Ty type : types)
        data.push_back(type.data());
    return {owner, data};
}

inline bool isClass(Ty type) {
    return type.is(TyKind::Struct) && type.structInfo()->classInfo != nullptr;
}

inline bool isInterface(Ty type) {
    return isClass(type) && type.structInfo()->classInfo->isInterface;
}

// HIR's own `opt` wraps only references; the others are value structs (EmitTypes).
inline bool isNativeOptional(Ty optionalType) {
    Ty element = optionalType.element();
    return element == Ty::String || element.is(TyKind::Array) || element.is(TyKind::Struct) ||
           element.is(TyKind::Weak);
}

// Array/struct locals live in an opt<T> slot.
inline bool isBoxed(Ty type) {
    return type.is(TyKind::Array) || type.is(TyKind::Struct) || type.is(TyKind::Weak);
}

inline Ty slotTypeOf(Ty type) { return isBoxed(type) ? Ty::optionalOf(type) : type; }

} // namespace saqut::compiler::emit

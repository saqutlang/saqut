// Everything the checker knows while it is inside one body (a function, a method, a lambda, a
// module value or a field default). A new body starts from a fresh BodyState; a lambda saves and
// restores the part that does not reach into it (FunctionFrame).
#pragma once

#include "compiler/ProgramInfo.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace saqut::compiler {

// The value `if` / `else` / loop that a `yield` gives its value to (check/ValueFlow.cpp).
struct YieldContext {
    Ty hint{};
    Ty result{};
    bool seen = false;
    bool failed = false;
    bool isLoop = false;
    bool isVoid = false; // the `catch` block of a `Result<void>`: there is nothing to yield
};

struct Symbol {
    Ty type = Ty::Error;
    bool isConst = false;
    bool isParameter = false;
    size_t parameterIndex = 0;     // only meaningful when isParameter
    bool late = false;             // `let x : T;` without a value
    bool assigned = true;          // definite assignment state of a late local
    FunctionInfo *owner = nullptr; // parameters: the function (or lambda) they belong to
    uint32_t id = 0;               // unique per declaration (lambda captures)
    const frontend::SyntaxNode *declaredAt = nullptr;
};

struct LambdaContext {
    FunctionInfo *info = nullptr;
    size_t scopeBase = 0;  // scopes below this index belong to the enclosing functions
    bool callback = false; // the lambda of `onMessage`: its captures move to the heap
    const FunctionInfo *outer = nullptr; // the function it is written in
};

// What belongs to the function being checked and not to a lambda written inside it: no outer loop,
// yield target or return type reaches into a lambda's body.
struct FunctionFrame {
    FunctionInfo *current = nullptr;
    size_t loopDepth = 0;
    std::vector<bool> eachLoops{}; // the for-each loops around the code: true = over an array
    std::vector<YieldContext> yields{};
};

struct BodyState {
    FunctionFrame function;
    std::vector<std::unordered_map<std::string, Symbol>> scopes;
    std::vector<Symbol *> lateLocals;   // late locals in scope, in declaration order
    std::vector<LambdaContext> lambdas; // lambdas being checked, innermost last
    StructInfo *currentClass = nullptr; // the class of the method being checked (also in lambdas)
    bool staticContext = false;         // in a `static` member: there is no `this`
    std::vector<TypeParameterInfo *> typeParameters; // the type parameters in scope
    int lockDepth = 0;          // inside `lock` blocks `copy` is a value (K-121/13)
    bool sharingGlobal = false; // in the initializer of a module `const`
    // What the expression checked next is (set by the caller, consumed at once).
    bool functionValueAllowed = false; // it is a direct call argument
    bool spawning = false;             // it is the call of a `spawn`
    bool assigningField = false;       // it is the target of `x.f = v`
    int callArguments = -1; // the argument count of the member call being resolved (-1: not a call)
    const frontend::SyntaxNode *callbackLambda = nullptr; // the lambda of `onMessage`
    const frontend::SyntaxNode *discarded = nullptr;     // the `catch` / `else` used as a statement
    const frontend::SyntaxNode *typedReceiver = nullptr; // already checked (`print`)
};

} // namespace saqut::compiler

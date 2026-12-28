// The bodies: functions, methods, lambdas, module values and field defaults. BodyChecker holds the
// checkers of the body's constructs. They are recursive like the language is (an expression may
// hold a block, a call a lambda with statements), so each reaches the others through this object;
// below it the dependencies go one way: LocalScopes, TypeResolver, UseGraphRecorder.
#pragma once

#include "compiler/check/CallChecker.h"
#include "compiler/check/ExpressionChecker.h"
#include "compiler/check/FlowChecker.h"
#include "compiler/check/InferredType.h"
#include "compiler/check/LocalScopes.h"
#include "compiler/check/MemberChecker.h"
#include "compiler/check/ThreadChecker.h"
#include <unordered_set>

namespace saqut::compiler {

class BodyChecker : private CheckerPart {
  public:
    BodyChecker(CheckContext &context, TypeResolver &types, UseGraphRecorder &uses,
                StandardLibrary &standard)
        : CheckerPart(context), types(types), uses(uses), standard(standard) {}

    CheckContext &context() { return context_; }
    // whether `?` compiles here
    bool canPropagate() const;
    void checkFunctionBody(FunctionInfo &info);
    void checkModuleValue(ModuleValueInfo &value);
    void checkFieldDefaults(StructInfo &info);
    // Every global of the program (InferredDeclarations.cpp).
    void checkModuleValues();
    // The type of a declarator written without one (`isUntypedDeclarator`).
    InferredType inferDeclaredType(const frontend::SyntaxNode &declarator, bool isConst);

    TypeResolver &types;
    UseGraphRecorder &uses;
    StandardLibrary &standard;
    LocalScopes scopes{context_};
    ExpressionChecker expressions{*this};
    FlowChecker flow{*this};
    CallChecker calls{*this};
    MemberChecker members{*this};
    ThreadChecker threads{*this};

  private:
    bool reportWideLiteral(const frontend::SyntaxNode &declarator, bool isConst);
    void reportMissingType(const frontend::SyntaxNode &declarator, Ty actual);
    bool needsCheckedType(const ModuleValueInfo &value) const;
    void checkAfterDependencies(ModuleValueInfo &value, const frontend::SyntaxNode &node,
                                std::unordered_set<const ModuleValueInfo *> &visited);
};

} // namespace saqut::compiler

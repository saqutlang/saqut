// The bodies: functions, methods, lambdas, module values and field defaults. BodyChecker holds the
// checkers of the body's constructs. They are recursive like the language is (an expression may
// hold a block, a call a lambda with statements), so each reaches the others through this object;
// below it the dependencies go one way: LocalScopes, TypeResolver, UseGraphRecorder.
#pragma once

#include "compiler/check/CallChecker.h"
#include "compiler/check/ExpressionChecker.h"
#include "compiler/check/FlowChecker.h"
#include "compiler/check/LocalScopes.h"
#include "compiler/check/MemberChecker.h"
#include "compiler/check/ThreadChecker.h"

namespace saqut::compiler {

class BodyChecker : private CheckerPart {
  public:
    BodyChecker(CheckContext &context, TypeResolver &types, UseGraphRecorder &uses,
                StandardLibrary &standard)
        : CheckerPart(context), types(types), uses(uses), standard(standard) {}

    CheckContext &context() { return context_; }
    void checkFunctionBody(FunctionInfo &info);
    void checkModuleValue(ModuleValueInfo &value);
    void checkFieldDefaults(StructInfo &info);

    TypeResolver &types;
    UseGraphRecorder &uses;
    StandardLibrary &standard;
    LocalScopes scopes{context_};
    ExpressionChecker expressions{*this};
    FlowChecker flow{*this};
    CallChecker calls{*this};
    MemberChecker members{*this};
    ThreadChecker threads{*this};
};

} // namespace saqut::compiler

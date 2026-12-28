// Calls: overloads, generic calls, builtins, std intrinsics, arguments and lambdas (a lambda is
// only ever a call argument).
#pragma once

#include "compiler/check/CheckContext.h"
#include "compiler/check/StandardLibrary.h"
#include "compiler/check/UseGraphRecorder.h"
#include <optional>
#include <string>
#include <vector>

namespace saqut::compiler {

class BodyChecker;

class CallChecker : private CheckerPart {
  public:
    explicit CallChecker(BodyChecker &check);

    Ty checkCall(const frontend::SyntaxNode &node);
    Ty checkStaticCall(const frontend::SyntaxNode &node, StructInfo &type); // StaticAccess.cpp
    bool checkArguments(const frontend::SyntaxNode &node, const FunctionInfo &target);
    Ty argumentType(const frontend::SyntaxNode &argument); // without context; `...a` is a's type
    Ty checkArgumentValue(const frontend::SyntaxNode &argument, Ty expected);
    static Ty sharedParameter(const std::vector<FunctionInfo *> &overloads, size_t index);
    // receiver: the already checked type of `a` in a member call `a.name(...)` (a generic std
    // member)
    // written: the type arguments of `name<...>(`, one for every type parameter
    Ty checkGenericCall(const frontend::SyntaxNode &node, const FunctionInfo &target,
                        const Ty *receiver = nullptr, const std::vector<Ty> *written = nullptr);
    Ty checkLambda(const frontend::SyntaxNode &node);
    void checkDefer(const frontend::SyntaxNode &node);
    // `new Box(7)` of a generic class without written type arguments (DECISIONS.md L-7.7). Nothing:
    // the constructor does not take these arguments, and the caller goes on as for a written type.
    std::optional<Ty> checkInferredNew(const frontend::SyntaxNode &node, StructInfo &generic);
    Ty arrayArgument(const frontend::SyntaxNode &argument, Ty hint);
    // Struct and array literals of an overloaded call whose type the argument count and shared
    // parameters do not give. `deferred` names them by parameter position (`arguments` holds the
    // others' types); parameter i is written as `node.children[i + 1 - receivers]`.
    static bool isWideLiteral(const frontend::SyntaxNode &argument); // too large for `int`
    bool checkWideLiterals(const frontend::SyntaxNode &node,
                           const std::vector<FunctionInfo *> &overloads, std::vector<Ty> &arguments,
                           const std::vector<size_t> &wide, size_t receivers);
    void checkDeferredLiterals(const frontend::SyntaxNode &node,
                               const std::vector<FunctionInfo *> &overloads,
                               std::vector<Ty> &arguments, const std::vector<size_t> &deferred,
                               size_t receivers);
    // The literal behind `copy`, `share`, `move` and parentheses; null when there is none.
    static const frontend::SyntaxNode *compositeLiteral(const frontend::SyntaxNode &argument);
    // what `value.toString()` gives for a value of this type; nothing: there is no such method
    std::optional<Ty> textMethodType(Ty type);

  private:
    static const FunctionInfo *onlyCandidateFor(size_t count,
                                                const std::vector<FunctionInfo *> &overloads);
    static Ty parameterAt(const FunctionInfo &function, size_t index);
    // Whether the types worked out accept every argument and meet the constraints.
    bool genericFits(const FunctionInfo &target, const std::vector<Ty> &actual,
                     const TypeBindings &bindings) const;
    // `arguments` with each narrowed opt name as its value where `function` takes the value.
    std::vector<Ty> narrowedArguments(const frontend::SyntaxNode &node,
                                      const FunctionInfo &function,
                                      const std::vector<Ty> &arguments) const;
    std::vector<Ty> bindGenericArguments(const frontend::SyntaxNode &node,
                                         const FunctionInfo &target, const Ty *receiver,
                                         TypeBindings &bindings);
    // TypeArgumentCalls.cpp
    Ty checkWrittenTypeArguments(const frontend::SyntaxNode &node);
    Ty rejectArguments(const frontend::SyntaxNode &node);
    Ty rejectTypeArguments(const frontend::SyntaxNode &node, frontend::DiagnosticCode code,
                           const std::string &message, const std::string &hint = {});
    std::optional<std::vector<Ty>> typeArgumentsOf(const frontend::SyntaxNode &node,
                                                   const FunctionInfo &target,
                                                   const TypeBindings &bindings);
    struct IntrinsicSignature {
        std::vector<Ty> expected; // Ty::Error: any array
        Ty result = Ty::Void;
    };
    std::optional<IntrinsicSignature> intrinsicSignature(const frontend::SyntaxNode &node,
                                                         const FunctionInfo &intrinsic);
    Ty checkElementText(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    Ty checkHash(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    Ty checkIntrinsicArguments(const frontend::SyntaxNode &node, FunctionInfo &intrinsic,
                               const IntrinsicSignature &signature);
    Ty checkOverloadedCall(const frontend::SyntaxNode &node,
                           const std::vector<FunctionInfo *> &overloads);
    Ty checkStaticOfGeneric(const frontend::SyntaxNode &node, StructInfo &type,
                            FunctionInfo &target);
    Ty checkPrint(const frontend::SyntaxNode &node);
    void checkSpread(const frontend::SyntaxNode &spread, const FunctionInfo &target, size_t count);
    static bool acceptsArguments(const FunctionInfo &candidate, const std::vector<Ty> &arguments,
                                 bool spread);
    // `skipped`: the leading receiver parameters that are not written in a call
    static std::string signatureOf(const FunctionInfo &function, size_t skipped = 0);
    static bool canBe(const frontend::SyntaxNode &literal, Ty type);
    Ty checkLocalCall(const frontend::SyntaxNode &node, const Symbol &symbol);
    Ty checkErrorCall(const frontend::SyntaxNode &node);
    Ty checkWeakCall(const frontend::SyntaxNode &node);
    Ty checkSerialize(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    // A call of a function of an `extern` block (ExternCalls.cpp).
    Ty checkExternCall(const frontend::SyntaxNode &node, FunctionInfo &target);
    std::string similarExternFunction(const std::string &name) const;
    std::string foreignFunctionCallHint(const frontend::SyntaxNode &node, const std::string &name) const;
    void assignOutVariable(const frontend::SyntaxNode &argument);
    void checkOutArgument(const frontend::SyntaxNode &argument, const FunctionInfo &target,
                          size_t index);
    Ty checkPrimitiveCall(const frontend::SyntaxNode &node, FunctionInfo &primitive);
    Ty checkFill(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    Ty checkPushReserved(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    Ty checkUncheckedStore(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    Ty checkHandleCall(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    Ty checkIntrinsicCall(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);

    BodyChecker &check_;
    TypeResolver &types_;
    UseGraphRecorder &uses_;
    StandardLibrary &standard_;
};

} // namespace saqut::compiler

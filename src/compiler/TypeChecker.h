// Type checking and name resolution (issue #312). One pass over the syntax tree: it declares the
// functions, types every expression (stored in TypedProgram::types) and reports diagnostics. The
// HIR emitter runs only when this stage reported no error. No implicit conversions anywhere: types
// must match exactly; bare integer/double literals take their type from the context (#309 round 3).
#pragma once

#include "compiler/ProgramInfo.h"

#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"
#include <cstdint>
#include <optional>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace saqut::compiler {

class TypeChecker {
  public:
    TypeChecker(frontend::DiagnosticSink &sink, TypedProgram &program);
    // `program.modules` is filled (file, unit, importTargets); [0] is the entry file.
    void check();

  private:
    // The value `if` / `else` / loop that a `yield` gives its value to (TypeCheckerValue.cpp).
    struct YieldContext {
        Ty hint;
        Ty result;
        bool seen = false;
        bool failed = false;
        bool isLoop = false;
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

    // ---- TypeCheckerModule.cpp: files, imports and module-level const (DECISIONS.md L-11)
    void declareModuleTypes(ModuleScope &module);
    void declareModuleValues(ModuleScope &module);
    void declareModuleValue(const frontend::SyntaxNode &declarator, bool exported, bool isConst);
    void checkModuleValue(ModuleValueInfo &value);
    void importNames(ModuleScope &module, bool types);
    bool importType(const frontend::SyntaxNode &specifier, const ModuleScope &from,
                    const std::string &name, const std::string &alias);
    void importValue(const frontend::SyntaxNode &specifier, const ModuleScope &from,
                     const std::string &name, const std::string &alias);
    const ModuleValueInfo *findModuleValue(const std::string &name) const;

    // ---- TypeCheckerUse.cpp: reads and calls per body (DECISIONS.md L-11.5)
    static std::string functionDisplayName(const FunctionInfo &function);
    void beginUseNode(const void *key, const std::string &name);
    void noteRead(const ModuleValueInfo &value, const frontend::SyntaxNode &node, bool isWrite);
    void noteCall(const void *target, const std::string &name);
    void recordCallTarget(const frontend::SyntaxNode &node, FunctionInfo &target);
    void noteMethodCall(const MethodInfo &method);
    void noteConstructorCall(const StructInfo &type);

    // ---- TypeChecker.cpp: declarations
    void declareBuiltins();
    // Hidden primitives and std members (DECISIONS.md K-73, K-78; TypeCheckerStandard.cpp)
    FunctionInfo *findPrimitive(const std::string &name);
    Ty checkPrimitiveCall(const frontend::SyntaxNode &node, FunctionInfo &primitive);
    Ty checkFill(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    Ty checkPushReserved(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    Ty checkUncheckedStore(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    Ty checkHandleCall(const frontend::SyntaxNode &node, FunctionInfo &intrinsic);
    Ty checkIntrinsicCall(const frontend::SyntaxNode &node,
                          FunctionInfo &intrinsic); // TypeCheckerIntrinsic.cpp
    bool declareStandardMember(FunctionInfo &info, const frontend::SyntaxNode &node);
    FunctionInfo *standardMemberFor(Ty receiver, const std::string &name, bool typeName = false);
    int callArguments_ =
        -1; // the argument count of the member call being resolved (-1: not a call)
    void declareFunction(const frontend::SyntaxNode &node);
    void checkMain(const frontend::SyntaxNode &unit);
    Ty resolveType(const frontend::SyntaxNode &typeNode);
    Ty resolveParameterType(const frontend::SyntaxNode &typeNode); // a function type is allowed
    void checkFunctionBody(FunctionInfo &info);
    void report(frontend::DiagnosticCode code, const frontend::SyntaxNode &node,
                std::string message, std::string hint = {});

    // ---- scopes
    void pushScope() { scopes_.emplace_back(); }
    void popScope(); // TypeCheckerFlow.cpp: also forgets the scope's late locals

    // ---- TypeCheckerProbe.cpp: the editor's completion placeholder
    bool isProbe(std::string_view name) const { return program_.editor && name == kProbeName; }
    void probe(Probe::Kind kind, Ty subject = Ty::Error);
    void probeMember(const frontend::SyntaxNode &node);

    // ---- TypeCheckerFlow.cpp: definite assignment of late locals
    std::vector<bool> assignmentState() const;
    void restoreAssignments(const std::vector<bool> &state);
    void mergeAssignments(const std::vector<bool> &first, bool firstReaches,
                          const std::vector<bool> &second, bool secondReaches);
    const Symbol *lookup(const std::string &name) const;
    bool declare(const frontend::SyntaxNode &node, const std::string &name, Symbol symbol);

    // ---- TypeCheckerStmt.cpp
    // Returns true when control can never fall through the statement (return/break/continue ...).
    bool checkStatement(const frontend::SyntaxNode &node);
    bool checkBlock(const frontend::SyntaxNode &node, bool newScope);
    void checkDeclaration(const frontend::SyntaxNode &node);
    void checkAssignment(const frontend::SyntaxNode &node);
    Ty checkAssignmentTarget(const frontend::SyntaxNode &target);
    bool checkIf(const frontend::SyntaxNode &node);
    void checkWhile(const frontend::SyntaxNode &node);
    void checkFor(const frontend::SyntaxNode &node);
    void checkForEach(const frontend::SyntaxNode &node);
    void checkForEachBody(const frontend::SyntaxNode &node, Ty declared, bool overArray);
    void checkReturn(const frontend::SyntaxNode &node);
    void checkCondition(const frontend::SyntaxNode &node);

    // ---- TypeCheckerExpr.cpp
    Ty checkExpression(const frontend::SyntaxNode &node, Ty hint);
    Ty checkValue(const frontend::SyntaxNode &node,
                  Ty hint); // like checkExpression, but void is an error
    Ty record(const frontend::SyntaxNode &node, Ty type);
    Ty checkIntegerLiteral(const frontend::SyntaxNode &node, Ty hint, bool negated);
    Ty checkUnary(const frontend::SyntaxNode &node, Ty hint);
    Ty checkBinary(const frontend::SyntaxNode &node, Ty hint);
    Ty checkCast(const frontend::SyntaxNode &node);
    Ty binaryResult(const frontend::SyntaxNode &node, const std::string &op, Ty left, Ty right);
    static bool isLiteralLike(const frontend::SyntaxNode &node);

    // ---- TypeCheckerCall.cpp
    Ty checkCall(const frontend::SyntaxNode &node);
    Ty checkOverloadedCall(const frontend::SyntaxNode &node,
                           const std::vector<FunctionInfo *> &overloads);
    Ty checkPrint(const frontend::SyntaxNode &node);
    bool checkArguments(const frontend::SyntaxNode &node, const FunctionInfo &target);
    void checkSpread(const frontend::SyntaxNode &spread, const FunctionInfo &target, size_t count);
    Ty argumentType(const frontend::SyntaxNode &argument); // without context; `...a` is a's type
    static bool acceptsArguments(const FunctionInfo &candidate, const std::vector<Ty> &arguments,
                                 bool spread);
    static std::string signatureOf(const FunctionInfo &function);

    // ---- TypeCheckerClass.cpp: class and interface declarations (DECISIONS.md L-7.5-7.9)
    void declareClass(const frontend::SyntaxNode &node);
    void resolveClass(StructInfo &info);
    void resolveClassHeader(StructInfo &info);
    void declareClassField(StructInfo &info, const frontend::SyntaxNode &field,
                           const std::string &access);
    FunctionInfo *methodFunction(StructInfo &info, const frontend::SyntaxNode &member);
    void declareMethod(StructInfo &info, const frontend::SyntaxNode &member,
                       const std::string &access);
    void placeMethodSlot(StructInfo &info, MethodInfo &method);
    void checkClassContracts(StructInfo &info);
    static bool isSubclassOf(const StructInfo *type, const StructInfo *base);

  public: // for the subtype rule in TypeCheckerValue.cpp
    static bool subclassOf(const StructInfo *type, const StructInfo *base) {
        return isSubclassOf(type, base);
    }
    static bool implementsInterfaceOf(const StructInfo *type, const StructInfo *interface) {
        return implementsInterface(type, interface);
    }

  private:
    static bool implementsInterface(const StructInfo *type, const StructInfo *interface);
    static MethodInfo *findMethod(const StructInfo *type, const std::string &name);

    // ---- TypeCheckerClassUse.cpp: this, new, super, methods, access, constructors
    bool inConstructor() const;
    Symbol *constructorSlot(const std::string &name);
    void beginConstructor(FunctionInfo &info);
    void checkConstructorComplete(const frontend::SyntaxNode &at);
    Ty checkThis(const frontend::SyntaxNode &node, bool asObject);
    bool visible(const std::string &access, const StructInfo *owner) const;
    Ty checkClassField(const frontend::SyntaxNode &node, Ty base, bool writes);
    std::optional<MemberSignature> classMethod(const frontend::SyntaxNode &node, Ty base);
    Ty checkNew(const frontend::SyntaxNode &node);
    Ty checkSuperCall(const frontend::SyntaxNode &node);
    void checkFieldDefaults(StructInfo &info);

    // ---- TypeCheckerGeneric.cpp: generics (DECISIONS.md L-7.7, 7.10)
    std::vector<TypeParameterInfo *> declareTypeParameters(const frontend::SyntaxNode *list);
    static const frontend::SyntaxNode *typeParameterList(const frontend::SyntaxNode &declaration);
    static bool satisfies(Ty type, TypeParameterInfo::Constraint constraint);
    static Ty selfType(StructInfo *info);
    Ty resolveGenericType(const frontend::SyntaxNode &typeNode);
    void unify(Ty parameter, Ty actual, const FunctionInfo &target, TypeBindings &bindings);
    // receiver: the already checked type of `a` in a member call `a.name(...)` (a generic std
    // member)
    Ty checkGenericCall(const frontend::SyntaxNode &node, const FunctionInfo &target,
                        const Ty *receiver = nullptr);
    static FunctionInfo boundSignature(const FunctionInfo &function, Ty owner);

    // ---- TypeCheckerLambda.cpp: lambdas and function-typed parameters (DECISIONS.md L-5)
    Ty checkLambda(const frontend::SyntaxNode &node);
    Ty checkArgumentValue(const frontend::SyntaxNode &argument, Ty expected);
    Ty checkLocalCall(const frontend::SyntaxNode &node, const Symbol &symbol);
    // lookup + lambda capture bookkeeping; `writes`: the name is an assignment target
    const Symbol *resolveName(const frontend::SyntaxNode &at, const std::string &name, bool writes);
    void captureName(const frontend::SyntaxNode &at, const std::string &name, const Symbol &symbol,
                     size_t depth, bool writes);
    void finishSharedReads();

    // ---- TypeCheckerThread.cpp: channels, `spawn`, what may cross a thread boundary (K-120,
    // K-121)
    Ty resolveChannelType(const frontend::SyntaxNode &typeNode);
    std::string notSendableReason(Ty type, std::unordered_set<const void *> &visiting) const;
    bool requireSendable(const frontend::SyntaxNode &at, Ty type, const std::string &use);
    Ty checkChannelCreation(const frontend::SyntaxNode &node);
    // ---- TypeCheckerSync.cpp
    Ty resolveSyncType(const frontend::SyntaxNode &typeNode);
    Ty checkSyncCreation(const frontend::SyntaxNode &node);
    bool checkLock(const frontend::SyntaxNode &node);
    // ---- TypeCheckerThread.cpp: `ch.onMessage` (K-120/2, K-121/7)
    void checkCallback(const frontend::SyntaxNode &call);
    void boxCapture(const frontend::SyntaxNode &at, const std::string &name, const Symbol &symbol);
    const frontend::SyntaxNode *callbackLambda_ = nullptr;
    Ty resolveSharedType(const frontend::SyntaxNode &typeNode);
    Ty checkShare(const frontend::SyntaxNode &node, Ty expected);
    // a read through a shared value is shared; `base` is the checked type of the object
    Ty throughShared(const frontend::SyntaxNode &object, Ty result) const;
    bool rejectSharedWrite(const frontend::SyntaxNode &target);
    bool sharingGlobal_ = false; // in the initializer of a module `const`
    TypedProgram::MutexMethods mutexMethodsOf(Ty mutex);
    bool checkSendArgument(const frontend::SyntaxNode &call, Ty channel);
    void checkSpawn(const frontend::SyntaxNode &node);
    void checkThreadGlobals();
    bool rejectTransferKeywords(const frontend::SyntaxNode &call);
    int lockDepth_ = 0; // inside `lock` blocks `copy` is a value (K-121/13)

    // ---- TypeCheckerValue.cpp: opt values and control flow as a value
    bool accepts(Ty target, Ty actual) const;
    Ty checkNull(const frontend::SyntaxNode &node, Ty hint);
    Ty checkOptionalOperand(const frontend::SyntaxNode &node, Ty hint, const char *what);
    Ty checkCoalesce(const frontend::SyntaxNode &node, Ty hint);
    Ty checkNullComparison(const frontend::SyntaxNode &node);
    void unifyYield(YieldContext &context, const frontend::SyntaxNode &at, Ty type);
    bool checkYield(const frontend::SyntaxNode &node);
    Ty finishYield(const YieldContext &context, const frontend::SyntaxNode &node, bool complete);
    void checkValueBranch(const frontend::SyntaxNode &block);
    Ty checkIfExpression(const frontend::SyntaxNode &node, Ty hint);
    Ty checkElseBlock(const frontend::SyntaxNode &node, Ty hint);
    Ty checkLoopExpression(const frontend::SyntaxNode &node, Ty hint);

    // ---- TypeCheckerResult.cpp: Result, Error, `?`, `catch`
    void declareErrorType();
    Ty errorType() const;
    Ty checkErrorCall(const frontend::SyntaxNode &node);
    Ty checkWeakCall(const frontend::SyntaxNode &node);
    Ty checkPropagate(const frontend::SyntaxNode &node);
    Ty checkCatch(const frontend::SyntaxNode &node, Ty hint);

    // ---- TypeCheckerEnum.cpp / TypeCheckerSwitch.cpp
    struct SwitchShape {
        bool complete = false;   // default, or every enum member
        bool terminates = false; // every case leaves (statement form)
    };
    void declareEnum(const frontend::SyntaxNode &node);
    std::optional<MemberSignature> enumMember(const frontend::SyntaxNode &node, Ty type,
                                              bool asCall);
    std::string caseConstant(const frontend::SyntaxNode &value, Ty subject);
    SwitchShape checkSwitchCases(const frontend::SyntaxNode &node, bool isValue);
    bool checkSwitchStatement(const frontend::SyntaxNode &node);
    Ty checkSwitchExpression(const frontend::SyntaxNode &node, Ty hint);

    // ---- TypeCheckerStruct.cpp: structs (#315)
    void declareStruct(const frontend::SyntaxNode &node);
    void resolveStructFields(StructInfo &info);
    void checkStructCycles();
    Ty checkStructLiteral(const frontend::SyntaxNode &node, Ty hint);
    Ty checkFieldAccess(const frontend::SyntaxNode &node, Ty base);
    static std::string fieldList(const StructInfo &info);

    // ---- TypeCheckerMember.cpp: arrays and built-in members (#333)
    Ty checkArrayLiteral(const frontend::SyntaxNode &node, Ty hint);
    Ty checkIndex(const frontend::SyntaxNode &node);
    Ty checkMember(const frontend::SyntaxNode &node);
    Ty checkMethodCall(const frontend::SyntaxNode &node);
    Ty typeNameOf(const frontend::SyntaxNode &node) const;
    std::optional<MemberSignature> resolveMember(const frontend::SyntaxNode &node, bool asCall);

    frontend::DiagnosticSink &sink_;
    TypedProgram &program_;
    ModuleScope *module_ = nullptr; // the file whose names are in scope
    // ImportSpecifier nodes already handled (the type pass runs before the value pass)
    std::unordered_set<const frontend::SyntaxNode *> resolvedImports_;
    // std/ functions with a `self` parameter, by member name (DECISIONS.md K-78)
    std::unordered_map<std::string, std::vector<FunctionInfo *>> standardMembers_;
    std::vector<std::unordered_map<std::string, Symbol>> scopes_;
    FunctionInfo *current_ = nullptr;
    const void *graphOwner_ = nullptr; // the body whose reads and calls are being noted
    size_t loopDepth_ = 0;
    std::vector<bool>
        eachLoops_; // the for-each loops around the code being checked: true = over an array
    std::vector<YieldContext> yields_;
    std::vector<Symbol *> lateLocals_;   // late locals in scope, in declaration order
    std::vector<LambdaContext> lambdas_; // lambdas being checked, innermost last
    bool functionValueAllowed_ = false;  // the next expression is a direct call argument
    StructInfo *currentClass_ = nullptr; // the class of the method being checked (also in lambdas)
    std::vector<TypeParameterInfo *> typeParameters_; // the type parameters in scope
    bool spawning_ = false;                           // checking the call of a `spawn`
    bool assigningField_ = false;                     // resolveMember for the target of `x.f = v`
    uint32_t symbolCounter_ = 0;
    std::unordered_map<const frontend::SyntaxNode *, uint32_t> nameReads_; // Name node -> symbol id
    std::unordered_set<uint32_t> lambdaWrites_; // symbols a lambda assigns
};

} // namespace saqut::compiler

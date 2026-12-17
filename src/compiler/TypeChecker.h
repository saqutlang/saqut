// Type checking and name resolution (issue #312). One pass over the syntax tree: it declares the
// functions, types every expression (stored in TypedProgram::types) and reports diagnostics. The
// HIR emitter runs only when this stage reported no error. No implicit conversions anywhere: types
// must match exactly; bare integer/double literals take their type from the context (#309 round 3).
#pragma once

#include "compiler/ProgramInfo.h"

#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"
#include <optional>

#include <string>
#include <unordered_map>
#include <vector>

namespace saqut::compiler {

class TypeChecker {
  public:
    TypeChecker(const frontend::SourceFile &file, frontend::DiagnosticSink &sink,
                TypedProgram &program);
    void check(const frontend::SyntaxNode &unit);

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
        size_t parameterIndex = 0; // only meaningful when isParameter
        bool late = false;         // `let x : T;` without a value
        bool assigned = true;      // definite assignment state of a late local
    };

    // ---- TypeChecker.cpp: declarations
    void declareBuiltins();
    void declareFunction(const frontend::SyntaxNode &node);
    void checkMain(const frontend::SyntaxNode &unit);
    Ty resolveType(const frontend::SyntaxNode &typeNode);
    void checkFunctionBody(FunctionInfo &info);
    void report(frontend::DiagnosticCode code, const frontend::SyntaxNode &node,
                std::string message, std::string hint = {});

    // ---- scopes
    void pushScope() { scopes_.emplace_back(); }
    void popScope(); // TypeCheckerFlow.cpp: also forgets the scope's late locals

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
    Ty checkCall(const frontend::SyntaxNode &node);
    Ty checkOverloadedCall(const frontend::SyntaxNode &node,
                           const std::vector<FunctionInfo *> &overloads);
    Ty checkPrint(const frontend::SyntaxNode &node);
    Ty binaryResult(const frontend::SyntaxNode &node, const std::string &op, Ty left, Ty right);
    static bool isLiteralLike(const frontend::SyntaxNode &node);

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

    const frontend::SourceFile &file_;
    frontend::DiagnosticSink &sink_;
    TypedProgram &program_;
    std::vector<std::unordered_map<std::string, Symbol>> scopes_;
    FunctionInfo *current_ = nullptr;
    size_t loopDepth_ = 0;
    std::vector<YieldContext> yields_;
    std::vector<Symbol *> lateLocals_; // late locals in scope, in declaration order
};

} // namespace saqut::compiler

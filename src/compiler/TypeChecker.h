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
    struct Symbol {
        Ty type = Ty::Error;
        bool isConst = false;
        bool isParameter = false;
        size_t parameterIndex = 0; // only meaningful when isParameter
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
    void popScope() { scopes_.pop_back(); }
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
    Ty checkPrint(const frontend::SyntaxNode &node);
    Ty binaryResult(const frontend::SyntaxNode &node, const std::string &op, Ty left, Ty right);
    static bool isLiteralLike(const frontend::SyntaxNode &node);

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
};

} // namespace saqut::compiler

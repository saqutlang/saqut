// Expressions: every node gets its type recorded; a bare numeric literal takes the type of its
// context (the `hint`). Operators, casts, names, literals and indexing.
#pragma once

#include "compiler/check/CheckContext.h"
#include "compiler/check/StandardLibrary.h"
#include "compiler/check/UseGraphRecorder.h"
#include <string>
#include <vector>

namespace saqut::compiler {

class BodyChecker;

class ExpressionChecker : private CheckerPart {
  public:
    explicit ExpressionChecker(BodyChecker &check);

    Ty checkExpression(const frontend::SyntaxNode &node, Ty hint);
    // Like checkExpression, but void is an error. With a `hint` that is no opt, a narrowed opt
    // name is read as its value (`narrow = false`: the hint does not say where the value goes).
    Ty checkValue(const frontend::SyntaxNode &node, Ty hint, bool narrow = true);
    // The consumer needs the value of `node`: a narrowed opt name gives it (DECISIONS.md K-194).
    Ty demand(const frontend::SyntaxNode &node, Ty type);
    static const frontend::SyntaxNode &withoutParentheses(const frontend::SyntaxNode &node);
    bool isNarrowedName(const frontend::SyntaxNode &node) const;
    bool cannotBeNull(const frontend::SyntaxNode &node) const;
    void warnNullState(frontend::DiagnosticCode code, const frontend::SyntaxNode &node,
                       std::string message, std::string hint);
    void checkCondition(const frontend::SyntaxNode &node);
    std::string resultOperandHint() const;
    Ty binaryResult(const frontend::SyntaxNode &node, const std::string &op, Ty left, Ty right);
    Ty checkIndex(const frontend::SyntaxNode &node);

  private:
    // The expression the recursion started at, and whether it was reported as too deep.
    const frontend::SyntaxNode *outermost_ = nullptr;
    bool tooDeepReported_ = false;
    bool checkFieldInitializer(const frontend::SyntaxNode &initializer, Ty hint,
                               std::vector<bool> &given);
    Ty checkShareKeyword(const frontend::SyntaxNode &node, Ty hint);
    Ty checkCopyKeyword(const frontend::SyntaxNode &node, Ty hint);
    Ty checkName(const frontend::SyntaxNode &node, bool functionAllowed);
    Ty checkCallExpression(const frontend::SyntaxNode &node);
    Ty checkLambdaExpression(const frontend::SyntaxNode &node, bool functionAllowed);
    Ty checkIntegerLiteral(const frontend::SyntaxNode &node, Ty hint, bool negated);
    Ty checkDecimalLiteral(const frontend::SyntaxNode &node, bool negated);
    Ty checkUnary(const frontend::SyntaxNode &node, Ty hint);
    Ty checkBinary(const frontend::SyntaxNode &node, Ty hint);
    Ty checkCast(const frontend::SyntaxNode &node);
    Ty wideCastContext(const frontend::SyntaxNode &node);
    Ty checkArrayLiteral(const frontend::SyntaxNode &node, Ty hint);
    Ty checkStructLiteral(const frontend::SyntaxNode &node, Ty hint);

    BodyChecker &check_;
    TypeResolver &types_;
    UseGraphRecorder &uses_;
    StandardLibrary &standard_;
};

} // namespace saqut::compiler

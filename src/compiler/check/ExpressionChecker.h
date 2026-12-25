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
    Ty checkValue(const frontend::SyntaxNode &node,
                  Ty hint); // like checkExpression, but void is an error
    void checkCondition(const frontend::SyntaxNode &node);
    Ty binaryResult(const frontend::SyntaxNode &node, const std::string &op, Ty left, Ty right);
    Ty checkIndex(const frontend::SyntaxNode &node);

  private:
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

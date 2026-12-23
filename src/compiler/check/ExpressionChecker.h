// Expressions: every node gets its type recorded; a bare numeric literal takes the type of its
// context (the `hint`). Operators, casts, names, literals and indexing.
#pragma once

#include "compiler/check/CheckContext.h"
#include "compiler/check/StandardLibrary.h"
#include "compiler/check/UseGraphRecorder.h"
#include <string>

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
    Ty checkChannelCreation(const frontend::SyntaxNode &node);
    Ty checkSyncCreation(const frontend::SyntaxNode &node);
    bool checkLock(const frontend::SyntaxNode &node);
    Ty checkShare(const frontend::SyntaxNode &node, Ty expected);
    // a read through a shared value is shared; `base` is the checked type of the object
    Ty throughShared(const frontend::SyntaxNode &object, Ty result) const;
    bool rejectSharedWrite(const frontend::SyntaxNode &target);
    bool checkSendArgument(const frontend::SyntaxNode &call, Ty channel);
    void checkSpawn(const frontend::SyntaxNode &node);
    void checkThreadGlobals();
    bool rejectTransferKeywords(const frontend::SyntaxNode &call);
    Ty checkIndex(const frontend::SyntaxNode &node);

  private:
    void checkCallback(const frontend::SyntaxNode &call);
    TypedProgram::MutexMethods mutexMethodsOf(Ty mutex);
    Ty checkIntegerLiteral(const frontend::SyntaxNode &node, Ty hint, bool negated);
    Ty checkUnary(const frontend::SyntaxNode &node, Ty hint);
    Ty checkBinary(const frontend::SyntaxNode &node, Ty hint);
    Ty checkCast(const frontend::SyntaxNode &node);
    Ty checkArrayLiteral(const frontend::SyntaxNode &node, Ty hint);
    Ty checkStructLiteral(const frontend::SyntaxNode &node, Ty hint);

    BodyChecker &check_;
    TypeResolver &types_;
    UseGraphRecorder &uses_;
    StandardLibrary &standard_;
};

} // namespace saqut::compiler

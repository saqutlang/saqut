// Control flow, as statements and as values: blocks, declarations, assignment, branches, loops,
// `switch`, `yield`, opt and Result handling.
#pragma once

#include "compiler/check/CheckContext.h"
#include "compiler/check/StandardLibrary.h"
#include "compiler/check/UseGraphRecorder.h"
#include <set>
#include <string>
#include <vector>

namespace saqut::compiler {

class BodyChecker;

class FlowChecker : private CheckerPart {
  public:
    explicit FlowChecker(BodyChecker &check);

    bool checkBlock(const frontend::SyntaxNode &node, bool newScope);
    // Drops the facts about what the `defer`s from the `from`th on assign.
    void forgetDeferred(size_t from);
    void recordBreak();
    Ty checkNull(const frontend::SyntaxNode &node, Ty hint);
    Ty checkCoalesce(const frontend::SyntaxNode &node, Ty hint);
    Ty checkNullComparison(const frontend::SyntaxNode &node);
    Ty checkIfExpression(const frontend::SyntaxNode &node, Ty hint);
    Ty checkElseBlock(const frontend::SyntaxNode &node, Ty hint);
    Ty checkLoopExpression(const frontend::SyntaxNode &node, Ty hint);
    Ty checkSwitchExpression(const frontend::SyntaxNode &node, Ty hint);
    // A call that stands alone as a statement and gives a `Result` drops a possible failure.
    void warnIgnoredResult(const frontend::SyntaxNode &statement, Ty type);
    Ty checkPropagate(const frontend::SyntaxNode &node);
    Ty checkCatch(const frontend::SyntaxNode &node, Ty hint);

  private:
    void checkCaseValues(const frontend::SyntaxNode &item, Ty subject, bool usable,
                         std::set<std::string> &seen);
    bool coversEnum(const frontend::SyntaxNode &node, Ty subject,
                    const std::set<std::string> &seen);
    struct SwitchShape {
        bool complete = false;   // default, or every enum member
        bool terminates = false; // every case leaves (statement form)
    };
    // Returns true when control can never fall through the statement (return/break/continue ...).
    bool checkStatement(const frontend::SyntaxNode &node);
    Ty checkOptionalOperand(const frontend::SyntaxNode &node, Ty hint, const char *what);
    bool checkYield(const frontend::SyntaxNode &node);
    bool checkSwitchStatement(const frontend::SyntaxNode &node);
    void checkDeclaration(const frontend::SyntaxNode &node);
    void checkAssignment(const frontend::SyntaxNode &node);
    Ty checkAssignmentTarget(const frontend::SyntaxNode &target);
    bool checkIf(const frontend::SyntaxNode &node);
    void narrowDeclared(const frontend::SyntaxNode &declarator, Symbol &symbol);
    std::vector<FlowState> checkLoopBody(const frontend::SyntaxNode &body);
    void leaveLoop(const std::vector<Symbol *> &whenFalse, const std::vector<FlowState> &breaks);
    void checkWhile(const frontend::SyntaxNode &node);
    void checkFor(const frontend::SyntaxNode &node);
    void checkForEach(const frontend::SyntaxNode &node);
    void checkForEachBody(const frontend::SyntaxNode &node, Ty declared, bool overArray);
    void reportSecondName(const frontend::SyntaxNode &node);
    void checkClassForEach(const frontend::SyntaxNode &node, Ty declared, Ty sequence);
    // The public `name()` of the walked class, its signature bound to `owner`; reports otherwise.
    MethodInfo *walkMethod(const frontend::SyntaxNode &at, Ty owner, const std::string &name,
                           Ty &result);
    void checkReturn(const frontend::SyntaxNode &node);
    void unifyYield(YieldContext &context, const frontend::SyntaxNode &at, Ty type);
    Ty finishYield(const YieldContext &context, const frontend::SyntaxNode &node, bool complete);
    void checkValueBranch(const frontend::SyntaxNode &block);
    std::string caseConstant(const frontend::SyntaxNode &value, Ty subject);
    SwitchShape checkSwitchCases(const frontend::SyntaxNode &node, bool isValue);

    BodyChecker &check_;
    TypeResolver &types_;
    UseGraphRecorder &uses_;
    StandardLibrary &standard_;
};

} // namespace saqut::compiler

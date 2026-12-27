// FlowChecker: opt values and control flow used as a value (DECISIONS.md L-6, L-8). "May it be
// null?" is never a separate fact: it is the type (opt<T> or not), computed bottom-up.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// The hint for the left side of `??` / `else`: the opt of what the whole expression must be.
static Ty optionalHint(Ty hint) {
    if (hint == Ty::Error || hint == Ty::Void || hint.is(TyKind::Optional))
        return hint;
    return Ty::optionalOf(hint);
}

Ty FlowChecker::checkNull(const SyntaxNode &node, Ty hint) {
    if (hint.is(TyKind::Optional))
        return hint;
    if (hint != Ty::Error)
        report(DiagnosticCode::TypeMismatch, node,
               "`null` cannot be used as " + tyName(hint) + ": only an opt can be null",
               "declare the type as `opt<" + tyName(hint) + ">`");
    else if (!context_.expectsUnknown(node))
        report(DiagnosticCode::TypeMismatch, node, "`null` alone has no type",
               "use it where an opt is expected: `let a : opt<int> = null;`");
    return Ty::Error;
}

// The left side of `??` / `else` must be an opt; returns its inner type (Error if reported).
// A bare `null` there is an error: the result would always be the fallback.
Ty FlowChecker::checkOptionalOperand(const SyntaxNode &node, Ty hint, const char *what) {
    if (node.kind == NodeKind::Null) {
        record(node, Ty::Error);
        report(DiagnosticCode::TypeMismatch, node,
               std::string("`null` alone on the left of `") + what + "` has no type",
               "write the fallback value directly");
        return Ty::Error;
    }
    Ty left = check_.expressions.checkValue(node, optionalHint(hint));
    if (left == Ty::Error)
        return Ty::Error;
    if (left.is(TyKind::Result) && left.element() == Ty::Void && std::string(what) == "??") {
        report(DiagnosticCode::VoidValueUsed, node,
               "a `Result<void>` has no value for `??` to replace", "use `catch e { ... }` or `?`");
        return Ty::Error;
    }
    if (left.is(TyKind::Result) && std::string(what) == "??")
        return left.element(); // `??` also replaces a failure (DECISIONS.md L-8.2)
    if (!left.is(TyKind::Optional)) {
        report(DiagnosticCode::TypeMismatch, node,
               std::string("the left side of `") + what + "` is never null (it is " + tyName(left) +
                   ")",
               "only an opt value can be null");
        return Ty::Error;
    }
    if (check_.expressions.isNarrowedName(node)) {
        const Symbol *symbol = check_.scopes.lookupLocal(
            std::string(check_.expressions.withoutParentheses(node).text));
        if (symbol != nullptr && !symbol->neverNull)
            check_.expressions.warnNullState(
                DiagnosticCode::RedundantNullFallback, node,
                "`" + std::string(check_.expressions.withoutParentheses(node).text) +
                    "` cannot be `null` here: `" + what + "` is not needed",
                "use the value directly");
    }
    return left.element();
}

// `x ?? y`: the result has y's type, which is T (never null) or opt<T>.
Ty FlowChecker::checkCoalesce(const SyntaxNode &node, Ty hint) {
    Ty inner = checkOptionalOperand(*node.children[0], hint, "??");
    Ty rightHint = hint.is(TyKind::Optional) ? hint : inner;
    // without a context a name stays what it is declared: `a ?? x` may give an opt<T>
    if (hint == Ty::Error && inner != Ty::Error &&
        check_.expressions.withoutParentheses(*node.children[1]).kind == NodeKind::Name)
        rightHint = Ty::optionalOf(inner);
    FlowState before = check_.scopes.assignmentState(); // the fallback may not run
    Ty right = check_.expressions.checkValue(*node.children[1], rightHint);
    check_.scopes.restoreFacts(before);
    check_.scopes.forgetAssigned(*node.children[1]);
    if (inner == Ty::Error || right == Ty::Error)
        return Ty::Error;
    if (right != inner &&
        TypeResolver::isClassSubtype(inner, right)) // a subclass of T (DECISIONS.md L-7.6) is a T
        right = inner;
    if (right != inner && right != Ty::optionalOf(inner)) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "the fallback of `??` must be " + tyName(inner) + ", found " + tyName(right));
        return Ty::Error;
    }
    return right;
}

// `x == null` / `x != null`: x must be an opt; nothing else compares with null.
Ty FlowChecker::checkNullComparison(const SyntaxNode &node) {
    bool nullOnLeft = node.children[0]->kind == NodeKind::Null;
    const SyntaxNode &value = *node.children[nullOnLeft ? 1 : 0];
    const SyntaxNode &null = *node.children[nullOnLeft ? 0 : 1];
    Ty type = check_.expressions.checkValue(value, Ty::Error);
    if (type == Ty::Error)
        return Ty::Error;
    if (!type.is(TyKind::Optional)) {
        report(DiagnosticCode::TypeMismatch, node,
               tyName(type) + " is never null: comparing it with `null` is always " +
                   (node.text == "==" ? "false" : "true"));
        return Ty::Error;
    }
    record(null, type);
    return Ty::Bool;
}

// A yield context: the value `if` / `else` / loop that a `yield` gives its value to.
void FlowChecker::unifyYield(YieldContext &context, const SyntaxNode &at, Ty type) {
    if (type == Ty::Error) {
        context.failed = true;
        return;
    }
    if (!context.seen) {
        context.result = type;
        context.seen = true;
        return;
    }
    if (type == context.result)
        return;
    if (context.result.is(TyKind::Optional) && context.result.element() == type)
        return;
    if (type.is(TyKind::Optional) && type.element() == context.result) {
        context.result = type;
        return;
    }
    report(DiagnosticCode::TypeMismatch, at,
           "the branches give different types: " + tyName(context.result) + " and " + tyName(type));
    context.failed = true;
}

bool FlowChecker::checkYield(const SyntaxNode &node) {
    if (body_.function.yields.empty()) {
        report(DiagnosticCode::InvalidOperandType, node,
               body_.function.current != nullptr && body_.function.current->isDefer
                   ? "`yield` cannot leave a `defer` block"
                   : "`yield` is only allowed inside a value if, else block or loop",
               "use `return` to leave the function");
        if (!node.children.empty())
            check_.expressions.checkValue(*node.children[0], Ty::Error);
        return true;
    }
    if (node.children.empty())
        return !body_.function.yields.back()
                    .isLoop; // a yield without a value: the parser reported it
    if (body_.function.yields.back().isVoid) {
        report(DiagnosticCode::VoidValueUsed, node,
               "a `Result<void>` has no value: its `catch` block cannot `yield` one");
        check_.expressions.checkValue(*node.children[0], Ty::Error);
        return false;
    }
    Ty type = check_.expressions.checkValue(*node.children[0], body_.function.yields.back().hint,
                                            !body_.function.yields.back().softHint);
    // Taken only now: a value expression inside the value grows the list and moves its elements.
    YieldContext &context = body_.function.yields.back();
    unifyYield(context, node, type);
    return !context.isLoop; // in a loop `yield` adds an element and goes on
}

// The result of a value `if` / `else`: the branches' common type, opt when a branch may be
// missing. A context where no branch yielded takes the hint (every branch left another way).
Ty FlowChecker::finishYield(const YieldContext &context, const SyntaxNode &node, bool complete) {
    if (context.failed)
        return Ty::Error;
    Ty result = context.seen ? context.result : context.hint;
    if (result == Ty::Error) {
        report(DiagnosticCode::TypeMismatch, node, "no branch gives a value with `yield`");
        return Ty::Error;
    }
    if (!complete && !result.is(TyKind::Optional) && compilerMutation() != 47) // mutation 47
        result = Ty::optionalOf(result);
    return result;
}

// One branch of a value `if` must end with yield/return/break/continue on every path.
void FlowChecker::checkValueBranch(const SyntaxNode &block) {
    if (!checkBlock(block, true))
        report(DiagnosticCode::MissingReturn, block,
               "this branch does not give a value: end it with `yield`",
               "every path of a value `if` ends with `yield`, `return`, `break` or `continue`");
}

Ty FlowChecker::checkIfExpression(const SyntaxNode &node, Ty hint) {
    body_.function.yields.push_back({hint});
    const SyntaxNode *current = &node;
    bool complete = false;
    // Every branch ends with yield/return/break, so each one "reaches" the end through its yield;
    // the late locals assigned after the expression are those every branch assigned.
    FlowState before;
    FlowState merged;
    bool first = true;
    auto branch = [&](const SyntaxNode &block, const std::vector<Symbol *> &facts) {
        check_.scopes.restoreAssignments(before);
        check_.scopes.applyFacts(facts);
        checkValueBranch(block);
        FlowState state = check_.scopes.assignmentState();
        if (first)
            merged = state;
        else
            merged.meet(state);
        first = false;
    };
    for (;;) {
        check_.expressions.checkCondition(*current->children[0]);
        NullFacts facts = check_.scopes.factsOf(*current->children[0]);
        before = check_.scopes.assignmentState();
        branch(*current->children[1], facts.whenTrue);
        // the next condition or branch runs when this condition was false
        check_.scopes.restoreAssignments(before);
        check_.scopes.applyFacts(facts.whenFalse);
        before = check_.scopes.assignmentState();
        if (current->children.size() < 3) {
            merged.meet(before); // the missing else assigns nothing
            break;
        }
        const SyntaxNode &otherwise = *current->children[2];
        if (otherwise.kind != NodeKind::IfExpression) {
            branch(otherwise, {});
            complete = true;
            break;
        }
        record(otherwise, Ty::Error); // the inner `if` of a chain shares this context
        current = &otherwise;
    }
    check_.scopes.restoreAssignments(merged);
    check_.scopes.forgetAssigned(node); // a `yield` may leave a branch half way
    YieldContext context = body_.function.yields.back();
    body_.function.yields.pop_back();
    return finishYield(context, node, complete);
}

// `x else { ... }`: the value of x, or what the block yields when x is null.
Ty FlowChecker::checkElseBlock(const SyntaxNode &node, Ty hint) {
    bool discarded = body_.discarded == &node;
    body_.discarded = nullptr;
    Ty inner = checkOptionalOperand(*node.children[0], hint, "else");
    YieldContext context{hint.is(TyKind::Optional) ? hint : inner};
    if (inner != Ty::Error) {
        context.result = inner;
        context.seen = true;
    }
    context.softHint = hint == Ty::Error;
    body_.function.yields.push_back(context);
    FlowState before = check_.scopes.assignmentState(); // the block may not run
    bool dropped = false; // a statement whose block may end: there is no value to give
    if (discarded)
        dropped = !checkBlock(*node.children[1], true);
    else
        checkValueBranch(*node.children[1]);
    check_.scopes.restoreAssignments(before);
    check_.scopes.forgetAssigned(*node.children[1]);
    context = body_.function.yields.back();
    body_.function.yields.pop_back();
    if (inner == Ty::Error)
        return Ty::Error;
    if (dropped)
        return context.failed ? Ty::Error : Ty::Void;
    return finishYield(context, node, true);
}

// A loop used as a value collects every `yield` into a new array (zero rounds: empty array).
Ty FlowChecker::checkLoopExpression(const SyntaxNode &node, Ty hint) {
    Ty elementHint = hint.is(TyKind::Array) ? hint.element() : Ty::Error;
    YieldContext context{elementHint};
    context.isLoop = true;
    body_.function.yields.push_back(context);
    if (node.kind == NodeKind::WhileExpression)
        checkWhile(node);
    else if (node.kind == NodeKind::ForExpression)
        checkFor(node);
    else
        checkForEach(node);
    context = body_.function.yields.back();
    body_.function.yields.pop_back();
    if (context.failed)
        return Ty::Error;
    Ty element = context.seen ? context.result : elementHint;
    if (element == Ty::Error) {
        report(DiagnosticCode::TypeMismatch, node,
               "the element type of this loop's array is not known",
               "declare it: `let values : int[] = for (...) { yield ...; };`");
        return Ty::Error;
    }
    return Ty::arrayOf(element);
}

} // namespace saqut::compiler

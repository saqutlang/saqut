// Type checker: opt values and control flow used as a value (DECISIONS.md L-6, L-8). `null`,
// `x ?? y`, `x else { ... }`, a value `if`, loop expressions and `yield`. "May it be null?" is
// never a separate fact: it is the type (opt<T> or not), computed bottom-up.
#include "compiler/TypeChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// The one implicit step: a T may be written where an opt<T> is expected (DECISIONS.md L-6.8).
// A Result<T> also takes a T (success) and an Error (failure), DECISIONS.md L-8.5.
// A subclass where its base class is expected, a class where an interface it implements is
// expected (DECISIONS.md L-7.6); no other implicit conversion.
static bool isClassSubtype(Ty target, Ty actual) {
    if (!target.is(TyKind::Struct) || !actual.is(TyKind::Struct))
        return false;
    const StructInfo *wanted = target.structInfo();
    const StructInfo *given = actual.structInfo();
    if (wanted->classInfo == nullptr || given->classInfo == nullptr)
        return false;
    if (wanted == given) // the same generic class with other type arguments (`Stack<string>`)
        return compilerMutation() == 95; // mutation 95: type arguments are ignored
    if (wanted->classInfo->isInterface)
        return !given->classInfo->isInterface && compilerMutation() != 89 && // mutation 89
               TypeChecker::implementsInterfaceOf(given, wanted);
    return TypeChecker::subclassOf(given, wanted);
}

bool TypeChecker::accepts(Ty target, Ty actual) const {
    if (target == actual || isClassSubtype(target, actual))
        return true;
    if (target.is(TyKind::Result))
        return actual == errorType() || accepts(target.element(), actual);
    return target.is(TyKind::Optional) &&
           (target.element() == actual || isClassSubtype(target.element(), actual)) &&
           compilerMutation() != 46; // mutation 46: no T -> opt<T>
}

Ty TypeChecker::checkNull(const SyntaxNode &node, Ty hint) {
    if (hint.is(TyKind::Optional))
        return hint;
    if (hint == Ty::Error)
        report(DiagnosticCode::TypeMismatch, node, "`null` alone has no type",
               "use it where an opt is expected: `let a : opt<int> = null;`");
    else
        report(DiagnosticCode::TypeMismatch, node,
               "`null` cannot be used as " + tyName(hint) + ": only an opt can be null",
               "declare the type as `opt<" + tyName(hint) + ">`");
    return Ty::Error;
}

// The hint for the left side of `??` / `else`: the opt of what the whole expression must be.
static Ty optionalHint(Ty hint) {
    if (hint == Ty::Error || hint == Ty::Void || hint.is(TyKind::Optional))
        return hint;
    return Ty::optionalOf(hint);
}

// The left side of `??` / `else` must be an opt; returns its inner type (Error if reported).
// A bare `null` there is an error: the result would always be the fallback.
Ty TypeChecker::checkOptionalOperand(const SyntaxNode &node, Ty hint, const char *what) {
    if (node.kind == NodeKind::Null) {
        record(node, Ty::Error);
        report(DiagnosticCode::TypeMismatch, node,
               std::string("`null` alone on the left of `") + what + "` has no type",
               "write the fallback value directly");
        return Ty::Error;
    }
    Ty left = checkValue(node, optionalHint(hint));
    if (left == Ty::Error)
        return Ty::Error;
    if (left.is(TyKind::Result) && std::string(what) == "??")
        return left.element(); // `??` also replaces a failure (DECISIONS.md L-8.2)
    if (!left.is(TyKind::Optional)) {
        report(DiagnosticCode::TypeMismatch, node,
               std::string("the left side of `") + what + "` is never null (it is " + tyName(left) +
                   ")",
               "only an opt value can be null");
        return Ty::Error;
    }
    return left.element();
}

// `x ?? y`: the result has y's type, which is T (never null) or opt<T>.
Ty TypeChecker::checkCoalesce(const SyntaxNode &node, Ty hint) {
    Ty inner = checkOptionalOperand(*node.children[0], hint, "??");
    Ty rightHint = hint.is(TyKind::Optional) ? hint : inner;
    Ty right = checkValue(*node.children[1], rightHint);
    if (inner == Ty::Error || right == Ty::Error)
        return Ty::Error;
    if (right != inner &&
        isClassSubtype(inner, right)) // a subclass of T (DECISIONS.md L-7.6) is a T
        right = inner;
    if (right != inner && right != Ty::optionalOf(inner)) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "the fallback of `??` must be " + tyName(inner) + ", found " + tyName(right));
        return Ty::Error;
    }
    return right;
}

// `x == null` / `x != null`: x must be an opt; nothing else compares with null.
Ty TypeChecker::checkNullComparison(const SyntaxNode &node) {
    bool nullOnLeft = node.children[0]->kind == NodeKind::Null;
    const SyntaxNode &value = *node.children[nullOnLeft ? 1 : 0];
    const SyntaxNode &null = *node.children[nullOnLeft ? 0 : 1];
    Ty type = checkValue(value, Ty::Error);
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
void TypeChecker::unifyYield(YieldContext &context, const SyntaxNode &at, Ty type) {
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

bool TypeChecker::checkYield(const SyntaxNode &node) {
    if (body_.function.yields.empty()) {
        report(DiagnosticCode::InvalidOperandType, node,
               "`yield` is only allowed inside a value if, else block or loop",
               "use `return` to leave the function");
        if (!node.children.empty())
            checkValue(*node.children[0], Ty::Error);
        return true;
    }
    if (node.children.empty())
        return !body_.function.yields.back()
                    .isLoop; // a yield without a value: the parser reported it
    YieldContext &context = body_.function.yields.back();
    Ty type = checkValue(*node.children[0], context.hint);
    unifyYield(context, node, type);
    return !context.isLoop; // in a loop `yield` adds an element and goes on
}

// The result of a value `if` / `else`: the branches' common type, opt when a branch may be
// missing. A context where no branch yielded takes the hint (every branch left another way).
Ty TypeChecker::finishYield(const YieldContext &context, const SyntaxNode &node, bool complete) {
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
void TypeChecker::checkValueBranch(const SyntaxNode &block) {
    if (!checkBlock(block, true))
        report(DiagnosticCode::MissingReturn, block,
               "this branch does not give a value: end it with `yield`",
               "every path of a value `if` ends with `yield`, `return`, `break` or `continue`");
}

Ty TypeChecker::checkIfExpression(const SyntaxNode &node, Ty hint) {
    body_.function.yields.push_back({hint});
    const SyntaxNode *current = &node;
    bool complete = false;
    // Every branch ends with yield/return/break, so each one "reaches" the end through its yield;
    // the late locals assigned after the expression are those every branch assigned.
    std::vector<bool> before = assignmentState();
    std::vector<bool> merged;
    bool first = true;
    auto branch = [&](const SyntaxNode &block) {
        restoreAssignments(before);
        checkValueBranch(block);
        std::vector<bool> state = assignmentState();
        if (first)
            merged = state;
        else
            for (size_t i = 0; i < merged.size() && i < state.size(); ++i)
                merged[i] = merged[i] && state[i];
        first = false;
    };
    for (;;) {
        checkCondition(*current->children[0]);
        before = assignmentState();
        branch(*current->children[1]);
        if (current->children.size() < 3) {
            for (size_t i = 0; i < merged.size() && i < before.size(); ++i)
                merged[i] = merged[i] && before[i]; // the missing else assigns nothing
            break;
        }
        const SyntaxNode &otherwise = *current->children[2];
        if (otherwise.kind != NodeKind::IfExpression) {
            branch(otherwise);
            complete = true;
            break;
        }
        record(otherwise, Ty::Error); // the inner `if` of a chain shares this context
        current = &otherwise;
    }
    restoreAssignments(merged);
    YieldContext context = body_.function.yields.back();
    body_.function.yields.pop_back();
    return finishYield(context, node, complete);
}

// `x else { ... }`: the value of x, or what the block yields when x is null.
Ty TypeChecker::checkElseBlock(const SyntaxNode &node, Ty hint) {
    Ty inner = checkOptionalOperand(*node.children[0], hint, "else");
    YieldContext context{hint.is(TyKind::Optional) ? hint : inner};
    if (inner != Ty::Error) {
        context.result = inner;
        context.seen = true;
    }
    body_.function.yields.push_back(context);
    std::vector<bool> before = assignmentState(); // the block may not run
    checkValueBranch(*node.children[1]);
    restoreAssignments(before);
    context = body_.function.yields.back();
    body_.function.yields.pop_back();
    if (inner == Ty::Error)
        return Ty::Error;
    return finishYield(context, node, true);
}

// A loop used as a value collects every `yield` into a new array (zero rounds: empty array).
Ty TypeChecker::checkLoopExpression(const SyntaxNode &node, Ty hint) {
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

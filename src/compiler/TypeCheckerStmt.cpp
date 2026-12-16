// Type checker: statements (issue #312). `checkStatement` returns true when control never falls
// through the statement; that drives the "missing return" analysis.
#include "compiler/CompilerMutation.h"
#include "compiler/TypeChecker.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

bool TypeChecker::checkBlock(const SyntaxNode &node, bool newScope) {
    if (newScope)
        pushScope();
    bool terminated = false;
    for (const SyntaxNode *statement : node.children)
        terminated = checkStatement(*statement) || terminated;
    if (newScope)
        popScope();
    return terminated;
}

void TypeChecker::checkCondition(const SyntaxNode &node) {
    Ty type = checkValue(node, Ty::Bool);
    if (type != Ty::Bool && type != Ty::Error)
        report(DiagnosticCode::ConditionNotBool, node,
               "a condition must be bool, found " + std::string(tyName(type)),
               "write the comparison explicitly, for example `x != 0`");
}

// let/const: every declarator needs a type and an initializer in this milestone.
void TypeChecker::checkDeclaration(const SyntaxNode &node) {
    bool isConst = node.kind == NodeKind::Const;
    for (const SyntaxNode *declarator : node.children) {
        if (declarator->children.empty())
            continue; // the parser reported the broken declarator
        Ty declared = resolveType(*declarator->children[0]);
        if (declared == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, *declarator, "a variable cannot have type void");
            declared = Ty::Error;
        }
        if (declarator->children.size() < 2) {
            report(DiagnosticCode::UninitializedVariable, *declarator,
                   "variable `" + std::string(declarator->text) + "` needs an initializer",
                   "uninitialized variables are not supported yet");
        } else {
            Ty actual = checkValue(*declarator->children[1], declared);
            if (actual != Ty::Error && declared != Ty::Error && actual != declared)
                report(DiagnosticCode::TypeMismatch, *declarator->children[1],
                       "cannot initialize " + std::string(tyName(declared)) + " variable `" +
                           std::string(declarator->text) + "` with " + tyName(actual),
                       "convert explicitly with `as`");
        }
        // The initializer is checked before the name enters scope: `let x : int = x;` is an error.
        declare(*declarator, std::string(declarator->text), {declared, isConst, false});
    }
}

void TypeChecker::checkAssignment(const SyntaxNode &node) {
    const SyntaxNode &target = *node.children[0];
    if (target.kind != NodeKind::Name) {
        report(DiagnosticCode::NotSupportedYet, target,
               "only local variables can be assigned yet");
        checkValue(*node.children[1], Ty::Error);
        return;
    }
    const Symbol *symbol = lookup(std::string(target.text));
    if (symbol == nullptr) {
        report(DiagnosticCode::UndefinedName, target, "unknown name `" + std::string(target.text) + "`");
        checkValue(*node.children[1], Ty::Error);
        return;
    }
    record(target, symbol->type);
    if (symbol->isConst && compilerMutation() != 21)
        report(DiagnosticCode::AssignToConst, target,
               "cannot assign to `" + std::string(target.text) + "`: it is declared const",
               "declare it with `let` if it has to change");
    else if (symbol->isParameter)
        report(DiagnosticCode::AssignToParameter, target,
               "cannot assign to parameter `" + std::string(target.text) + "`",
               "copy it into a local variable first");
    Ty value = checkValue(*node.children[1], symbol->type);
    if (value == Ty::Error || symbol->type == Ty::Error)
        return;
    if (node.text == "=") {
        if (value != symbol->type)
            report(DiagnosticCode::TypeMismatch, *node.children[1],
                   "cannot assign " + std::string(tyName(value)) + " to " + tyName(symbol->type) +
                       " variable `" + std::string(target.text) + "`",
                   "convert explicitly with `as`");
        return;
    }
    std::string op(node.text.substr(0, node.text.size() - 1)); // `+=` -> `+`
    Ty result = binaryResult(node, op, symbol->type, value);
    if (result != Ty::Error && result != symbol->type)
        report(DiagnosticCode::TypeMismatch, node, "invalid compound assignment");
}

bool TypeChecker::checkIf(const SyntaxNode &node) {
    if (node.children[0]->kind == NodeKind::Let || node.children[0]->kind == NodeKind::Const) {
        report(DiagnosticCode::NotSupportedYet, *node.children[0], "`if let` is not supported yet");
        return false;
    }
    checkCondition(*node.children[0]);
    bool thenTerminates = checkBlock(*node.children[1], true);
    if (node.children.size() < 3)
        return false;
    const SyntaxNode &otherwise = *node.children[2];
    bool elseTerminates = otherwise.kind == NodeKind::Block ? checkBlock(otherwise, true)
                                                            : checkIf(otherwise);
    return thenTerminates && elseTerminates;
}

void TypeChecker::checkWhile(const SyntaxNode &node) {
    checkCondition(*node.children[0]);
    ++loopDepth_;
    checkBlock(*node.children[1], true);
    --loopDepth_;
}

// for (init; condition; step) { body }: the initializer's variable lives in a scope of its own.
void TypeChecker::checkFor(const SyntaxNode &node) {
    pushScope();
    const SyntaxNode &init = *node.children[0];
    if (init.kind != NodeKind::Missing)
        checkStatement(init);
    const SyntaxNode &condition = *node.children[1];
    if (condition.kind != NodeKind::Missing)
        checkCondition(condition);
    const SyntaxNode &step = *node.children[2];
    if (step.kind != NodeKind::Missing)
        checkStatement(step);
    ++loopDepth_;
    checkBlock(*node.children[3], true);
    --loopDepth_;
    popScope();
}

void TypeChecker::checkReturn(const SyntaxNode &node) {
    Ty expected = current_->returnType;
    if (node.children.empty()) {
        if (expected != Ty::Void && expected != Ty::Error)
            report(DiagnosticCode::ReturnTypeMismatch, node,
                   "function `" + current_->name + "` must return " + tyName(expected));
        return;
    }
    Ty actual = checkValue(*node.children[0], expected);
    if (expected == Ty::Void) {
        report(DiagnosticCode::ReturnTypeMismatch, node,
               "function `" + current_->name + "` returns void and cannot return a value");
    } else if (actual != Ty::Error && expected != Ty::Error && actual != expected) {
        report(DiagnosticCode::ReturnTypeMismatch, node,
               "function `" + current_->name + "` returns " + tyName(expected) + ", found " +
                   tyName(actual),
               "convert explicitly with `as`");
    }
}

// for-each (#311 step 10, #309 round 5). Arrays do not exist in this milestone, so the loop can never
// be compiled: the sequence is reported as unsupported. The rules that need no array are checked
// for real: the variable is declared with its type and const-ness, so assigning to a `const`
// loop variable is an error already (the deferred #311 test). The element-type match (round 5,
// rule 1) needs an array type and waits for it.
void TypeChecker::checkForEach(const SyntaxNode &node) {
    pushScope();
    Ty declared = resolveType(*node.children[0]);
    checkValue(*node.children[1], Ty::Error);
    report(DiagnosticCode::NotSupportedYet, *node.children[1],
           "for-each needs an array, and arrays are not supported yet");
    declare(node, std::string(node.text), {declared, node.isConst, false});
    ++loopDepth_;
    checkBlock(*node.children[2], true);
    --loopDepth_;
    popScope();
}

bool TypeChecker::checkStatement(const SyntaxNode &node) {
    switch (node.kind) {
    case NodeKind::Let:
    case NodeKind::Const:
        checkDeclaration(node);
        return false;
    case NodeKind::Assignment:
        checkAssignment(node);
        return false;
    case NodeKind::ExpressionStatement:
        checkExpression(*node.children[0], Ty::Error);
        return false;
    case NodeKind::Block:
        return checkBlock(node, true);
    case NodeKind::IfStatement:
        return checkIf(node);
    case NodeKind::WhileStatement:
        checkWhile(node);
        return false;
    case NodeKind::ForStatement:
        checkFor(node);
        return false;
    case NodeKind::Return:
        checkReturn(node);
        return true;
    case NodeKind::Break:
    case NodeKind::Continue:
        if (loopDepth_ == 0)
            report(DiagnosticCode::JumpOutsideLoop, node,
                   std::string("`") + (node.kind == NodeKind::Break ? "break" : "continue") +
                       "` is only allowed inside a loop");
        return true;
    case NodeKind::EmptyStatement:
    case NodeKind::ErrorStatement:
        return false;
    case NodeKind::ForEachStatement:
        checkForEach(node);
        return false;
    case NodeKind::Function:
        report(DiagnosticCode::NotSupportedYet, node, "nested functions are not supported");
        return false;
    default:
        report(DiagnosticCode::NotSupportedYet, node, "this statement is not supported yet");
        return false;
    }
}

} // namespace saqut::compiler

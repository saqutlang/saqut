// StatementEmitter: see StatementEmitter.h.
#include "compiler/emit/StatementEmitter.h"
#include "compiler/emit/ArrayEmitter.h"
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/ChoiceEmitter.h"
#include "compiler/emit/ConstructorEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/ForEachEmitter.h"
#include "compiler/emit/GlobalEmitter.h"
#include "compiler/emit/LambdaEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/LockEmitter.h"
#include "compiler/emit/LoopEmitter.h"
#include "compiler/emit/OperatorEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/SpawnEmitter.h"
#include "compiler/emit/StructEmitter.h"
#include "compiler/emit/SwitchEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

void StatementEmitter::emitStatement(const SyntaxNode &node) {
    if (state_.terminated) {
        // Code after return/break/continue is unreachable but still has to live in a block.
        hir::Block *dead = builder_.appendBlock(context_.uniqueName("dead"));
        builder_.setInsertionBlock(dead);
        state_.terminated = false;
    }
    context_.locate(node);
    switch (node.kind) {
    case NodeKind::Let:
    case NodeKind::Const:
        emitDeclaration(node);
        break;
    case NodeKind::Assignment:
        emitAssignment(node);
        break;
    case NodeKind::ExpressionStatement: {
        Val value = expressions_.emitExpression(*node.children[0]);
        if (compilerMutation() != 10) // mutation 10: an unused owned result leaks
            counting_.releaseIfOwned(value);
        break;
    }
    case NodeKind::Block:
        emitBlock(node, true);
        break;
    case NodeKind::IfStatement:
        loops_.emitIf(node);
        break;
    case NodeKind::WhileStatement:
        loops_.emitWhile(node);
        break;
    case NodeKind::ForStatement:
        loops_.emitFor(node);
        break;
    case NodeKind::ForEachStatement:
        forEach_.emitForEach(node);
        break;
    case NodeKind::SwitchStatement:
        switches_.emitSwitchStatement(node);
        break;
    case NodeKind::LockStatement:
        locks_.emitLock(node);
        break;
    case NodeKind::Defer:
        lambdas_.emitDefer(node);
        break;
    case NodeKind::SpawnStatement:
        spawns_.emitSpawn(node);
        break;
    case NodeKind::Return:
        emitReturn(node);
        break;
    case NodeKind::Yield:
        choices_.emitYield(node);
        break;
    case NodeKind::Break:
        emitJump(true);
        break;
    case NodeKind::Continue:
        emitJump(false);
        break;
    default:
        break; // EmptyStatement
    }
}

void StatementEmitter::emitBlock(const SyntaxNode &node, bool newScope) {
    if (newScope)
        scopes_.pushScope();
    for (const SyntaxNode *statement : node.children)
        emitStatement(*statement);
    if (newScope)
        scopes_.popScope();
}

void StatementEmitter::emitDeclaration(const SyntaxNode &node) {
    for (const SyntaxNode *declarator : node.children) {
        Ty type = context_.typeOf(*declarator); // the declared type
        std::string name(declarator->text);
        if (declarator->children.size() < 2 && program_.boxedDeclarations.count(declarator) != 0) {
            context_.locate(*declarator);
            state_.scopes.back().names[name] =
                cells_.makeCell(type, {nullptr, Own::Plain, type}, name);
            continue;
        }
        if (declarator->children.size() < 2) {
            // A late local (DECISIONS.md K-10): the slot is reset to its placeholder ("" or null)
            // here, so the first assignment's "release the old value" meets the placeholder, also
            // when a loop comes back to this declaration after the previous round released the
            // value.
            hir::Var *variable = locals_.declareLocal(type, name);
            builder_.setVariableDebugName(variable, name);
            context_.locate(*declarator);
            Ty slot = slotTypeOf(type);
            if (compilerMutation() ==
                52) { // mutation 52: the slot keeps the previous round's value
            } else if (slot == Ty::String) {
                builder_.assignTo(builder_.stringConst(""), variable);
            } else {
                builder_.assignTo(builder_.copy(types_.hirType(slot), types_.zeroValue(slot)),
                                  variable);
            }
            state_.scopes.back().names[name] = {variable, type};
            locals_.keepReference(variable, type, locals_.declaredType(*declarator));
            continue;
        }
        Val value =
            conversions_.convertTo(expressions_.emitExpression(*declarator->children[1]), type);
        if (program_.boxedDeclarations.count(declarator) != 0) {
            context_.locate(*declarator);
            state_.scopes.back().names[name] = cells_.makeCell(type, value, name);
            continue;
        }
        hir::Var *variable = locals_.declareLocal(type, name);
        builder_.setVariableDebugName(variable, name);
        context_.locate(*declarator);
        locals_.storeIntoVariable(variable, value, true);
        // mutation 18: a local that shadows an outer name is never released
        bool skipRelease = compilerMutation() == 18 && scopes_.findBinding(name) != nullptr;
        state_.scopes.back().names[name] = {variable, type};
        if (!skipRelease)
            locals_.keepReference(variable, type, locals_.declaredType(*declarator));
    }
}

void StatementEmitter::emitAssignment(const SyntaxNode &node) {
    if (node.children[0]->kind == NodeKind::Index) {
        arrays_.emitIndexAssignment(node);
        return;
    }
    if (node.children[0]->kind == NodeKind::Member) {
        structs_.emitFieldAssignment(node);
        return;
    }
    auto global = program_.valueReads.find(node.children[0]);
    if (global != program_.valueReads.end() && !global->second->inlined) {
        globals_.emitGlobalAssignment(node, *global->second);
        return;
    }
    const Binding *binding = scopes_.findBinding(std::string(node.children[0]->text));
    auto *variable = static_cast<hir::Var *>(binding->value); // null for a captured name
    Val current{};
    Val value;
    if (node.text != "=" && expressions_.assignsTarget(*node.children[1], *node.children[0]))
        std::tie(current, value) = expressions_.emitAfterTarget(
            [&] { return scopes_.readBinding(*binding); }, *node.children[1]);
    else
        value = expressions_.emitExpression(*node.children[1]);
    // a narrowed opt target: the operator works on the value, the result is wrapped again
    bool narrowed = program_.narrowedCompounds.count(&node) != 0;
    Ty operandType = narrowed ? context_.concrete(binding->type).element() : binding->type;
    value = conversions_.convertTo(value, operandType);
    context_.locate(node);
    if (node.text != "=") {
        std::string op(node.text.substr(0, node.text.size() - 1));
        if (compilerMutation() == 24) // mutation 24: `x op= y` behaves like `x = y`
            op.clear();
        if (!op.empty()) {
            if (current.value == nullptr)
                current = scopes_.readBinding(*binding);
            if (narrowed)
                current = choices_.unwrapNarrowed(current, context_.concrete(binding->type));
            Val combined = operators_.applyBinary(op, operandType, current, value);
            counting_.releaseIfOwned(value);
            counting_.releaseIfOwned(current);
            value = conversions_.convertTo(combined, binding->type);
        }
    }
    if (binding->cell)
        cells_.storeIntoCell(*binding, value);
    else if (binding->capture >= 0)
        lambdas_.storeIntoCapture(*binding, value);
    else
        locals_.storeIntoVariable(variable, value, false);
}

// Rule 9: a borrowed value is retained so the caller receives +1. Rule 12: return releases every
// string local declared so far (all enclosing scopes), after the result has been secured.
void StatementEmitter::emitReturn(const SyntaxNode &node) {
    if (state_.constructing !=
        nullptr) { // `return;` in a constructor: the fields so far are complete
        constructors_.emitConstructorReturn();
        return;
    }
    if (node.children.empty()) {
        if (compilerMutation() != 7)
            scopes_.releaseScopes(0);
        Ty returnType = context_.concrete(state_.info->returnType);
        if (returnType.is(TyKind::Result)) // `Result<void>`: the zero struct is success
            builder_.ret(types_.zeroValue(returnType));
        else
            builder_.retVoid();
        state_.terminated = true;
        return;
    }
    Val value = conversions_.convertTo(expressions_.emitExpression(*node.children[0]),
                                       context_.concrete(state_.info->returnType));
    context_.locate(node);
    hir::Value *result = value.value;
    if (isReferenceTy(value.type)) {
        if (value.own == Own::Borrowed && compilerMutation() != 6) // mutation 6
            counting_.retainValue(value);
        // read the pointer into a temporary first: the variable it came from may be released below
        if (value.value->vkind == hir::ValueKind::Var)
            result = counting_.aliasOf(value.type, value.value, "result");
    }
    if (compilerMutation() != 7) // mutation 7: return leaks the locals
        scopes_.releaseScopes(0);
    builder_.ret(result);
    state_.terminated = true;
}

// Rule 8: break/continue release the locals of the scopes they leave (not the loop's own
// for-scope).
void StatementEmitter::emitJump(bool isBreak) {
    const Loop &loop = state_.loops.back();
    bool skipRelease =
        (isBreak && compilerMutation() == 5) || (!isBreak && compilerMutation() == 11);
    if (!skipRelease)
        scopes_.releaseScopes(loop.scopeDepth);
    if (!isBreak && loop.continueIsBackEdge)
        flow_.emitSafepoint();
    builder_.br(isBreak ? loop.breakTarget : loop.continueTarget);
    state_.terminated = true;
}

} // namespace saqut::compiler::emit

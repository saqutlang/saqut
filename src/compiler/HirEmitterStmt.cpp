// HIR generation: statements (issue #312, #333). Scopes, loops and early exits carry the RC rules
// 7, 8 and 12: whoever leaves a scope releases the reference locals declared in it.
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"
#include "runtime/config.h"
#include "runtime/cycles.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

// Innermost declaration first: a shadowing local hides the outer one (#332).
const HirEmitter::Binding *HirEmitter::findBinding(const std::string &name) const {
    if (compilerMutation() == 17) { // mutation 17: the outermost declaration wins
        for (const Scope &scope : state_.scopes) {
            auto found = scope.names.find(name);
            if (found != scope.names.end())
                return &found->second;
        }
        return nullptr;
    }
    for (auto it = state_.scopes.rbegin(); it != state_.scopes.rend(); ++it) {
        auto found = it->names.find(name);
        if (found != it->names.end())
            return &found->second;
    }
    return nullptr;
}

void HirEmitter::startBlock(hir::Block *block) {
    builder_.placeBlock(block);
    builder_.setInsertionBlock(block);
    state_.terminated = false;
}

hir::Block *HirEmitter::useLazy(LazyBlock &lazy) {
    if (lazy.block == nullptr)
        lazy.block = builder_.declareBlock(lazy.name);
    return lazy.block;
}

// Rule 7: the end of a scope releases its string locals, unless control already left through a
// return/break/continue (those released them on their own way out).
void HirEmitter::popScope() {
    if (!state_.terminated && compilerMutation() != 4) // mutation 4: scope end releases nothing
        releaseScopes(state_.scopes.size() - 1);
    state_.scopes.pop_back();
}

void HirEmitter::emitBlock(const SyntaxNode &node, bool newScope) {
    if (newScope)
        pushScope();
    for (const SyntaxNode *statement : node.children)
        emitStatement(*statement);
    if (newScope)
        popScope();
}

void HirEmitter::emitStatement(const SyntaxNode &node) {
    if (state_.terminated) {
        // Code after return/break/continue is unreachable but still has to live in a block.
        hir::Block *dead = builder_.appendBlock(uniqueName("dead"));
        builder_.setInsertionBlock(dead);
        state_.terminated = false;
    }
    locate(node);
    switch (node.kind) {
    case NodeKind::Let:
    case NodeKind::Const:
        emitDeclaration(node);
        break;
    case NodeKind::Assignment:
        emitAssignment(node);
        break;
    case NodeKind::ExpressionStatement: {
        Val value = emitExpression(*node.children[0]);
        if (compilerMutation() != 10) // mutation 10: an unused owned result leaks
            releaseIfOwned(value);
        break;
    }
    case NodeKind::Block:
        emitBlock(node, true);
        break;
    case NodeKind::IfStatement:
        emitIf(node);
        break;
    case NodeKind::WhileStatement:
        emitWhile(node);
        break;
    case NodeKind::ForStatement:
        emitFor(node);
        break;
    case NodeKind::ForEachStatement:
        emitForEach(node);
        break;
    case NodeKind::SwitchStatement:
        emitSwitchStatement(node);
        break;
    case NodeKind::LockStatement:
        emitLock(node);
        break;
    case NodeKind::SpawnStatement:
        emitSpawn(node);
        break;
    case NodeKind::Return:
        emitReturn(node);
        break;
    case NodeKind::Yield:
        emitYield(node);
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

void HirEmitter::emitDeclaration(const SyntaxNode &node) {
    for (const SyntaxNode *declarator : node.children) {
        Ty type = typeOf(*declarator); // the declared type
        std::string name(declarator->text);
        if (declarator->children.size() < 2 && program_.boxedDeclarations.count(declarator) != 0) {
            locate(*declarator);
            state_.scopes.back().names[name] = makeCell(type, {nullptr, Own::Plain, type}, name);
            continue;
        }
        if (declarator->children.size() < 2) {
            // A late local (DECISIONS.md K-10): the slot is reset to its placeholder ("" or null)
            // here, so the first assignment's "release the old value" meets the placeholder, also
            // when a loop comes back to this declaration after the previous round released the
            // value.
            hir::Var *variable = declareLocal(type, name);
            builder_.setVariableDebugName(variable, name);
            locate(*declarator);
            Ty slot = slotTypeOf(type);
            if (compilerMutation() ==
                52) { // mutation 52: the slot keeps the previous round's value
            } else if (slot == Ty::String) {
                builder_.assignTo(builder_.stringConst(""), variable);
            } else {
                builder_.assignTo(builder_.copy(hirType(slot), zeroValue(slot)), variable);
            }
            state_.scopes.back().names[name] = {variable, type};
            keepReference(variable, type, declaredType(*declarator));
            continue;
        }
        Val value = convertTo(emitExpression(*declarator->children[1]), type);
        if (program_.boxedDeclarations.count(declarator) != 0) {
            locate(*declarator);
            state_.scopes.back().names[name] = makeCell(type, value, name);
            continue;
        }
        hir::Var *variable = declareLocal(type, name);
        builder_.setVariableDebugName(variable, name);
        locate(*declarator);
        storeIntoVariable(variable, value, true);
        // mutation 18: a local that shadows an outer name is never released
        bool skipRelease = compilerMutation() == 18 && findBinding(name) != nullptr;
        state_.scopes.back().names[name] = {variable, type};
        if (!skipRelease)
            keepReference(variable, type, declaredType(*declarator));
    }
}

void HirEmitter::emitAssignment(const SyntaxNode &node) {
    if (node.children[0]->kind == NodeKind::Index) {
        emitIndexAssignment(node);
        return;
    }
    if (node.children[0]->kind == NodeKind::Member) {
        emitFieldAssignment(node);
        return;
    }
    auto global = program_.valueReads.find(node.children[0]);
    if (global != program_.valueReads.end() && !global->second->inlined) {
        emitGlobalAssignment(node, *global->second);
        return;
    }
    const Binding *binding = findBinding(std::string(node.children[0]->text));
    auto *variable = static_cast<hir::Var *>(binding->value); // null for a captured name
    Val value = convertTo(emitExpression(*node.children[1]), binding->type);
    locate(node);
    if (node.text != "=") {
        std::string op(node.text.substr(0, node.text.size() - 1));
        if (compilerMutation() == 24) // mutation 24: `x op= y` behaves like `x = y`
            op.clear();
        if (!op.empty()) {
            Val current = readBinding(*binding);
            Val combined = applyBinary(op, binding->type, current, value);
            releaseIfOwned(value);
            if (binding->cell)
                releaseIfOwned(current);
            value = combined;
        }
    }
    if (binding->cell)
        storeIntoCell(*binding, value);
    else if (binding->capture >= 0)
        storeIntoCapture(*binding, value);
    else
        storeIntoVariable(variable, value, false);
}

void HirEmitter::emitIf(const SyntaxNode &node) {
    Val condition = emitExpression(*node.children[0]);
    bool hasElse = node.children.size() > 2;
    LazyBlock end{uniqueName("if.end"), nullptr};
    hir::Block *thenBlock = builder_.declareBlock(uniqueName("then"));
    hir::Block *elseBlock = hasElse ? builder_.declareBlock(uniqueName("else")) : useLazy(end);
    builder_.condBr(condition.value, thenBlock, elseBlock);
    startBlock(thenBlock);
    emitBlock(*node.children[1], true);
    if (!state_.terminated)
        builder_.br(useLazy(end));
    if (hasElse) {
        startBlock(elseBlock);
        const SyntaxNode &otherwise = *node.children[2];
        if (otherwise.kind == NodeKind::Block)
            emitBlock(otherwise, true);
        else
            emitIf(otherwise);
        if (!state_.terminated)
            builder_.br(useLazy(end));
    }
    if (end.block != nullptr)
        startBlock(end.block);
    else
        state_.terminated = true; // both branches left the function or the loop
}

void HirEmitter::emitWhile(const SyntaxNode &node) {
    PollScope pollScope(*this, *node.children[1]);
    if (const SyntaxNode *bound = countedWhileBound(node)) {
        emitCountedLoop(nullptr, *node.children[0], *node.children[1]->children.back(),
                        *node.children[1], true, *bound);
        return;
    }
    hir::Block *condBlock = builder_.declareBlock(uniqueName("while.cond"));
    hir::Block *bodyBlock = builder_.declareBlock(uniqueName("while.body"));
    hir::Block *endBlock = builder_.declareBlock(uniqueName("while.end"));
    builder_.br(condBlock);
    startBlock(condBlock);
    Val condition = emitExpression(*node.children[0]);
    builder_.condBr(condition.value, bodyBlock, endBlock);
    startBlock(bodyBlock);
    state_.loops.push_back({endBlock, condBlock, state_.scopes.size(), true});
    emitBlock(*node.children[1], true);
    if (!state_.terminated) {
        emitSafepoint();
        builder_.br(condBlock);
    }
    state_.loops.pop_back();
    startBlock(endBlock);
}

// for (init; condition; step) { body }: `continue` jumps to the step block. The initializer's
// variables belong to a scope that ends after the loop, so they survive every iteration.
void HirEmitter::emitFor(const SyntaxNode &node) {
    PollScope pollScope(*this, *node.children[3]);
    if (const SyntaxNode *bound = countedBound(node)) {
        emitCountedFor(node, *bound);
        return;
    }
    pushScope();
    if (node.children[0]->kind != NodeKind::Missing)
        emitStatement(*node.children[0]);
    hir::Block *condBlock = builder_.declareBlock(uniqueName("for.cond"));
    hir::Block *bodyBlock = builder_.declareBlock(uniqueName("for.body"));
    hir::Block *stepBlock = builder_.declareBlock(uniqueName("for.step"));
    hir::Block *endBlock = builder_.declareBlock(uniqueName("for.end"));
    builder_.br(condBlock);
    startBlock(condBlock);
    if (node.children[1]->kind == NodeKind::Missing) {
        builder_.br(bodyBlock);
    } else {
        Val condition = emitExpression(*node.children[1]);
        builder_.condBr(condition.value, bodyBlock, endBlock);
    }
    startBlock(bodyBlock);
    state_.loops.push_back({endBlock, stepBlock, state_.scopes.size()});
    emitBlock(*node.children[3], true);
    if (!state_.terminated)
        builder_.br(stepBlock);
    state_.loops.pop_back();
    startBlock(stepBlock);
    if (node.children[2]->kind != NodeKind::Missing)
        emitStatement(*node.children[2]);
    emitSafepoint();
    builder_.br(condBlock);
    startBlock(endBlock);
    popScope();
}

// Rule 9: a borrowed value is retained so the caller receives +1. Rule 12: return releases every
// string local declared so far (all enclosing scopes), after the result has been secured.
void HirEmitter::emitReturn(const SyntaxNode &node) {
    if (state_.constructing != nullptr) { // `return;` in a constructor: the fields so far are complete
        emitConstructorReturn();
        return;
    }
    if (node.children.empty()) {
        if (compilerMutation() != 7)
            releaseScopes(0);
        builder_.retVoid();
        state_.terminated = true;
        return;
    }
    Val value = convertTo(emitExpression(*node.children[0]), concrete(state_.info->returnType));
    locate(node);
    hir::Value *result = value.value;
    if (isReferenceTy(value.type)) {
        if (value.own == Own::Borrowed && compilerMutation() != 6) // mutation 6
            retainValue(value);
        // read the pointer into a temporary first: the variable it came from may be released below
        if (value.value->vkind == hir::ValueKind::Var)
            result = aliasOf(value.type, value.value, "result");
    }
    if (compilerMutation() != 7) // mutation 7: return leaks the locals
        releaseScopes(0);
    builder_.ret(result);
    state_.terminated = true;
}

// Rule 8: break/continue release the locals of the scopes they leave (not the loop's own
// for-scope).
void HirEmitter::emitJump(bool isBreak) {
    const Loop &loop = state_.loops.back();
    bool skipRelease =
        (isBreak && compilerMutation() == 5) || (!isBreak && compilerMutation() == 11);
    if (!skipRelease)
        releaseScopes(loop.scopeDepth);
    if (!isBreak && loop.continueIsBackEdge)
        emitSafepoint();
    builder_.br(isBreak ? loop.breakTarget : loop.continueTarget);
    state_.terminated = true;
}

// Emitted before the loop's condition block: the block that picks the end of the first chunk.
HirEmitter::Chunks HirEmitter::beginChunks(hir::Var *index, hir::Var *length, hir::Block *) {
    Chunks chunks;
    if (rt::preemptDisabled() || state_.pollSuppressed)
        return chunks;
    chunks.active = true;
    hir::Type *longT = hirType(Ty::Long);
    chunks.start = builder_.declareBlock(uniqueName("chunk.start"));
    chunks.done = builder_.declareBlock(uniqueName("chunk.done"));
    chunks.limit =
        builder_.declareVariable(longT, uniqueName("chunk.limit"), builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(chunks.limit);
    builder_.br(chunks.start);
    startBlock(chunks.start);
    hir::Value *wanted = builder_.add(
        longT, index, builder_.constSigned(longT, rt::config::kPreemptChunkIterations));
    hir::Value *fits = builder_.compare(hir::Op::Lt, longT, wanted, length);
    builder_.assignTo(builder_.select(longT, fits, wanted, length), chunks.limit);
    return chunks;
}

hir::Value *HirEmitter::chunkBound(const Chunks &chunks, hir::Var *length) {
    return chunks.active ? static_cast<hir::Value *>(chunks.limit) : length;
}

// The block the inner condition leaves when the chunk is used up: poll, then the next chunk or the
// end.
void HirEmitter::finishChunks(const Chunks &chunks, hir::Var *index, hir::Var *length,
                              hir::Block *end) {
    if (!chunks.active)
        return;
    hir::Type *longT = hirType(Ty::Long);
    // chunks.done is entered when the chunk is used up: decide between the next chunk and the end
    hir::Block *poll = builder_.declareBlock(uniqueName("chunk.poll"));
    startBlock(chunks.done);
    hir::Value *next = index;
    if (compilerMutation() == 181) // mutation 181: the last element of a split loop is skipped
        next = builder_.add(longT, index, builder_.constSigned(longT, 1));
    builder_.condBr(builder_.compare(hir::Op::Lt, longT, next, length), poll, end);
    startBlock(poll);
    if (compilerMutation() != 180) // mutation 180: the outer loop of a split loop never polls
        builder_.safepoint();
    builder_.br(chunks.start);
}

bool HirEmitter::callsFunctionValue(const SyntaxNode &node) {
    if (node.kind == NodeKind::Call && !node.children.empty() &&
        node.children[0]->kind == NodeKind::Name) {
        const Binding *binding = findBinding(std::string(node.children[0]->text));
        if (binding != nullptr && binding->type.is(TyKind::Function))
            return true;
    }
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && callsFunctionValue(*child))
            return true;
    return false;
}

HirEmitter::PollScope::PollScope(HirEmitter &owner, const SyntaxNode &body)
    : emitter(owner), saved(owner.state_.pollSuppressed) {
    bool inStandard =
        owner.state_.info != nullptr && owner.state_.info->module != nullptr && owner.state_.info->module->isStandard;
    // mutation 186: the exemption also applies to loops that call a lambda
    bool exempt = inStandard && compilerMutation() != 187 && // mutation 187: no loop is exempt
                  (compilerMutation() == 186 || !owner.callsFunctionValue(body));
    owner.state_.pollSuppressed = exempt;
}

void HirEmitter::emitSafepoint() {
    if (!rt::preemptDisabled() && !state_.pollSuppressed)
        builder_.safepoint();
}

} // namespace saqut::compiler

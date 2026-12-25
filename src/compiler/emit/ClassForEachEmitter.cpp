// for-each over a class (DECISIONS.md K-161):
//     walker = source.iterator(); while (walker.next()) { key(); value(); body }
// The source and the walker are locals of the loop's scope, so every way out releases them.
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/ForEachEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/ObjectEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::SyntaxNode;

hir::Var *ForEachEmitter::holdObject(Val value, Ty declaredType, const char *name) {
    hir::Var *variable = locals_.declareLocal(value.type, name);
    builder_.markVariableArtificial(variable);
    locals_.storeIntoVariable(variable, value, true);
    locals_.keepReference(variable, value.type, declaredType);
    return variable;
}

// One loop variable: what `method` of the walker gives this round.
void ForEachEmitter::declareWalked(const SyntaxNode &binding, const MethodInfo &method,
                                   hir::Var *walker, Ty walkerType) {
    std::string name(binding.text);
    context_.locate(binding);
    Val item = objects_.emitWalkerCall(method, scopes_.readBinding({walker, walkerType}));
    hir::Var *variable = locals_.declareLocal(item.type, name);
    builder_.setVariableDebugName(variable, name);
    locals_.storeIntoVariable(variable, item, true);
    state_.scopes.back().names[name] = {variable, item.type};
    locals_.keepReference(variable, item.type, item.type);
    cells_.boxLoopVariable(binding, item.type);
}

void ForEachEmitter::emitClassForEach(const SyntaxNode &node) {
    scopes_.pushScope();
    const TypedProgram::ClassLoop &loop = program_.classLoops.at(&node);
    const SyntaxNode &expression = *node.children[1];
    Val source = expressions_.emitExpression(expression);
    source.type = context_.concrete(source.type);
    hir::Var *held = holdObject(source, locals_.declaredType(expression), "each.source");
    context_.locate(node);
    Val made = objects_.emitWalkerCall(*loop.iterator, scopes_.readBinding({held, source.type}));
    hir::Var *walker = holdObject(made, made.type, "each.walker");
    hir::Block *condition = builder_.declareBlock(context_.uniqueName("each.cond"));
    hir::Block *body = builder_.declareBlock(context_.uniqueName("each.body"));
    hir::Block *step = builder_.declareBlock(context_.uniqueName("each.step"));
    hir::Block *end = builder_.declareBlock(context_.uniqueName("each.end"));
    builder_.br(condition);
    flow_.startBlock(condition);
    context_.locate(node);
    if (loop.stale != nullptr && compilerMutation() != 871) { // mutation 871: the panic is in std
        hir::Block *changed = builder_.declareBlock(context_.uniqueName("each.changed"));
        hir::Block *check = builder_.declareBlock(context_.uniqueName("each.check"));
        Val stale =
            objects_.emitWalkerCall(*loop.stale, scopes_.readBinding({walker, made.type}));
        builder_.condBr(stale.value, changed, check);
        flow_.startBlock(changed);
        callSites_.emitPanic(node, 20, state_.siteFile != nullptr); // PANIC_WALK_CHANGED (rt.h)
        flow_.startBlock(check);
        context_.locate(node);
    }
    Val more =
        objects_.emitWalkerCall(*loop.next, scopes_.readBinding({walker, made.type}));
    builder_.condBr(more.value, body, end);
    flow_.startBlock(body);
    hir::Block *next = compilerMutation() == 873 ? end : step; // mutation 873
    state_.loops.push_back({end, next, state_.scopes.size()});
    scopes_.pushScope();
    context_.locate(node);
    if (loop.key != nullptr) {
        declareWalked(node, *loop.key, walker, made.type);
        declareWalked(*node.children[3], *loop.value, walker, made.type);
    } else {
        declareWalked(node, *loop.value, walker, made.type);
    }
    statements_.emitBlock(*node.children[2], false);
    scopes_.popScope();
    if (!state_.terminated)
        builder_.br(step);
    state_.loops.pop_back();
    flow_.startBlock(step);
    if (compilerMutation() != 870) // mutation 870: a walk over a class never polls
        flow_.emitSafepoint();
    builder_.br(condition);
    flow_.startBlock(end);
    scopes_.popScope();
}

} // namespace saqut::compiler::emit

// FlowEmitter: see FlowEmitter.h.
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

void FlowEmitter::startBlock(hir::Block *block) {
    builder_.placeBlock(block);
    builder_.setInsertionBlock(block);
    state_.terminated = false;
}

hir::Block *FlowEmitter::useLazy(LazyBlock &lazy) {
    if (lazy.block == nullptr)
        lazy.block = builder_.declareBlock(lazy.name);
    return lazy.block;
}

// The end block of a value form; when no path reaches it (every branch returned) the code after
// the expression still needs a block of its own.
void FlowEmitter::finishValueForm(LazyBlock &end) {
    if (end.block != nullptr) {
        startBlock(end.block);
        return;
    }
    startBlock(builder_.appendBlock(context_.uniqueName("dead")));
}

hir::Value *FlowEmitter::toIndex(hir::Value *intValue) {
    return builder_.conv(types_.hirType(Ty::Int), intValue, types_.hirType(Ty::Long));
}

hir::Value *FlowEmitter::toInt(hir::Value *longValue) {
    return builder_.conv(types_.hirType(Ty::Long), longValue, types_.hirType(Ty::Int));
}

// Emitted before the loop's condition block: the block that picks the end of the first chunk.
FlowEmitter::Chunks FlowEmitter::beginChunks(hir::Var *index, hir::Var *length, hir::Block *) {
    Chunks chunks;
    if (rt::preemptDisabled() || state_.pollSuppressed)
        return chunks;
    chunks.active = true;
    hir::Type *longT = types_.hirType(Ty::Long);
    chunks.start = builder_.declareBlock(context_.uniqueName("chunk.start"));
    chunks.done = builder_.declareBlock(context_.uniqueName("chunk.done"));
    chunks.limit = builder_.declareVariable(longT, context_.uniqueName("chunk.limit"),
                                            builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(chunks.limit);
    builder_.br(chunks.start);
    startBlock(chunks.start);
    hir::Value *wanted = builder_.add(
        longT, index, builder_.constSigned(longT, rt::config::kPreemptChunkIterations));
    hir::Value *fits = builder_.compare(hir::Op::Lt, longT, wanted, length);
    builder_.assignTo(builder_.select(longT, fits, wanted, length), chunks.limit);
    return chunks;
}

hir::Value *FlowEmitter::chunkBound(const Chunks &chunks, hir::Var *length) {
    return chunks.active ? static_cast<hir::Value *>(chunks.limit) : length;
}

// The block the inner condition leaves when the chunk is used up: poll, then the next chunk or the
// end.
void FlowEmitter::finishChunks(const Chunks &chunks, hir::Var *index, hir::Var *length,
                               hir::Block *end) {
    if (!chunks.active)
        return;
    hir::Type *longT = types_.hirType(Ty::Long);
    // chunks.done is entered when the chunk is used up: decide between the next chunk and the end
    hir::Block *poll = builder_.declareBlock(context_.uniqueName("chunk.poll"));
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

void FlowEmitter::emitSafepoint() {
    if (!rt::preemptDisabled() && !state_.pollSuppressed)
        builder_.safepoint();
}

bool FlowEmitter::callsFunctionValue(const SyntaxNode &node) {
    if (node.kind == NodeKind::Call && !node.children.empty() &&
        node.children[0]->kind == NodeKind::Name) {
        const Binding *binding = scopes_.findBinding(std::string(node.children[0]->text));
        if (binding != nullptr && binding->type.is(TyKind::Function))
            return true;
    }
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && callsFunctionValue(*child))
            return true;
    return false;
}

FlowEmitter::PollScope::PollScope(FlowEmitter &owner, const SyntaxNode &body)
    : emitter(owner), saved(owner.state_.pollSuppressed) {
    bool inStandard = owner.state_.info != nullptr && owner.state_.info->module != nullptr &&
                      owner.state_.info->module->isStandard;
    // mutation 186: the exemption also applies to loops that call a lambda
    bool exempt = inStandard && compilerMutation() != 187 && // mutation 187: no loop is exempt
                  (compilerMutation() == 186 || !owner.callsFunctionValue(body));
    owner.state_.pollSuppressed = exempt;
}

} // namespace saqut::compiler::emit

// GlobalEmitter: see GlobalEmitter.h.
#include "compiler/emit/GlobalEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/OperatorEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/TransferEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <cstdint>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

void GlobalEmitter::declareGlobals() {
    for (const ModuleValueInfo *info : program_.globals) {
        std::string symbol = "sqt." + info->module->symbolPrefix() + info->name;
        globalVariables_[info] = builder_.declareGlobal(symbol, types_.hirType(info->type));
    }
}

Val GlobalEmitter::readGlobal(const ModuleValueInfo &info) {
    hir::Instruction *load = builder_.globalLoad(globalVariables_.at(&info));
    bool reference = isReferenceTy(info.type);
    Val value{load, reference ? Own::Borrowed : Own::Plain, info.type};
    // Any call may assign the global and drop the value under a borrowed read: it is treated like
    // a container read (rules 1 and 2). Mutation 112: it is not.
    // A `const` handle keeps its object until every thread has ended (main releases the globals
    // after it has waited): a read needs no count of its own, and no atomic pair per operation.
    value.fromContainer =
        reference && !(info.isConst && isHandleTy(info.type)) && compilerMutation() != 112;
    return value;
}

// Rule 6: a borrowed value is retained before a global keeps it. Rule 11: take the new value,
// store it, then release the old one. The first store (initialization) has no old value: the
// global is still zero.
void GlobalEmitter::storeIntoGlobal(const ModuleValueInfo &info, Val value, bool isInitialization) {
    hir::GlobalVariable *global = globalVariables_.at(&info);
    if (!isReferenceTy(info.type)) {
        builder_.globalStore(global, value.value);
        return;
    }
    if (value.own == Own::Borrowed && compilerMutation() != 109) // mutation 109
        counting_.retainValue(value);
    if (isInitialization) {
        builder_.globalStore(global, value.value);
        return;
    }
    hir::Instruction *old = builder_.globalLoad(global);
    builder_.globalStore(global, value.value);
    if (compilerMutation() != 108) // mutation 108: the old value leaks
        builder_.release(types_.hirType(info.type), old);
}

void GlobalEmitter::emitGlobalAssignment(const frontend::SyntaxNode &node,
                                         const ModuleValueInfo &info) {
    Val current{};
    Val value;
    if (node.text != "=" && expressions_.assignsTarget(*node.children[1], *node.children[0]))
        std::tie(current, value) =
            expressions_.emitAfterTarget([&] { return readGlobal(info); }, *node.children[1]);
    else
        value = expressions_.emitExpression(*node.children[1]);
    value = conversions_.convertTo(value, info.type);
    context_.locate(node);
    if (node.text != "=") {
        std::string op(node.text.substr(0, node.text.size() - 1));
        if (current.value == nullptr)
            current = readGlobal(info);
        Val combined = operators_.applyBinary(op, info.type, current, value);
        counting_.releaseIfOwned(value);
        counting_.releaseIfOwned(current);
        value = combined;
    }
    storeIntoGlobal(info, value, false);
}

// `sqt.init_globals`: every initializer, in order, each in a scope of its own so that its
// temporaries are released before the next one runs.
void GlobalEmitter::emitGlobalInitializers() {
    if (program_.globals.empty())
        return;
    initializer_ = builder_.declareFunction("sqt.init_globals", builder_.voidType(), {});
    state_ = {};
    builder_.beginFunction(initializer_);
    for (const ModuleValueInfo *info : program_.globals) {
        state_.info = info->module->initializer.get();
        context_.locate(*info->node);
        scopes_.pushScope();
        Val value = conversions_.convertTo(expressions_.emitExpression(*info->value), info->type);
        context_.locate(*info->node);
        if (info->value->kind == frontend::NodeKind::ShareArgument) { // frozen like a local `share`
            frontend::LineColumn position =
                context_.fileOf(*info->value).lineColumn(info->value->span.begin);
            hir::Type *intT = types_.hirType(Ty::Int);
            hir::Value *bits = builder_.refBits(types_.hirType(value.type), value.value);
            transfers_.markShareable(types_.hirType(value.type));
            builder_.callRuntime(
                builder_.voidType(), "rt_share_freeze",
                {bits, builder_.stringConst(context_.fileOf(*info->value).name()),
                 builder_.constSigned(intT, static_cast<int64_t>(position.line)),
                 builder_.constSigned(intT, static_cast<int64_t>(position.column))});
        }
        storeIntoGlobal(*info, value, true);
        if (info->isConst && info->type == Ty::String) // every thread may read it (K-126/3)
            builder_.callRuntime(
                builder_.voidType(), "rt_string_immortalize",
                {builder_.refBits(types_.hirType(info->type),
                                  builder_.globalLoad(globalVariables_.at(info)))});
        scopes_.popScope();
    }
    builder_.retVoid();
    roots_.instrument(initializer_);
    builder_.endFunction();
}

// After `main`: the reference globals, last initialized first.
void GlobalEmitter::releaseGlobals() {
    if (compilerMutation() == 110) // mutation 110: the globals are never released (leak)
        return;
    for (size_t i = program_.globals.size(); i-- > 0;) {
        const ModuleValueInfo &info = *program_.globals[i];
        if (!isReferenceTy(info.type))
            continue;
        builder_.release(types_.hirType(info.type),
                         builder_.globalLoad(globalVariables_.at(&info)));
    }
}

} // namespace saqut::compiler::emit

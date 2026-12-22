// HIR generation: module-level variables (DECISIONS.md K-72, L-11.3-11.5). Every global that is
// not an inlined literal const is a `global T @name`. One function, `sqt.init_globals`, runs all
// the initializers (modules by import dependency, then source order) and `main`'s wrapper calls it
// first. When `main` returns, the reference globals are released in reverse order. The backend
// knows no order and checks nothing: the checker proved no global is read before it is set.
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

void HirEmitter::declareGlobals() {
    for (const ModuleValueInfo *info : program_.globals) {
        std::string symbol = "sqt." + info->module->symbolPrefix() + info->name;
        globals_[info] = builder_.declareGlobal(symbol, hirType(info->type));
    }
}

HirEmitter::Val HirEmitter::readGlobal(const ModuleValueInfo &info) {
    hir::Instruction *load = builder_.globalLoad(globals_.at(&info));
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
void HirEmitter::storeIntoGlobal(const ModuleValueInfo &info, Val value, bool isInitialization) {
    hir::GlobalVariable *global = globals_.at(&info);
    if (!isReferenceTy(info.type)) {
        builder_.globalStore(global, value.value);
        return;
    }
    if (value.own == Own::Borrowed && compilerMutation() != 109) // mutation 109
        retainValue(value);
    if (isInitialization) {
        builder_.globalStore(global, value.value);
        return;
    }
    hir::Instruction *old = builder_.globalLoad(global);
    builder_.globalStore(global, value.value);
    if (compilerMutation() != 108) // mutation 108: the old value leaks
        builder_.release(hirType(info.type), old);
}

void HirEmitter::emitGlobalAssignment(const frontend::SyntaxNode &node,
                                      const ModuleValueInfo &info) {
    Val value = convertTo(emitExpression(*node.children[1]), info.type);
    locate(node);
    if (node.text != "=") {
        std::string op(node.text.substr(0, node.text.size() - 1));
        Val current = readGlobal(info);
        Val combined = applyBinary(op, info.type, current, value);
        releaseIfOwned(value);
        value = combined;
    }
    storeIntoGlobal(info, value, false);
}

// `sqt.init_globals`: every initializer, in order, each in a scope of its own so that its
// temporaries are released before the next one runs.
void HirEmitter::emitGlobalInitializers() {
    if (program_.globals.empty())
        return;
    initializer_ = builder_.declareFunction("sqt.init_globals", builder_.voidType(), {});
    scopes_.clear();
    loops_.clear();
    terminated_ = false;
    parameterCopies_.clear();
    environment_ = nullptr;
    shape_ = nullptr;
    self_ = nullptr;
    constructing_ = nullptr;
    bindings_.clear();
    fileName_ = nullptr;
    siteFile_ = siteLine_ = siteColumn_ = nullptr;
    builder_.beginFunction(initializer_);
    for (const ModuleValueInfo *info : program_.globals) {
        info_ = info->module->initializer.get();
        locate(*info->node);
        pushScope();
        Val value = convertTo(emitExpression(*info->value), info->type);
        locate(*info->node);
        if (info->value->kind == frontend::NodeKind::ShareArgument) { // frozen like a local `share`
            frontend::LineColumn position =
                fileOf(*info->value).lineColumn(info->value->span.begin);
            hir::Type *intT = hirType(Ty::Int);
            hir::Value *bits = builder_.refBits(hirType(value.type), value.value);
            markShareable(hirType(value.type));
            builder_.callRuntime(
                builder_.voidType(), "rt_share_freeze",
                {bits, builder_.stringConst(fileOf(*info->value).name()),
                 builder_.constSigned(intT, static_cast<int64_t>(position.line)),
                 builder_.constSigned(intT, static_cast<int64_t>(position.column))});
        }
        storeIntoGlobal(*info, value, true);
        if (info->isConst && info->type == Ty::String) // every thread may read it (K-126/3)
            builder_.callRuntime(
                builder_.voidType(), "rt_string_immortalize",
                {builder_.refBits(hirType(info->type), builder_.globalLoad(globals_.at(info)))});
        popScope();
    }
    builder_.retVoid();
    roots_.instrument(initializer_);
    builder_.endFunction();
    scopes_.clear();
}

// After `main`: the reference globals, last initialized first.
void HirEmitter::releaseGlobals() {
    if (compilerMutation() == 110) // mutation 110: the globals are never released (leak)
        return;
    for (size_t i = program_.globals.size(); i-- > 0;) {
        const ModuleValueInfo &info = *program_.globals[i];
        if (!isReferenceTy(info.type))
            continue;
        builder_.release(hirType(info.type), builder_.globalLoad(globals_.at(&info)));
    }
}

} // namespace saqut::compiler

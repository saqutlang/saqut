// CallSiteEmitter: see CallSiteEmitter.h.
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/ExternEmitter.h"
#include "compiler/emit/ReachabilityAnalysis.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <cstdint>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// a std function with a for-each can panic too (the array changed length while it walked)
bool walksArray(const TypedProgram &program, const frontend::SyntaxNode &node) {
    if (node.kind == frontend::NodeKind::Lambda)
        return false;
    if ((node.kind == frontend::NodeKind::ForEachStatement ||
         node.kind == frontend::NodeKind::ForEachExpression) &&
        node.children.size() > 1) { // only a walk over an array can find its length changed
        auto type = program.types.find(node.children[1]);
        if (type != program.types.end() && type->second.is(TyKind::Array))
            return true;
    }
    for (const frontend::SyntaxNode *child : node.children)
        if (walksArray(program, *child))
            return true;
    return false;
}

// A walk over a std map or set: it panics when a key was added or removed meanwhile.
bool walksTable(const TypedProgram &program, const frontend::SyntaxNode &node) {
    auto loop = program.classLoops.find(&node);
    if (loop != program.classLoops.end() && loop->second.stale != nullptr)
        return true;
    for (const frontend::SyntaxNode *child : node.children)
        if (walksTable(program, *child))
            return true;
    return false;
}

} // namespace

// Calls `__panic` or a function that takes the call site.
bool CallSiteEmitter::callsPanic(const FunctionInfo &info) const {
    auto node = program_.useGraph.find(&info);
    if (node == program_.useGraph.end())
        return false;
    for (const auto &call : node->second.calls) {
        if (!reachability_.isFunction(call.target))
            continue; // a call graph target can also be a method or a class member
        auto *target = static_cast<const FunctionInfo *>(call.target);
        if (target->intrinsic == Intrinsic::Panic || needsSite(*target))
            return true;
    }
    return false;
}

namespace {

bool declares(const StructInfo *interface, const std::string &name) {
    for (const auto &method : interface->classInfo->methods)
        if (method->name == name)
            return true;
    for (const StructInfo *parent : interface->classInfo->interfaces)
        if (declares(parent, name))
            return true;
    return false;
}

} // namespace

bool CallSiteEmitter::inInterfaceTable(const FunctionInfo &info) const {
    for (const auto &type : program_.structs) {
        bool derives = false, listed = false;
        for (const StructInfo *at = type.get(); at != nullptr && at->classInfo != nullptr;
             at = at->classInfo->base) {
            derives = derives || at == info.methodOf;
            for (const StructInfo *interface : at->classInfo->interfaces)
                listed = listed || declares(interface, info.name);
        }
        // mutation 1176: the table gets a method with three hidden parameters
        if (derives && listed && compilerMutation() != 1176)
            return true;
    }
    return false;
}

void CallSiteEmitter::markSiteFunctions() {
    if (compilerMutation() == 142) // mutation 142: a std panic keeps pointing into std/*.sqt
        return;
    for (auto &info : program_.functions)
        if (info->module->isStandard && info->node != nullptr && !info->builtin &&
            !info->primitive && info->intrinsic == Intrinsic::None &&
            walksArray(program_, *info->node))
            siteFunctions_.insert(info.get());
    // `Map.forEach` walks the map itself, so the change it finds is the caller's. Only a generic
    // class: it has no virtual methods, whose table could not take the hidden parameters.
    for (auto &info : program_.methods)
        if (info->module->isStandard && info->node != nullptr && info->methodOf != nullptr &&
            !info->isConstructor && !info->methodOf->typeParameters.empty() &&
            walksTable(program_, *info->node) &&
            compilerMutation() != 1015) // mutation 1015: a change in `forEach` points into std
            siteFunctions_.insert(info.get());
    // `add` / `sub` of an `atomic<decimal>` panic on overflow (K-138): at the caller. The class
    // is hidden, so no user class or interface can put these methods in a table.
    for (auto &info : program_.methods)
        if (info->module->isStandard && info->methodOf != nullptr &&
            info->methodOf->name == "__Atomic_decimal" &&
            (info->name == "add" || info->name == "sub") &&
            compilerMutation() != 1110) // mutation 1110: the overflow points into std/sync.sqt
            siteFunctions_.insert(info.get());
    // The methods of `Random` that refuse their arguments: at the caller. A user's subclass may
    // answer an interface with such a method, through a table that has no room for the site:
    // then that method keeps its own place.
    for (auto &info : program_.methods)
        if (info->module->isStandard && info->methodOf != nullptr &&
            info->methodOf->name == "Random" && !info->isConstructor && callsPanic(*info) &&
            !inInterfaceTable(*info) &&
            compilerMutation() != 1175) // mutation 1175: the panic points into std/random.sqt
            siteFunctions_.insert(info.get());
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto &info : program_.functions) {
            if (!info->module->isStandard || needsSite(*info) || info->primitive ||
                info->intrinsic != Intrinsic::None || info->builtin || !callsPanic(*info))
                continue;
            siteFunctions_.insert(info.get());
            changed = true;
        }
    }
}

void CallSiteEmitter::addSiteParameters(const FunctionInfo &info,
                                        std::vector<hir::Type *> &parameters,
                                        std::vector<std::string> &names) {
    if (!needsSite(info))
        return;
    parameters.push_back(builder_.stringType());
    parameters.push_back(types_.hirType(Ty::Int));
    parameters.push_back(types_.hirType(Ty::Int));
    names.push_back("site.file");
    names.push_back("site.line");
    names.push_back("site.column");
}

// The call site handed to a function that needs one: the one this std function got itself, or the
// position of `at` in the user's file.
std::vector<hir::Value *> CallSiteEmitter::siteArguments(const frontend::SyntaxNode &at) {
    if (state_.siteFile != nullptr)
        return {state_.siteFile, state_.siteLine, state_.siteColumn};
    const frontend::SourceFile &file = context_.fileOf(at);
    frontend::LineColumn position = file.lineColumn(at.span.begin);
    hir::Type *intT = types_.hirType(Ty::Int);
    return {builder_.stringConst(file.name()),
            builder_.constSigned(intT, static_cast<int64_t>(position.line)),
            builder_.constSigned(intT, static_cast<int64_t>(position.column))};
}

// A panic raised by the frontend's own checks: rt_panic_at(file, code, line, column).
// `atCaller`: inside a std function that got the call site of its caller: the panic points there.
void CallSiteEmitter::emitPanic(const SyntaxNode &at, int code, bool atCaller) {
    hir::Type *intT = types_.hirType(Ty::Int);
    hir::Function *panic = externs_.runtimeExtern(hir::RuntimeId::rt_panic_at);
    const frontend::SourceFile &file = context_.fileOf(at);
    frontend::LineColumn position = file.lineColumn(at.span.begin);
    if (atCaller) {
        builder_.call(panic, {state_.siteFile, builder_.constSigned(intT, code), state_.siteLine,
                              state_.siteColumn});
        builder_.unreachable();
        state_.terminated = true;
        return;
    }
    builder_.call(panic, {builder_.stringConst(file.name()), builder_.constSigned(intT, code),
                          builder_.constSigned(intT, static_cast<int64_t>(position.line)),
                          builder_.constSigned(intT, static_cast<int64_t>(position.column))});
    builder_.unreachable();
    state_.terminated = true;
}

} // namespace saqut::compiler::emit

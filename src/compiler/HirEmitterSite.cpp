// The call site of std panics: the std functions that can reach `__panic` (directly or through
// what they call) take three hidden trailing parameters, file (string), line and column of the
// user code that called them. A panic of std code then points at the caller, not at std/*.sqt.
#include "compiler/HirEmitter.h"

#include "support/CompilerMutation.h"

namespace saqut::compiler {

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

} // namespace

// Calls `__panic` or a function that takes the call site.
bool HirEmitter::callsPanic(const FunctionInfo &info) const {
    auto node = program_.useGraph.find(&info);
    if (node == program_.useGraph.end())
        return false;
    for (const auto &call : node->second.calls) {
        if (!isFunction(call.target))
            continue; // a call graph target can also be a method or a class member
        auto *target = static_cast<const FunctionInfo *>(call.target);
        if (target->intrinsic == Intrinsic::Panic || needsSite(*target))
            return true;
    }
    return false;
}

void HirEmitter::markSiteFunctions() {
    if (compilerMutation() == 142) // mutation 142: a std panic keeps pointing into std/*.sqt
        return;
    for (auto &info : program_.functions)
        if (info->module->isStandard && info->node != nullptr && !info->builtin &&
            !info->primitive && info->intrinsic == Intrinsic::None &&
            walksArray(program_, *info->node))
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

void HirEmitter::addSiteParameters(const FunctionInfo &info, std::vector<hir::Type *> &parameters,
                                   std::vector<std::string> &names) {
    if (!needsSite(info))
        return;
    parameters.push_back(builder_.stringType());
    parameters.push_back(hirType(Ty::Int));
    parameters.push_back(hirType(Ty::Int));
    names.push_back("site.file");
    names.push_back("site.line");
    names.push_back("site.column");
}

// The call site handed to a function that needs one: the one this std function got itself, or the
// position of `at` in the user's file.
std::vector<hir::Value *> HirEmitter::siteArguments(const frontend::SyntaxNode &at) {
    if (state_.siteFile != nullptr)
        return {state_.siteFile, state_.siteLine, state_.siteColumn};
    const frontend::SourceFile &file = fileOf(at);
    frontend::LineColumn position = file.lineColumn(at.span.begin);
    hir::Type *intT = hirType(Ty::Int);
    return {builder_.stringConst(file.name()),
            builder_.constSigned(intT, static_cast<int64_t>(position.line)),
            builder_.constSigned(intT, static_cast<int64_t>(position.column))};
}

} // namespace saqut::compiler

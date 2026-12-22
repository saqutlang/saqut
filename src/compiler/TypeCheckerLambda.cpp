// Type checker: lambdas and function-typed parameters (DECISIONS.md L-5). A lambda exists only
// as a call argument (5.3); a function-typed parameter can only be called or passed on. The body
// is checked in place, with the outer scopes visible: every outer name it uses becomes a capture
// of this lambda and of every lambda between it and the name's scope (5.6, 5.8).
#include "support/CompilerMutation.h"
#include "compiler/TypeChecker.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// A parameter type may be a function type (5.2); its own parameters are parameter types again,
// its return type is not.
Ty TypeChecker::resolveParameterType(const SyntaxNode &typeNode) {
    if (typeNode.kind != NodeKind::FunctionType)
        return resolveType(typeNode);
    Ty returnType = resolveType(*typeNode.children[0]);
    std::vector<Ty> parameters;
    bool broken = returnType == Ty::Error;
    for (size_t i = 1; i < typeNode.children.size(); ++i) {
        Ty parameter = resolveParameterType(*typeNode.children[i]);
        if (parameter == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, *typeNode.children[i],
                   "a parameter cannot have type void");
            parameter = Ty::Error;
        }
        broken = broken || parameter == Ty::Error;
        parameters.push_back(parameter);
    }
    return broken ? Ty::Error : Ty::functionOf(returnType, parameters);
}

// A direct call argument: the only place where a lambda or a function-typed name is a value.
Ty TypeChecker::checkArgumentValue(const SyntaxNode &argument, Ty expected) {
    if (argument.kind == frontend::NodeKind::MoveArgument ||
        argument.kind == frontend::NodeKind::CopyArgument) {
        // the callers already decided that the keyword is allowed here
        Ty type = checkArgumentValue(*argument.children[0], expected);
        if (argument.kind == frontend::NodeKind::CopyArgument && type != Ty::Error)
            requireSendable(argument, type, "copy");
        if (argument.kind == frontend::NodeKind::CopyArgument)
            type = type.unshared();
        return record(argument, type);
    }
    if (argument.kind == frontend::NodeKind::ShareArgument)
        return checkShare(argument, expected);
    functionValueAllowed_ = argument.kind == NodeKind::Lambda || argument.kind == NodeKind::Name;
    return checkValue(argument, expected);
}

const TypeChecker::Symbol *TypeChecker::resolveName(const SyntaxNode &at, const std::string &name,
                                                    bool writes) {
    if (isProbe(name))
        probe(Probe::Kind::Name);
    for (size_t depth = scopes_.size(); depth-- > 0;) {
        auto found = scopes_[depth].find(name);
        if (found == scopes_[depth].end())
            continue;
        captureName(at, name, found->second, depth, writes);
        if (!writes)
            nameReads_[&at] = found->second.id;
        if (program_.editor && compilerMutation() != 283) // mutation 283: uses are not recorded
            program_.record.localUses[&at] = found->second.declaredAt;
        return &found->second;
    }
    return nullptr;
}

// The name lives in scopes_[depth]: every lambda whose scopes start above it captures it.
void TypeChecker::captureName(const SyntaxNode &at, const std::string &name, const Symbol &symbol,
                              size_t depth, bool writes) {
    bool captured = false;
    for (size_t i = lambdas_.size(); i-- > 0 && lambdas_[i].scopeBase > depth;) {
        captured = true;
        FunctionInfo &lambda = *lambdas_[i].info;
        bool known = false;
        for (const auto &capture : lambda.captures)
            known = known || capture.name == name;
        if (!known)
            lambda.captures.push_back({name, symbol.type});
        if (lambdas_[i].callback)
            boxCapture(at, name, symbol);
    }
    if (!captured)
        return;
    if (symbol.late && !symbol.assigned && compilerMutation() != 79) { // mutation 79
        report(DiagnosticCode::UninitializedVariable, at,
               "`" + name + "` is used by a lambda before it is assigned on every path",
               "assign it before the call that receives the lambda");
    }
    if (symbol.isParameter && !symbol.type.is(TyKind::Function))
        symbol.owner->capturedParameters[symbol.parameterIndex] = true;
    if (writes)
        lambdaWrites_.insert(symbol.id);
}

Ty TypeChecker::checkLambda(const SyntaxNode &node) {
    auto owned = std::make_unique<FunctionInfo>();
    FunctionInfo &info = *owned;
    info.isLambda = true;
    info.node = &node;
    info.module = module_;
    info.name = current_ != nullptr ? current_->name : "lambda";
    info.returnType = resolveType(*node.children[0]);
    bool broken = info.returnType == Ty::Error;
    for (const SyntaxNode *parameter : node.children[1]->children) {
        info.parameterNames.push_back(std::string(parameter->text));
        info.parameters.push_back(resolveParameterType(*parameter->children[0]));
        broken = broken || info.parameters.back() == Ty::Error;
    }
    info.assignedParameters.assign(info.parameters.size(), false);
    info.capturedParameters.assign(info.parameters.size(), false);
    program_.lambdaInfos[&node] = &info;
    program_.lambdas.push_back(std::move(owned));

    // the body is a function of its own: no outer loop, yield target or return type reaches in
    FunctionInfo *outer = current_;
    size_t outerLoops = loopDepth_;
    std::vector<bool> outerEach = std::move(eachLoops_);
    eachLoops_.clear();
    std::vector<YieldContext> outerYields = std::move(yields_);
    yields_.clear();
    current_ = &info;
    loopDepth_ = 0;
    lambdas_.push_back({&info, scopes_.size(), &node == callbackLambda_, outer});
    pushScope();
    const SyntaxNode &parameters = *node.children[1];
    for (size_t i = 0; i < parameters.children.size(); ++i) {
        const SyntaxNode &parameter = *parameters.children[i];
        if (info.parameters[i] == Ty::Void)
            report(DiagnosticCode::TypeMismatch, parameter, "a parameter cannot have type void");
        Symbol symbol{info.parameters[i], false, true, i};
        symbol.owner = &info;
        declare(parameter, info.parameterNames[i], symbol);
    }
    bool terminates = checkBlock(*node.children[2], false);
    if (!terminates && info.returnType != Ty::Void && info.returnType != Ty::Error)
        report(DiagnosticCode::MissingReturn, node,
               "the lambda must return a value of type " + tyName(info.returnType) +
                   " on every path",
               "add a `return` at the end of the lambda");
    popScope();
    lambdas_.pop_back();
    current_ = outer;
    loopDepth_ = outerLoops;
    eachLoops_ = std::move(outerEach);
    yields_ = std::move(outerYields);
    if (broken)
        return record(node, Ty::Error);
    return record(node, Ty::functionOf(info.returnType, info.parameters));
}

// `check(v)` where `check` is a function-typed parameter (or a capture of one).
Ty TypeChecker::checkLocalCall(const SyntaxNode &node, const Symbol &symbol) {
    record(*node.children[0], symbol.type);
    FunctionInfo target;
    target.name = std::string(node.children[0]->text);
    target.returnType = symbol.type.element();
    target.parameters = symbol.type.parameters();
    target.parameterNames.assign(target.parameters.size(), "");
    if (!checkArguments(node, target))
        return Ty::Error;
    return target.returnType;
}

// Reads of a variable that a lambda assigns: see TypedProgram::sharedReads.
void TypeChecker::finishSharedReads() {
    for (const auto &[node, id] : nameReads_)
        if (lambdaWrites_.count(id) != 0 && compilerMutation() != 80) // mutation 80
            program_.sharedReads.insert(node);
}

} // namespace saqut::compiler

// See BodyChecker.h: the entry points of checking a body.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

void BodyChecker::checkFunctionBody(FunctionInfo &info) {
    body_ = BodyState{};
    body_.function.current = &info;
    uses.beginUseNode(&info, UseGraphRecorder::functionDisplayName(info));
    body_.currentClass = info.methodOf != nullptr ? info.methodOf : info.staticOf;
    body_.staticContext = info.staticOf != nullptr;
    body_.typeParameters = info.typeParameters;
    if (info.methodOf != nullptr)
        body_.typeParameters = info.methodOf->typeParameters;
    scopes.pushScope();
    const SyntaxNode &parameters = *info.node->children[1];
    for (size_t i = 0; i < parameters.children.size(); ++i) {
        const SyntaxNode &parameter = *parameters.children[i];
        if (info.parameters[i] == Ty::Void)
            report(DiagnosticCode::TypeMismatch, parameter, "a parameter cannot have type void");
        Symbol symbol{info.parameters[i], false, true, i};
        symbol.owner = &info;
        scopes.declare(parameter, info.parameterNames[i], symbol);
    }
    if (info.isConstructor)
        scopes.beginConstructor(info);
    // same scope as the parameters (mutation 19: the body gets a scope of its own)
    bool terminates = flow.checkBlock(*info.node->children[2], compilerMutation() == 19);
    if (info.isConstructor && !terminates)
        scopes.checkConstructorComplete(*info.node);
    if (!terminates && info.returnType != Ty::Void && info.returnType != Ty::Error)
        report(DiagnosticCode::MissingReturn, *info.node,
               "function `" + info.name + "` must return a value of type " +
                   tyName(info.returnType) + " on every path",
               "add a `return` at the end of the function");
    scopes.popScope();
    body_ = BodyState{};
    uses.endUseNode();
}

// A literal const is typed like before. Any other initializer is an expression of the module's
// initializer context: calls, operators and so on (DECISIONS.md L-11.3). Its reads and calls are
// noted under the value itself for the initialization analysis (L-11.5).
void BodyChecker::checkModuleValue(ModuleValueInfo &value) {
    module_ = value.module;
    if (value.type == Ty::Void) {
        report(DiagnosticCode::TypeMismatch, *value.node, "a variable cannot have type void");
        value.type = Ty::Error;
    }
    bool untyped = value.value != nullptr && isUntypedDeclarator(*value.node);
    if (value.type == Ty::Error && !untyped)
        return;
    if (value.value == nullptr) {
        if (!value.isConst && compilerMutation() != 114) // mutation 114; a const: the parser
            report(DiagnosticCode::UninitializedVariable, *value.node,
                   "module-level `let " + value.name + "` needs a value",
                   "it is initialized before `main` runs, so give it its first value here");
        return;
    }
    body_ = BodyState{};
    body_.function.current = value.module->initializer.get();
    body_.currentClass = value.staticOf; // a `static const` reaches the private members
    body_.staticContext = value.staticOf != nullptr;
    uses.beginUseNode(&value, value.name);
    scopes.pushScope();
    body_.sharingGlobal = value.isConst && value.value->kind == NodeKind::ShareArgument;
    InferredType inferred;
    if (untyped) {
        inferred = inferDeclaredType(*value.node, value.isConst);
        value.type = inferred.type;
    }
    Ty type = inferred.type;
    if (!inferred.checked && value.type != Ty::Error)
        type = expressions.checkValue(*value.value, value.type);
    scopes.popScope();
    body_ = BodyState{};
    uses.endUseNode();
    record(*value.node, value.type);
    if (type != Ty::Error && !types.accepts(value.type, type))
        report(DiagnosticCode::TypeMismatch, *value.value,
               "cannot initialize " + tyName(value.type) +
                   (value.isConst ? " const `" : " variable `") + value.name + "` with " +
                   tyName(type),
               TypeResolver::resultHint(value.type, type, false));
}

bool BodyChecker::canPropagate() const {
    const FunctionInfo *current = body_.function.current;
    return current != nullptr && !current->isDefer && current->returnType.is(TyKind::Result);
}

// The field defaults of a class, typed once (they run at the start of its constructor).
void BodyChecker::checkFieldDefaults(StructInfo &info) {
    const ClassInfo &details = *info.classInfo;
    body_ = BodyState{};
    body_.function.current = info.module->initializer.get(); // no `return` and no `?` in a default
    body_.typeParameters = info.typeParameters;
    for (size_t i = 0; i < info.fields.size(); ++i) {
        const SyntaxNode *value = details.fieldDefaults[i];
        if (value == nullptr || details.fieldOwner[i] != &info)
            continue;
        // a default is part of the class's body: it reaches the class's private members
        body_.currentClass = compilerMutation() == 616 ? nullptr : &info; // mutation 616
        Ty expected = info.fields[i].type;
        Ty actual = expressions.checkValue(*value, expected);
        if (actual != Ty::Error && expected != Ty::Error && !types.accepts(expected, actual))
            report(DiagnosticCode::TypeMismatch, *value,
                   "field `" + info.fields[i].name + "`: expected " + tyName(expected) +
                       ", found " + tyName(actual),
                   TypeResolver::resultHint(expected, actual, false));
    }
    body_ = BodyState{};
}

} // namespace saqut::compiler

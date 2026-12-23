// Type checker: files as modules (DECISIONS.md L-11, DECISIONS.md K-45-K-47). Each file declares
// its own names; `import { a, b as c } from "file.sqt";` adds an exported entity of another file
// under the local name. Module-level `const` is a literal constant, inlined where it is read.
#include "compiler/TypeChecker.h"

#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// A literal const is typed like before. Any other initializer is an expression of the module's
// initializer context: calls, operators and so on (DECISIONS.md L-11.3). Its reads and calls are
// noted under the value itself for the initialization analysis (L-11.5).
void TypeChecker::checkModuleValue(ModuleValueInfo &value) {
    module_ = value.module;
    if (value.type == Ty::Void) {
        report(DiagnosticCode::TypeMismatch, *value.node, "a variable cannot have type void");
        value.type = Ty::Error;
    }
    if (value.type == Ty::Error)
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
    uses_.beginUseNode(&value, value.name);
    pushScope();
    body_.sharingGlobal = value.isConst && value.value->kind == NodeKind::ShareArgument;
    Ty type = checkValue(*value.value, value.type);
    popScope();
    body_ = BodyState{};
    uses_.endUseNode();
    record(*value.node, value.type);
    if (type != Ty::Error && !types_.accepts(value.type, type))
        report(DiagnosticCode::TypeMismatch, *value.value,
               "cannot initialize " + tyName(value.type) +
                   (value.isConst ? " const `" : " variable `") + value.name + "` with " +
                   tyName(type));
}

const ModuleValueInfo *TypeChecker::findModuleValue(const std::string &name) const {
    auto found = module_->values.find(name);
    return found == module_->values.end() ? nullptr : found->second;
}

} // namespace saqut::compiler

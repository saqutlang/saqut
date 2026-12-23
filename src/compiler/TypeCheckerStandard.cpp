// Type checker: what only the standard library (std/*.sqt) may do (DECISIONS.md K-73, K-78).
//  - A function whose first parameter is named `self` is a member of that parameter's type:
//    `s.trim()` calls `trim(s)`. Such a member is looked up before the built-in table.
//    In any other file the form is an error (methods outside a class are parked).
//  - A hidden primitive `__name` is a C++ runtime function; calling it outside std/ is an error.
#include "compiler/TestPrimitives.h"
#include "compiler/TypeChecker.h"
#include "heavyir/RuntimeDeclarations.h"
#include "support/CompilerMutation.h"

#include <cstdlib>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::SyntaxNode;

Ty TypeChecker::checkPrimitiveCall(const SyntaxNode &node, FunctionInfo &primitive) {
    if (!module_->isStandard && compilerMutation() != 124) { // mutation 124: any file may call it
        report(DiagnosticCode::UndefinedFunction, *node.children[0],
               "`" + primitive.name + "` is a hidden primitive of the standard library",
               "only files under std/ can call it");
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    if (primitive.intrinsic != Intrinsic::None)
        return checkIntrinsicCall(node, primitive);
    if (!checkArguments(node, primitive))
        return Ty::Error;
    uses_.recordCallTarget(node, primitive);
    return primitive.returnType;
}

} // namespace saqut::compiler

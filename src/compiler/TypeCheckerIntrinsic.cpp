// Type checker: the std-only memory intrinsics (`__array_pop`, `__string_slice`, `__string_byte`).
// Each lowers to HeavyIR instructions in HirEmitterIntrinsic.cpp; the checker only fixes the
// argument types and the result (DECISIONS.md K-73, K-78).
#include "compiler/TypeChecker.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::SyntaxNode;

Ty TypeChecker::checkIntrinsicCall(const SyntaxNode &node, FunctionInfo &intrinsic) {
    std::vector<Ty> expected;
    Ty result = Ty::Void;
    switch (intrinsic.intrinsic) {
    case Intrinsic::ArrayPop:
        expected = {Ty::Error}; // any array, checked below
        break;
    case Intrinsic::StringSlice:
        expected = {Ty::String, Ty::Int, Ty::Int};
        result = Ty::String;
        break;
    case Intrinsic::StringByte:
        expected = {Ty::String, Ty::Int};
        result = Ty::Byte;
        break;
    case Intrinsic::StringNew:
        expected = {Ty::Int};
        result = Ty::String;
        break;
    case Intrinsic::StringSet:
        expected = {Ty::String, Ty::Int, Ty::Byte};
        break;
    case Intrinsic::Panic:
        expected = {Ty::Int};
        if (node.children.size() == 2 && node.children[1]->kind != frontend::NodeKind::Integer) {
            report(DiagnosticCode::TypeMismatch, *node.children[1],
                   "`__panic` takes an integer literal (the panic code)");
            return Ty::Error;
        }
        break;
    case Intrinsic::None:
        return Ty::Error;
    }
    size_t count = node.children.size() - 1;
    if (count != expected.size()) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`" + intrinsic.name + "` takes " + std::to_string(expected.size()) +
                   " argument(s), found " + std::to_string(count));
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    bool ok = true;
    for (size_t i = 0; i < count; ++i) {
        Ty actual = checkArgumentValue(*node.children[i + 1], expected[i]);
        bool fits = expected[i] == Ty::Error ? actual.is(TyKind::Array) : accepts(expected[i], actual);
        if (actual == Ty::Error) {
            ok = false;
        } else if (!fits) {
            report(DiagnosticCode::TypeMismatch, *node.children[i + 1],
                   "argument " + std::to_string(i + 1) + " of `" + intrinsic.name + "`: found " +
                       tyName(actual));
            ok = false;
        }
    }
    if (!ok)
        return Ty::Error;
    recordCallTarget(node, intrinsic);
    return result;
}

} // namespace saqut::compiler

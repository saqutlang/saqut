// CallChecker: the std-only intrinsics. Each lowers to HeavyIR instructions in
// emit/IntrinsicEmitter.cpp; the checker only fixes the argument types and the result
// (DECISIONS.md K-73, K-78).
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

Ty CallChecker::checkPrimitiveCall(const SyntaxNode &node, FunctionInfo &primitive) {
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

// `__array_fill(a, i, v)`: `v` has the element type of `a` (any element: a reference is moved in).
Ty CallChecker::checkFill(const SyntaxNode &node, FunctionInfo &intrinsic) {
    if (node.children.size() != 4) {
        report(DiagnosticCode::WrongArgumentCount, node, "`__array_fill` takes 3 arguments");
        return Ty::Error;
    }
    Ty array = checkArgumentValue(*node.children[1], Ty::Error);
    if (array == Ty::Error)
        return Ty::Error;
    if (!array.is(TyKind::Array)) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "`__array_fill` needs an array, found " + tyName(array));
        return Ty::Error;
    }
    Ty index = checkArgumentValue(*node.children[2], Ty::Int);
    Ty value = checkArgumentValue(*node.children[3], array.element());
    if (index == Ty::Error || value == Ty::Error)
        return Ty::Error;
    if (index != Ty::Int || !types_.accepts(array.element(), value)) {
        report(DiagnosticCode::TypeMismatch, node, "`__array_fill` argument types do not fit");
        return Ty::Error;
    }
    uses_.recordCallTarget(node, intrinsic);
    return Ty::Void;
}

// `__array_push_reserved(a, v)`: `v` has the element type of `a` (any element, a reference is moved
// in).
Ty CallChecker::checkPushReserved(const SyntaxNode &node, FunctionInfo &intrinsic) {
    if (node.children.size() != 3) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`__array_push_reserved` takes 2 arguments");
        return Ty::Error;
    }
    Ty array = checkArgumentValue(*node.children[1], Ty::Error);
    if (array == Ty::Error)
        return Ty::Error;
    if (!array.is(TyKind::Array)) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "`__array_push_reserved` needs an array, found " + tyName(array));
        return Ty::Error;
    }
    Ty value = checkArgumentValue(*node.children[2], array.element());
    if (value == Ty::Error)
        return Ty::Error;
    if (!types_.accepts(array.element(), value)) {
        report(DiagnosticCode::TypeMismatch, *node.children[2],
               "`__array_push_reserved` value does not fit the element type");
        return Ty::Error;
    }
    uses_.recordCallTarget(node, intrinsic);
    return Ty::Void;
}

// `__array_set_unchecked(a, i, v)`: `v` has the element type of `a`, which holds no reference (the
// store does not release the old element).
Ty CallChecker::checkUncheckedStore(const SyntaxNode &node, FunctionInfo &intrinsic) {
    if (node.children.size() != 4) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`__array_set_unchecked` takes 3 arguments");
        return Ty::Error;
    }
    Ty array = checkArgumentValue(*node.children[1], Ty::Error);
    if (array == Ty::Error)
        return Ty::Error;
    if (!array.is(TyKind::Array) || isReferenceTy(array.element())) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "`__array_set_unchecked` needs an array whose elements hold no reference, found " +
                   tyName(array));
        return Ty::Error;
    }
    Ty index = checkArgumentValue(*node.children[2], Ty::Int);
    Ty value = checkArgumentValue(*node.children[3], array.element());
    if (index == Ty::Error || value == Ty::Error)
        return Ty::Error;
    if (index != Ty::Int || !types_.accepts(array.element(), value)) {
        report(DiagnosticCode::TypeMismatch, node,
               "`__array_set_unchecked` argument types do not fit");
        return Ty::Error;
    }
    uses_.recordCallTarget(node, intrinsic);
    return Ty::Void;
}

// The operations of a handle. Only the std classes call them, on `this`, so the types of the other
// arguments follow from the handle: a channel's or mutex's type argument, an atomic's one field.
Ty CallChecker::checkHandleCall(const SyntaxNode &node, FunctionInfo &intrinsic) {
    Ty handle =
        node.children.size() > 1 ? checkArgumentValue(*node.children[1], Ty::Error) : Ty::Error;
    if (handle == Ty::Error || !isHandleTy(handle)) {
        report(DiagnosticCode::TypeMismatch, node, "`" + intrinsic.name + "` needs a handle");
        return Ty::Error;
    }
    Ty value = isChannelTy(handle) || isMutexTy(handle) ? handle.parameters()[0]
                                                        : handle.structInfo()->fields[0].type;
    for (size_t i = 2; i < node.children.size(); ++i)
        if (checkArgumentValue(*node.children[i], value) == Ty::Error)
            return Ty::Error;
    uses_.recordCallTarget(node, intrinsic);
    switch (intrinsic.intrinsic) {
    case Intrinsic::ChannelSend:
    case Intrinsic::MutexLock:
    case Intrinsic::AtomicCas:
        return Ty::Bool;
    case Intrinsic::ChannelReceive:
    case Intrinsic::MutexGet:
        return Ty::optionalOf(value);
    case Intrinsic::AtomicGet:
        return value;
    default:
        return Ty::Void;
    }
}

// `__serialize_write(box, data)`, `__serialize_read(box, data)`: `box` is any array, `data` bytes.
Ty CallChecker::checkSerialize(const SyntaxNode &node, FunctionInfo &intrinsic) {
    if (node.children.size() != 3) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`" + intrinsic.name + "` takes 2 arguments");
        return Ty::Error;
    }
    Ty box = checkArgumentValue(*node.children[1], Ty::Error);
    Ty data = checkArgumentValue(*node.children[2], Ty::arrayOf(Ty::Byte));
    if (box == Ty::Error || data == Ty::Error)
        return Ty::Error;
    if (!box.is(TyKind::Array) || data != Ty::arrayOf(Ty::Byte)) {
        report(DiagnosticCode::TypeMismatch, node,
               "`" + intrinsic.name + "` needs an array and a byte[]");
        return Ty::Error;
    }
    uses_.recordCallTarget(node, intrinsic);
    return intrinsic.intrinsic == Intrinsic::SerializeRead ? Ty::String : Ty::Void;
}

Ty CallChecker::checkIntrinsicCall(const SyntaxNode &node, FunctionInfo &intrinsic) {
    switch (intrinsic.intrinsic) {
    case Intrinsic::ChannelSend:
    case Intrinsic::ChannelReceive:
    case Intrinsic::ChannelClose:
    case Intrinsic::MutexLock:
    case Intrinsic::MutexGet:
    case Intrinsic::MutexUnlock:
    case Intrinsic::AtomicGet:
    case Intrinsic::AtomicSet:
    case Intrinsic::AtomicCas:
    case Intrinsic::AtomicAdd:
    case Intrinsic::AtomicSub:
        return checkHandleCall(node, intrinsic);
    case Intrinsic::ArraySetUnchecked:
        return checkUncheckedStore(node, intrinsic);
    case Intrinsic::ArrayFill:
        return checkFill(node, intrinsic);
    case Intrinsic::ArrayPushReserved:
        return checkPushReserved(node, intrinsic);
    case Intrinsic::ElementText:
        return checkElementText(node, intrinsic);
    case Intrinsic::SerializeWrite:
    case Intrinsic::SerializeRead:
        return checkSerialize(node, intrinsic);
    case Intrinsic::Hash:
        return checkHash(node, intrinsic);
    default:
        break;
    }
    std::optional<IntrinsicSignature> signature = intrinsicSignature(node, intrinsic);
    if (!signature)
        return Ty::Error;
    return checkIntrinsicArguments(node, intrinsic, *signature);
}

// The argument types and the result of an intrinsic with a fixed shape. Nothing: already reported.
std::optional<CallChecker::IntrinsicSignature>
CallChecker::intrinsicSignature(const SyntaxNode &node, const FunctionInfo &intrinsic) {
    IntrinsicSignature signature;
    std::vector<Ty> &expected = signature.expected;
    Ty &result = signature.result;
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
            return std::nullopt;
        }
        break;
    case Intrinsic::SystemError:
        expected = {Ty::String};
        result = types_.errorType();
        break;
    case Intrinsic::StringToBytes:
        expected = {Ty::String};
        result = Ty::arrayOf(Ty::Byte);
        break;
    case Intrinsic::BytesToString:
        expected = {Ty::arrayOf(Ty::Byte)};
        result = Ty::String;
        break;
    case Intrinsic::StringLetters:
        expected = {Ty::String};
        result = Ty::Int;
        break;
    case Intrinsic::StringSetLetters:
        expected = {Ty::String, Ty::Int};
        break;
    case Intrinsic::ForeachIndex:
        if (body_.function.eachLoops.empty() || !body_.function.eachLoops.back()) {
            report(DiagnosticCode::NotSupportedYet, node,
                   "`__foreach_index` is only valid inside the body of a for-each over an array");
            return std::nullopt;
        }
        result = Ty::Int;
        break;
    case Intrinsic::ArraySetLen:
        expected = {Ty::Error, Ty::Int}; // any array, the length
        break;
    case Intrinsic::BytesFind:
        expected = {Ty::String, Ty::Byte, Ty::Int};
        result = Ty::Int;
        break;
    case Intrinsic::StringCopy:
        expected = {Ty::String, Ty::Int, Ty::String, Ty::Int, Ty::Int};
        break;
    case Intrinsic::ArrayReserve:
        expected = {Ty::Error, Ty::Int}; // any array, the element count
        break;
    default: // None, and the ones checkIntrinsicCall handles itself
        return std::nullopt;
    }
    return signature;
}

// `__element_text(x)`: any value, the emitter picks the text function of its type.
Ty CallChecker::checkElementText(const SyntaxNode &node, FunctionInfo &intrinsic) {
    if (node.children.size() != 2) {
        report(DiagnosticCode::WrongArgumentCount, node, "`__element_text` takes 1 argument");
        return Ty::Error;
    }
    if (checkArgumentValue(*node.children[1], Ty::Error) == Ty::Error)
        return Ty::Error;
    uses_.recordCallTarget(node, intrinsic);
    return Ty::String;
}

// `__hash(x)`: `x` is of a Hashable type, the emitter picks the hash of its type.
Ty CallChecker::checkHash(const SyntaxNode &node, FunctionInfo &intrinsic) {
    if (node.children.size() != 2) {
        report(DiagnosticCode::WrongArgumentCount, node, "`__hash` takes 1 argument");
        return Ty::Error;
    }
    Ty type = checkArgumentValue(*node.children[1], Ty::Error);
    if (type == Ty::Error)
        return Ty::Error;
    if (!TypeResolver::satisfies(type, TypeParameterInfo::Constraint::Hashable)) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               tyName(type) + " is not Hashable" +
                   TypeResolver::constraintReason(type, TypeParameterInfo::Constraint::Hashable));
        return Ty::Error;
    }
    uses_.recordCallTarget(node, intrinsic);
    return Ty::Ulong;
}

Ty CallChecker::checkIntrinsicArguments(const SyntaxNode &node, FunctionInfo &intrinsic,
                                        const IntrinsicSignature &signature) {
    size_t count = node.children.size() - 1;
    if (count != signature.expected.size()) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`" + intrinsic.name + "` takes " + std::to_string(signature.expected.size()) +
                   " argument(s), found " + std::to_string(count));
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    bool ok = true;
    for (size_t i = 0; i < count; ++i) {
        Ty actual = checkArgumentValue(*node.children[i + 1], signature.expected[i]);
        bool fits = signature.expected[i] == Ty::Error
                        ? actual.is(TyKind::Array)
                        : types_.accepts(signature.expected[i], actual);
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
    uses_.recordCallTarget(node, intrinsic);
    return signature.result;
}

} // namespace saqut::compiler

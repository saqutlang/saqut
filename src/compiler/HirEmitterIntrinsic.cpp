// HIR generation: the std-only memory intrinsics (TypeCheckerIntrinsic.cpp). Each is a short run of
// HeavyIR instructions, never a call: the std source stays ordinary saQut and the memory work is
// what the backend does anyway (DECISIONS.md K-73, K-74, K-78).
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using frontend::SyntaxNode;

HirEmitter::Val HirEmitter::emitIntrinsic(const SyntaxNode &node, const FunctionInfo &target,
                                          const std::vector<const SyntaxNode *> &argumentNodes) {
    std::vector<Val> arguments = emitOperands(argumentNodes);
    locate(node);
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *intT = hirType(Ty::Int);
    Val result{nullptr, Own::Plain, Ty::Void};
    switch (target.intrinsic) {
    case Intrinsic::ArrayPop:
        builder_.arrayPop(hirType(arguments[0].type.element()), arguments[0].value);
        break;
    case Intrinsic::StringSlice: {
        // one block: the allocation, then the full copy as its first use (string_new_uninit)
        hir::Value *from = builder_.conv(intT, arguments[1].value, longT);
        hir::Value *count = builder_.conv(intT, arguments[2].value, longT);
        result = {emitStringSlice(arguments[0].value, from, count), Own::Owned, Ty::String};
        break;
    }
    case Intrinsic::StringByte: {
        hir::Value *index = builder_.conv(intT, arguments[1].value, longT);
        if (compilerMutation() == 134) // mutation 134: reads the next byte
            index = builder_.add(longT, index, builder_.constSigned(longT, 1));
        result = {builder_.stringGetUnchecked(arguments[0].value, index), Own::Plain, Ty::Byte};
        break;
    }
    case Intrinsic::StringNew: {
        hir::Value *count = builder_.conv(intT, arguments[0].value, longT);
        result = {builder_.stringNew(count), Own::Owned, Ty::String};
        break;
    }
    case Intrinsic::StringSet: {
        hir::Value *index = builder_.conv(intT, arguments[1].value, longT);
        builder_.stringSetUnchecked(arguments[0].value, index, arguments[2].value);
        break;
    }
    case Intrinsic::Panic:
        if (compilerMutation() != 132) // mutation 132: the std range checks never panic
            emitPanic(node, static_cast<int>(argumentNodes[0]->integerValue), state_.siteFile != nullptr);
        break;
    case Intrinsic::StringToBytes: {
        result = {emitStringToBytes(arguments[0].value), Own::Owned, Ty::arrayOf(Ty::Byte)};
        break;
    }
    case Intrinsic::BytesToString: {
        result = {emitBytesToString(arguments[0].value), Own::Owned, Ty::String};
        break;
    }
    case Intrinsic::ArraySetUnchecked: {
        Ty element = arguments[0].type.element();
        hir::Value *index = builder_.conv(intT, arguments[1].value, longT);
        builder_.arraySetUnchecked(hirType(element), arguments[0].value, index,
                                   convertTo(arguments[2], element).value);
        break;
    }
    case Intrinsic::StringLetters:
        result = {builder_.conv(longT, builder_.stringLetters(arguments[0].value), intT), Own::Plain, Ty::Int};
        break;
    case Intrinsic::StringSetLetters:
        builder_.stringSetLetters(arguments[0].value, builder_.conv(intT, arguments[1].value, longT));
        break;
    case Intrinsic::ForeachIndex: {
        hir::Value *index = state_.eachIndices.back();
        if (compilerMutation() == 189) // mutation 189: one too many
            index = builder_.add(hirType(Ty::Long), index, builder_.constSigned(hirType(Ty::Long), 1));
        result = {builder_.conv(longT, index, intT), Own::Plain, Ty::Int};
        break;
    }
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
        result = emitHandleCall(target.intrinsic, arguments);
        break;
    case Intrinsic::ArrayFill: {
        Ty element = arguments[0].type.element();
        Val value = convertTo(arguments[2], element);
        if (value.own == Own::Borrowed) // moved into the array: a borrowed value is retained first
            retainValue(value);
        builder_.arrayFill(hirType(element), arguments[0].value,
                           builder_.conv(intT, arguments[1].value, longT), value.value);
        arguments[2].own = Own::Plain;
        break;
    }
    case Intrinsic::ArraySetLen:
        builder_.arraySetLen(hirType(arguments[0].type.element()), arguments[0].value,
                             builder_.conv(intT, arguments[1].value, longT));
        break;
    case Intrinsic::BytesFind:
        result = {builder_.conv(longT, builder_.bytesFind(arguments[0].value, arguments[1].value,
                                                          builder_.conv(intT, arguments[2].value, longT)),
                                intT),
                  Own::Plain, Ty::Int};
        break;
    case Intrinsic::ElementText:
        result = emitElementText(node, arguments[0]);
        break;
    case Intrinsic::StringCopy:
        builder_.bytesCopy(arguments[0].value, builder_.conv(intT, arguments[1].value, longT),
                           arguments[2].value, builder_.conv(intT, arguments[3].value, longT),
                           builder_.conv(intT, arguments[4].value, longT));
        break;
    case Intrinsic::ArrayPushReserved: {
        Ty element = arguments[0].type.element();
        Val value = convertTo(arguments[1], element);
        if (value.own == Own::Borrowed) // moved into the array: a borrowed value is retained first
            retainValue(value);
        builder_.arrayPushReserved(hirType(element), arguments[0].value, value.value);
        arguments[1].own = Own::Plain; // the array owns it now: nothing left to release here
        break;
    }
    case Intrinsic::ArrayReserve:
        builder_.arrayReserve(hirType(arguments[0].type.element()), arguments[0].value,
                              builder_.conv(intT, arguments[1].value, longT));
        break;
    case Intrinsic::None:
        break;
    }
    for (const Val &argument : arguments)
        releaseIfOwned(argument);
    return result;
}

// `__element_text(x)` of the concrete type of `x`: a string is quoted, an array shows itself
// (std `arrayToString`), every other type uses its std `toString` member.
HirEmitter::Val HirEmitter::emitElementText(const SyntaxNode &node, const Val &value) {
    Ty type = value.type;
    std::vector<hir::Value *> values = {value.value};
    hir::Function *callee = nullptr;
    FunctionInfo *found = nullptr;
    if (type == Ty::String && compilerMutation() == 144) // mutation 144: strings are not quoted
        return {value.value, Own::Borrowed, Ty::String};
    if (type == Ty::String) {
        callee = standardFunction("quoteText");
    } else if (type.is(TyKind::Array)) {
        found = program_.standardFunctions.at("arrayToString");
        callee = functionInstance(*found, {type.element()});
        values.push_back(builder_.constSigned(hirType(Ty::Int), 100));
    } else {
        for (auto &info : program_.functions)
            if (info->module->isStandard && info->name == "toString" && info->typeParameters.empty() &&
                info->parameters.size() == 1 && info->parameters[0] == type)
                found = info.get();
        if (found == nullptr) {
            callee = nullptr;
        } else {
            declareOne(*found);
            callee = hirFunctions_.at(found);
        }
    }
    if (callee == nullptr) { // no text function for this type (a struct): its type name
        return {builder_.stringConst(tyName(type)), Own::Borrowed, Ty::String};
    }
    if (found != nullptr && needsSite(*found))
        for (hir::Value *site : siteArguments(node))
            values.push_back(site);
    return {builder_.call(callee, values), Own::Owned, Ty::String};
}

// The bytes [from, from + count) of `text` as a new string: the allocation and the full copy, in
// this order and block, as the verifier rule of string_new_uninit asks.
hir::Value *HirEmitter::emitStringSlice(hir::Value *text, hir::Value *from, hir::Value *count) {
    if (compilerMutation() == 133) // mutation 133: the slice is one byte short
        count = builder_.sub(hirType(Ty::Long), count, builder_.constSigned(hirType(Ty::Long), 1));
    hir::Value *slice = builder_.stringNewUninit(count);
    builder_.bytesCopy(slice, builder_.constSigned(hirType(Ty::Long), 0), text, from, count);
    return slice;
}

// `s as byte[]`: a new array of the UTF-8 bytes (a copy: L-3.10).
hir::Value *HirEmitter::emitStringToBytes(hir::Value *text) {
    hir::Value *count = builder_.stringLen(text);
    if (compilerMutation() == 121) // mutation 121: the array is one byte short
        count = builder_.sub(hirType(Ty::Long), count, builder_.constSigned(hirType(Ty::Long), 1));
    hir::Value *bytes = builder_.arrayNewUninit(hirType(Ty::Byte), count);
    builder_.bytesCopy(bytes, builder_.constSigned(hirType(Ty::Long), 0), text,
                       builder_.constSigned(hirType(Ty::Long), 0), count);
    return bytes;
}

// `bytes as string`: the bytes as they are, no UTF-8 validation (L-3.11).
hir::Value *HirEmitter::emitBytesToString(hir::Value *bytes) {
    hir::Value *count = builder_.arrayLen(hirType(Ty::Byte), bytes);
    hir::Value *text = builder_.stringNewUninit(count);
    builder_.bytesCopy(text, builder_.constSigned(hirType(Ty::Long), 0), bytes,
                       builder_.constSigned(hirType(Ty::Long), 0), count);
    return text;
}

} // namespace saqut::compiler

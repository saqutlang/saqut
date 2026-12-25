// IntrinsicEmitter: see IntrinsicEmitter.h.
#include "compiler/emit/IntrinsicEmitter.h"
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ErrorEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/HandleEmitter.h"
#include "compiler/emit/SerializeSchema.h"
#include "compiler/emit/StringEmitter.h"
#include "compiler/emit/TextEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

Val IntrinsicEmitter::emitIntrinsic(const SyntaxNode &node, const FunctionInfo &target,
                                    const std::vector<const SyntaxNode *> &argumentNodes) {
    std::vector<Val> arguments = expressions_.emitOperands(argumentNodes);
    context_.locate(node);
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *intT = types_.hirType(Ty::Int);
    Val result{nullptr, Own::Plain, Ty::Void};
    switch (target.intrinsic) {
    case Intrinsic::ArrayPop:
    case Intrinsic::ArraySetUnchecked:
    case Intrinsic::ArrayFill:
    case Intrinsic::ArraySetLen:
    case Intrinsic::ArrayPushReserved:
    case Intrinsic::ArrayReserve:
        emitArrayIntrinsic(target.intrinsic, arguments);
        break;
    case Intrinsic::StringSlice:
    case Intrinsic::StringByte:
    case Intrinsic::StringNew:
    case Intrinsic::StringSet:
    case Intrinsic::StringToBytes:
    case Intrinsic::BytesToString:
    case Intrinsic::StringLetters:
    case Intrinsic::StringSetLetters:
    case Intrinsic::BytesFind:
    case Intrinsic::StringCopy:
        result = emitStringIntrinsic(target.intrinsic, arguments);
        break;
    case Intrinsic::SystemError: {
        hir::Value *message = counting_.makeOwned(arguments[0]).value;
        arguments[0].own = Own::Plain; // the Error holds it now
        result = errors_.systemError(node, message);
        break;
    }
    case Intrinsic::Hash:
        result = emitHash(arguments[0]);
        break;
    case Intrinsic::Panic:
        if (compilerMutation() != 132) // mutation 132: the std range checks never panic
            callSites_.emitPanic(node, static_cast<int>(argumentNodes[0]->integerValue),
                                 state_.siteFile != nullptr);
        break;
    case Intrinsic::ForeachIndex: {
        hir::Value *index = state_.eachIndices.back();
        if (compilerMutation() == 189) // mutation 189: one too many
            index = builder_.add(types_.hirType(Ty::Long), index,
                                 builder_.constSigned(types_.hirType(Ty::Long), 1));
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
        result = handles_.emitHandleCall(target.intrinsic, arguments);
        // `add` / `sub` of an `atomic<decimal>` answer false on overflow
        if ((target.intrinsic == Intrinsic::AtomicAdd ||
             target.intrinsic == Intrinsic::AtomicSub) &&
            result.type == Ty::Bool) {
            panicOnDecimalOverflow(node, result.value);
            result = {nullptr, Own::Plain, Ty::Void};
        }
        break;
    case Intrinsic::ElementText:
        if (context_.concrete(arguments[0].type).is(TyKind::Enum) ||
            context_.concrete(arguments[0].type).is(TyKind::Optional))
            result = texts_.emitText(node, arguments[0], true);
        else
            result = strings_.emitElementText(node, arguments[0]);
        break;
    case Intrinsic::SerializeWrite:
    case Intrinsic::SerializeRead:
        result = emitSerialize(target.intrinsic, arguments);
        break;
    case Intrinsic::None:
        break;
    }
    for (const Val &argument : arguments)
        counting_.releaseIfOwned(argument);
    return result;
}

// The runtime walks the value by the text of its type and by the descriptors of its arrays and
// structs.
Val IntrinsicEmitter::emitSerialize(Intrinsic kind, const std::vector<Val> &arguments) {
    Ty box = context_.concrete(arguments[0].type);
    hir::Value *values = builder_.refBits(types_.hirType(box), arguments[0].value);
    hir::Value *data = builder_.refBits(types_.hirType(Ty::arrayOf(Ty::Byte)), arguments[1].value);
    hir::Value *type = builder_.stringConst(serializeSchema(context_.concrete(box.element())));
    if (kind == Intrinsic::SerializeWrite) {
        builder_.callRuntime(types_.hirType(Ty::Void), "rt_serialize_write", {values, data, type});
        return {nullptr, Own::Plain, Ty::Void};
    }
    return {
        builder_.callRuntime(types_.hirType(Ty::String), "rt_serialize_read", {values, data, type}),
        Own::Owned, Ty::String};
}

// The runtime has released the lock; the panic is raised here, with a source position.
void IntrinsicEmitter::panicOnDecimalOverflow(const frontend::SyntaxNode &node, hir::Value *fits) {
    hir::Block *fine = builder_.declareBlock(context_.uniqueName("atomic.fits"));
    hir::Block *overflow = builder_.declareBlock(context_.uniqueName("atomic.overflow"));
    builder_.condBr(fits, fine, overflow);
    flow_.startBlock(overflow);
    // PANIC_DECIMAL_OVERFLOW (src/runtime/rt.h), inside `add` / `sub`: at their caller
    callSites_.emitPanic(node, 16, state_.siteFile != nullptr);
    flow_.startBlock(fine);
}

void IntrinsicEmitter::emitArrayIntrinsic(Intrinsic kind, std::vector<Val> &arguments) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *intT = types_.hirType(Ty::Int);
    switch (kind) {
    case Intrinsic::ArrayPop:
        builder_.arrayPop(types_.hirType(arguments[0].type.element()), arguments[0].value);
        break;
    case Intrinsic::ArraySetUnchecked: {
        Ty element = arguments[0].type.element();
        hir::Value *index = builder_.conv(intT, arguments[1].value, longT);
        builder_.arraySetUnchecked(types_.hirType(element), arguments[0].value, index,
                                   conversions_.convertTo(arguments[2], element).value);
        break;
    }
    case Intrinsic::ArrayFill: {
        Ty element = arguments[0].type.element();
        Val value = conversions_.convertTo(arguments[2], element);
        if (value.own == Own::Borrowed) // moved into the array: a borrowed value is retained first
            counting_.retainValue(value);
        builder_.arrayFill(types_.hirType(element), arguments[0].value,
                           builder_.conv(intT, arguments[1].value, longT), value.value);
        arguments[2].own = Own::Plain;
        break;
    }
    case Intrinsic::ArraySetLen:
        builder_.arraySetLen(types_.hirType(arguments[0].type.element()), arguments[0].value,
                             builder_.conv(intT, arguments[1].value, longT));
        break;
    case Intrinsic::ArrayPushReserved: {
        Ty element = arguments[0].type.element();
        Val value = conversions_.convertTo(arguments[1], element);
        if (value.own == Own::Borrowed) // moved into the array: a borrowed value is retained first
            counting_.retainValue(value);
        builder_.arrayPushReserved(types_.hirType(element), arguments[0].value, value.value);
        arguments[1].own = Own::Plain; // the array owns it now: nothing left to release here
        break;
    }
    case Intrinsic::ArrayReserve:
        builder_.arrayReserve(types_.hirType(arguments[0].type.element()), arguments[0].value,
                              builder_.conv(intT, arguments[1].value, longT));
        break;
    default:
        break;
    }
}

Val IntrinsicEmitter::emitStringIntrinsic(Intrinsic kind, const std::vector<Val> &arguments) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *intT = types_.hirType(Ty::Int);
    Val result{nullptr, Own::Plain, Ty::Void};
    switch (kind) {
    case Intrinsic::StringSlice: {
        // one block: the allocation, then the full copy as its first use (string_new_uninit)
        hir::Value *from = builder_.conv(intT, arguments[1].value, longT);
        hir::Value *count = builder_.conv(intT, arguments[2].value, longT);
        result = {strings_.emitStringSlice(arguments[0].value, from, count), Own::Owned,
                  Ty::String};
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
    case Intrinsic::StringToBytes: {
        result = {strings_.emitStringToBytes(arguments[0].value), Own::Owned,
                  Ty::arrayOf(Ty::Byte)};
        break;
    }
    case Intrinsic::BytesToString: {
        result = {strings_.emitBytesToString(arguments[0].value), Own::Owned, Ty::String};
        break;
    }
    case Intrinsic::StringLetters:
        result = {builder_.conv(longT, builder_.stringLetters(arguments[0].value), intT),
                  Own::Plain, Ty::Int};
        break;
    case Intrinsic::StringSetLetters:
        builder_.stringSetLetters(arguments[0].value,
                                  builder_.conv(intT, arguments[1].value, longT));
        break;
    case Intrinsic::BytesFind:
        result = {builder_.conv(longT,
                                builder_.bytesFind(arguments[0].value, arguments[1].value,
                                                   builder_.conv(intT, arguments[2].value, longT)),
                                intT),
                  Own::Plain, Ty::Int};
        break;
    case Intrinsic::StringCopy:
        builder_.bytesCopy(arguments[0].value, builder_.conv(intT, arguments[1].value, longT),
                           arguments[2].value, builder_.conv(intT, arguments[3].value, longT),
                           builder_.conv(intT, arguments[4].value, longT));
        break;
    default:
        break;
    }
    return result;
}

// `__hash(x)`: a string by its bytes, everything else by its value widened to 64 bits.
Val IntrinsicEmitter::emitHash(const Val &value) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Value *hash = nullptr;
    if (value.type == Ty::String) {
        hash = builder_.callRuntime(longT, "rt_hash_string", {value.value});
    } else {
        hir::Type *sourceT = types_.hirType(value.type);
        hir::Value *wide = value.value;
        if (value.type == Ty::Bool)
            wide = builder_.select(longT, value.value, builder_.constSigned(longT, 1),
                                   builder_.constSigned(longT, 0));
        else if (sourceT != longT)
            wide = builder_.convWrap(sourceT, value.value, longT);
        hash = builder_.callRuntime(longT, "rt_hash_integer", {wide});
    }
    return {builder_.convWrap(longT, hash, types_.hirType(Ty::Ulong)), Own::Plain, Ty::Ulong};
}

} // namespace saqut::compiler::emit

// HandleEmitter: see HandleEmitter.h.
#include "compiler/emit/HandleEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

bool isIntegerSlot(Ty type) { return isIntegerTy(type) || type.is(TyKind::Enum); }

std::string atomicWidth(Ty type) { return type == Ty::Int || type == Ty::Uint ? "32" : "64"; }

} // namespace

// The runtime owns what the slot points at.
bool HandleEmitter::isReferenceSlot(Ty type) {
    type = context_.concrete(type);
    return !(isIntegerSlot(type) || type == Ty::Bool || type == Ty::Double);
}

hir::Value *HandleEmitter::toSlot(Val value) {
    Ty type = context_.concrete(value.type);
    hir::Type *longT = types_.hirType(Ty::Long);
    if (type == Ty::Bool)
        return builder_.select(longT, value.value, builder_.constSigned(longT, 1),
                               builder_.constSigned(longT, 0));
    if (type == Ty::Double)
        return builder_.callRuntime(longT, "rt_bits_of_f64", {value.value});
    if (isIntegerSlot(type))
        return builder_.convWrap(types_.hirType(type), value.value, longT);
    if (isReferenceTy(type) && value.own != Own::Owned)
        counting_.retainValue(value);
    if (type == Ty::String || isHandleTy(type) || type.is(TyKind::Array) ||
        type.is(TyKind::Struct) || (type.is(TyKind::Optional) && isNativeOptional(type)))
        return builder_.refBits(types_.hirType(type), value.value);
    Ty box = types_.syntheticStruct({{"value", type}});
    hir::Value *stored = value.value;
    if (type == Ty::Decimal && compilerMutation() == 782) // mutation 782: the box cuts the fraction
        stored =
            builder_.conv(types_.hirType(type), builder_.conv(types_.hirType(type), stored, longT),
                          types_.hirType(type));
    hir::Value *object = builder_.objNew(types_.hirType(box), {{0, stored}});
    return builder_.refBits(types_.hirType(box), object);
}

// The value of the slot, owned: the slot's reference passes to it.
Val HandleEmitter::fromSlot(Ty type, hir::Value *bits) {
    type = context_.concrete(type);
    hir::Type *longT = types_.hirType(Ty::Long);
    if (type == Ty::Bool)
        return {builder_.compare(hir::Op::Ne, longT, bits, builder_.constSigned(longT, 0)),
                Own::Plain, type};
    if (type == Ty::Double)
        return {builder_.callRuntime(types_.hirType(type), "rt_f64_of_bits", {bits}), Own::Plain,
                type};
    if (isIntegerSlot(type))
        return {builder_.convWrap(longT, bits, types_.hirType(type)), Own::Plain, type};
    if (type == Ty::String || isHandleTy(type) || type.is(TyKind::Array) ||
        type.is(TyKind::Struct) || (type.is(TyKind::Optional) && isNativeOptional(type)))
        return {builder_.bitsRef(types_.hirType(type), bits), Own::Owned, type};
    Ty box = types_.syntheticStruct({{"value", type}});
    hir::Value *object = builder_.bitsRef(types_.hirType(box), bits);
    Val value{builder_.fieldGet(types_.hirType(box), object, 0), Own::Plain, type};
    if (isReferenceTy(type)) {
        value.own = Own::Borrowed;
        counting_.retainValue(value);
        value.own = Own::Owned;
    }
    builder_.release(types_.hirType(box), object);
    return value;
}

Val HandleEmitter::emitNewHandle(Ty type, const std::vector<Val> &arguments) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Value *bits = nullptr;
    if (isChannelTy(type) || isMutexTy(type)) {
        hir::Value *references =
            builder_.constSigned(longT, isReferenceSlot(type.parameters()[0]) ? 1 : 0);
        if (isMutexTy(type))
            bits = builder_.callRuntime(longT, "rt_mutex_new", {references});
        else
            bits = builder_.callRuntime(
                longT, "rt_channel_new",
                {builder_.conv(types_.hirType(Ty::Int), arguments[0].value, longT), references});
    } else if (context_.concrete(type.structInfo()->fields[0].type) == Ty::Decimal) {
        bits = builder_.callRuntime(longT, "rt_dec_atomic_new", {arguments[0].value});
    } else {
        bits = builder_.callRuntime(longT, "rt_atomic_new", {toSlot(arguments[0])});
    }
    return {builder_.bitsRef(types_.hirType(type), bits), Own::Owned, type};
}

// `ch.length`, `ch.capacity`: reads of the handle; a temporary channel is released afterwards.
Val HandleEmitter::emitChannelMember(BuiltinMember member, const Val &channel) {
    hir::Value *self =
        builder_.refBits(types_.hirType(context_.concrete(channel.type)), channel.value);
    const char *symbol =
        member == BuiltinMember::ChannelLength ? "rt_channel_length" : "rt_channel_capacity";
    Val count{builder_.callRuntime(types_.hirType(Ty::Long), symbol, {self}), Own::Plain, Ty::Long};
    Val result{flow_.toInt(count.value), Own::Plain, Ty::Int};
    if (compilerMutation() != 275) // mutation 275: a temporary channel leaks
        counting_.releaseIfOwned(channel);
    return result;
}

Val HandleEmitter::emitHandleCall(Intrinsic intrinsic, std::vector<Val> &arguments) {
    Ty handle = context_.concrete(arguments[0].type);
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *boolT = builder_.boolType();
    hir::Type *voidT = builder_.voidType();
    Ty element = isChannelTy(handle) || isMutexTy(handle)
                     ? context_.concrete(handle.parameters()[0])
                     : context_.concrete(handle.structInfo()->fields[0].type);
    hir::Value *self = builder_.refBits(types_.hirType(handle), arguments[0].value);
    // `atomic<decimal>` does not fit the 64 bit slot: its operations take the value itself
    if (!isChannelTy(handle) && !isMutexTy(handle) && element == Ty::Decimal)
        return decimalAtomic(intrinsic, self, arguments);
    auto slot = [&](size_t index) {
        Val value = conversions_.convertTo(arguments[index], element);
        hir::Value *bits = toSlot(value);
        arguments[index].own = Own::Plain; // the runtime has the reference
        return bits;
    };
    switch (intrinsic) {
    case Intrinsic::ChannelSend:
        return {builder_.callRuntime(boolT, "rt_channel_send", {self, slot(1)}), Own::Plain,
                Ty::Bool};
    case Intrinsic::ChannelClose:
        builder_.callRuntime(voidT, "rt_channel_close", {self});
        break;
    case Intrinsic::MutexLock:
        return {
            builder_.callRuntime(boolT, "rt_mutex_lock", {self, builder_.constSigned(longT, 0)}),
            Own::Plain, Ty::Bool};
    case Intrinsic::MutexUnlock:
        builder_.callRuntime(voidT, "rt_mutex_unlock", {self, slot(1)});
        break;
    case Intrinsic::MutexGet: {
        hir::Value *bits = builder_.callRuntime(longT, "rt_mutex_get", {self});
        Val item = fromSlot(element, bits);
        Ty optional = Ty::optionalOf(element);
        return {optionals_.optionalWrap(optional, item.value),
                isReferenceTy(optional) ? Own::Owned : Own::Plain, optional};
    }
    case Intrinsic::ChannelReceive:
        return receive(self, element);
    case Intrinsic::AtomicGet:
        return fromSlot(
            element, builder_.callRuntime(longT, "rt_atomic_load" + atomicWidth(element), {self}));
    case Intrinsic::AtomicSet:
        builder_.callRuntime(voidT, "rt_atomic_store" + atomicWidth(element), {self, slot(1)});
        break;
    case Intrinsic::AtomicCas: {
        hir::Value *expected = slot(1);
        hir::Value *desired = slot(2);
        return {builder_.callRuntime(boolT, "rt_atomic_cas" + atomicWidth(element),
                                     {self, expected, desired}),
                Own::Plain, Ty::Bool};
    }
    case Intrinsic::AtomicAdd:
    case Intrinsic::AtomicSub:
        atomicStep(intrinsic, element, self, slot(1));
        break;
    default:
        break;
    }
    return {nullptr, Own::Plain, Ty::Void};
}

Val HandleEmitter::decimalAtomic(Intrinsic intrinsic, hir::Value *self,
                                 std::vector<Val> &arguments) {
    auto value = [&](size_t index) {
        return conversions_.convertTo(arguments[index], Ty::Decimal).value;
    };
    hir::Type *voidT = builder_.voidType();
    switch (intrinsic) {
    case Intrinsic::AtomicGet:
        return {builder_.callRuntime(types_.hirType(Ty::Decimal), "rt_dec_atomic_load", {self}),
                Own::Plain, Ty::Decimal};
    case Intrinsic::AtomicSet:
        builder_.callRuntime(voidT, "rt_dec_atomic_store", {self, value(1)});
        break;
    case Intrinsic::AtomicCas: {
        hir::Value *expected = value(1);
        hir::Value *desired = value(2);
        return {builder_.callRuntime(builder_.boolType(), "rt_dec_atomic_cas",
                                     {self, expected, desired}),
                Own::Plain, Ty::Bool};
    }
    case Intrinsic::AtomicAdd:
        return {builder_.callRuntime(builder_.boolType(), "rt_dec_atomic_add", {self, value(1)}),
                Own::Plain, Ty::Bool};
    case Intrinsic::AtomicSub:
        return {builder_.callRuntime(builder_.boolType(), "rt_dec_atomic_sub", {self, value(1)}),
                Own::Plain, Ty::Bool};
    default:
        break;
    }
    return {nullptr, Own::Plain, Ty::Void};
}

// `ch.receive()`: null once the channel is closed and drained.
Val HandleEmitter::receive(hir::Value *self, Ty element) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *boolT = builder_.boolType();
    Ty optional = Ty::optionalOf(element);
    hir::Var *result = builder_.declareVariable(
        types_.hirType(optional), context_.uniqueName("received"), types_.zeroValue(optional));
    builder_.markVariableArtificial(result);
    hir::Value *taken = builder_.callRuntime(boolT, "rt_channel_receive", {self});
    hir::Block *some = builder_.declareBlock(context_.uniqueName("received.some"));
    hir::Block *done = builder_.declareBlock(context_.uniqueName("received.done"));
    builder_.condBr(taken, some, done);
    flow_.startBlock(some);
    Val item = fromSlot(element, builder_.callRuntime(longT, "rt_channel_received", {}));
    builder_.assignTo(
        builder_.copy(types_.hirType(optional), optionals_.optionalWrap(optional, item.value)),
        result);
    builder_.br(done);
    flow_.startBlock(done);
    return {result, isReferenceTy(optional) ? Own::Owned : Own::Plain, optional};
}

void HandleEmitter::atomicStep(Intrinsic intrinsic, Ty element, hir::Value *self,
                               hir::Value *amount) {
    std::string name = intrinsic == Intrinsic::AtomicAdd ? "rt_atomic_add_" : "rt_atomic_sub_";
    name += (element == Ty::Uint ? "u" : "i") + atomicWidth(element);
    builder_.callRuntime(builder_.voidType(), name, {self, amount});
}

} // namespace saqut::compiler::emit

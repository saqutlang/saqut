// HIR generation: channels, mutexes and atomics (docs/ADR.md ADR-9/6). They are runtime objects;
// the typed methods of the std classes become runtime calls, and a value travels as a 64 bit slot:
// a reference as its bits, an integer widened, a double by its bits, and a value of more than one
// word (an opt or Result of a number) in a box of its own.
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

namespace {

bool isIntegerSlot(Ty type) { return isIntegerTy(type) || type.is(TyKind::Enum); }

std::string atomicWidth(Ty type) { return type == Ty::Int || type == Ty::Uint ? "32" : "64"; }

} // namespace

// The runtime owns what the slot points at.
bool HirEmitter::isReferenceSlot(Ty type) {
    type = concrete(type);
    return !(isIntegerSlot(type) || type == Ty::Bool || type == Ty::Double);
}

hir::Value *HirEmitter::toSlot(Val value) {
    Ty type = concrete(value.type);
    hir::Type *longT = hirType(Ty::Long);
    if (type == Ty::Bool)
        return builder_.select(longT, value.value, builder_.constSigned(longT, 1),
                               builder_.constSigned(longT, 0));
    if (type == Ty::Double)
        return builder_.callRuntime(longT, "rt_bits_of_f64", {value.value});
    if (isIntegerSlot(type))
        return builder_.convWrap(hirType(type), value.value, longT);
    if (isReferenceTy(type) && value.own != Own::Owned)
        retainValue(value);
    if (type == Ty::String || isHandleTy(type) || type.is(TyKind::Array) ||
        type.is(TyKind::Struct) || (type.is(TyKind::Optional) && isNativeOptional(type)))
        return builder_.refBits(hirType(type), value.value);
    Ty box = syntheticStruct({{"value", type}});
    hir::Value *object = builder_.objNew(hirType(box), {{0, value.value}});
    return builder_.refBits(hirType(box), object);
}

// The value of the slot, owned: the slot's reference passes to it.
HirEmitter::Val HirEmitter::fromSlot(Ty type, hir::Value *bits) {
    type = concrete(type);
    hir::Type *longT = hirType(Ty::Long);
    if (type == Ty::Bool)
        return {builder_.compare(hir::Op::Ne, longT, bits, builder_.constSigned(longT, 0)),
                Own::Plain, type};
    if (type == Ty::Double)
        return {builder_.callRuntime(hirType(type), "rt_f64_of_bits", {bits}), Own::Plain, type};
    if (isIntegerSlot(type))
        return {builder_.convWrap(longT, bits, hirType(type)), Own::Plain, type};
    if (type == Ty::String || isHandleTy(type) || type.is(TyKind::Array) ||
        type.is(TyKind::Struct) || (type.is(TyKind::Optional) && isNativeOptional(type)))
        return {builder_.bitsRef(hirType(type), bits), Own::Owned, type};
    Ty box = syntheticStruct({{"value", type}});
    hir::Value *object = builder_.bitsRef(hirType(box), bits);
    Val value{builder_.fieldGet(hirType(box), object, 0), Own::Plain, type};
    if (isReferenceTy(type)) {
        value.own = Own::Borrowed;
        retainValue(value);
        value.own = Own::Owned;
    }
    builder_.release(hirType(box), object);
    return value;
}

HirEmitter::Val HirEmitter::emitNewHandle(Ty type, const std::vector<Val> &arguments) {
    hir::Type *longT = hirType(Ty::Long);
    hir::Value *bits = nullptr;
    if (isChannelTy(type) || isMutexTy(type)) {
        hir::Value *references =
            builder_.constSigned(longT, isReferenceSlot(type.parameters()[0]) ? 1 : 0);
        if (isMutexTy(type))
            bits = builder_.callRuntime(longT, "rt_mutex_new", {references});
        else
            bits = builder_.callRuntime(
                longT, "rt_channel_new",
                {builder_.conv(hirType(Ty::Int), arguments[0].value, longT), references});
    } else {
        bits = builder_.callRuntime(longT, "rt_atomic_new", {toSlot(arguments[0])});
    }
    return {builder_.bitsRef(hirType(type), bits), Own::Owned, type};
}

// `ch.length`, `ch.capacity`: reads of the handle; a temporary channel is released afterwards.
HirEmitter::Val HirEmitter::emitChannelMember(BuiltinMember member, const Val &channel) {
    hir::Value *self = builder_.refBits(hirType(concrete(channel.type)), channel.value);
    const char *symbol =
        member == BuiltinMember::ChannelLength ? "rt_channel_length" : "rt_channel_capacity";
    Val count{builder_.callRuntime(hirType(Ty::Long), symbol, {self}), Own::Plain, Ty::Long};
    Val result{toInt(count.value), Own::Plain, Ty::Int};
    if (compilerMutation() != 275) // mutation 275: a temporary channel leaks
        releaseIfOwned(channel);
    return result;
}

HirEmitter::Val HirEmitter::emitHandleCall(Intrinsic intrinsic, std::vector<Val> &arguments) {
    Ty handle = concrete(arguments[0].type);
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *boolT = builder_.boolType();
    hir::Type *voidT = builder_.voidType();
    Ty element = isChannelTy(handle) || isMutexTy(handle)
                     ? concrete(handle.parameters()[0])
                     : concrete(handle.structInfo()->fields[0].type);
    hir::Value *self = builder_.refBits(hirType(handle), arguments[0].value);
    auto slot = [&](size_t index) {
        Val value = convertTo(arguments[index], element);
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
        return {optionalWrap(optional, item.value),
                isReferenceTy(optional) ? Own::Owned : Own::Plain, optional};
    }
    case Intrinsic::ChannelReceive: {
        Ty optional = Ty::optionalOf(element);
        hir::Var *result = builder_.declareVariable(hirType(optional), uniqueName("received"),
                                                    zeroValue(optional));
        builder_.markVariableArtificial(result);
        hir::Value *taken = builder_.callRuntime(boolT, "rt_channel_receive", {self});
        hir::Block *some = builder_.declareBlock(uniqueName("received.some"));
        hir::Block *done = builder_.declareBlock(uniqueName("received.done"));
        builder_.condBr(taken, some, done);
        startBlock(some);
        Val item = fromSlot(element, builder_.callRuntime(longT, "rt_channel_received", {}));
        builder_.assignTo(builder_.copy(hirType(optional), optionalWrap(optional, item.value)),
                          result);
        builder_.br(done);
        startBlock(done);
        return {result, isReferenceTy(optional) ? Own::Owned : Own::Plain, optional};
    }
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
    case Intrinsic::AtomicSub: {
        std::string name = intrinsic == Intrinsic::AtomicAdd ? "rt_atomic_add_" : "rt_atomic_sub_";
        name += (element == Ty::Uint ? "u" : "i") + atomicWidth(element);
        builder_.callRuntime(voidT, name, {self, slot(1)});
        break;
    }
    default:
        break;
    }
    return {nullptr, Own::Plain, Ty::Void};
}

} // namespace saqut::compiler

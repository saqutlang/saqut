// TextEmitter: see TextEmitter.h.
#include "compiler/emit/TextEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/ObjectEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/StringEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::SyntaxNode;

Val TextEmitter::emitText(const SyntaxNode &node, const Val &value, bool element) {
    Ty type = context_.concrete(value.type);
    Val typed = value;
    typed.type = type;
    if (type.is(TyKind::Enum))
        return emitEnumName(node, typed);
    if (type.is(TyKind::Optional))
        return emitOptional(node, typed, element);
    if (type.is(TyKind::Struct) && type.structInfo()->classInfo != nullptr && !element)
        return objects_.emitToString(type, typed);
    if (type == Ty::String && !element) {
        counting_.retainValue(typed);
        return {typed.value, Own::Owned, Ty::String};
    }
    return strings_.emitElementText(node, typed);
}

// A chain of tests over the members of this enum, so only a program that asks has the names. A
// value without a name (an enum nobody gave a value) is written as its number.
Val TextEmitter::emitEnumName(const SyntaxNode &node, const Val &given) {
    const Val value = counting_.spill(given); // read in several blocks
    hir::Type *intT = types_.hirType(Ty::Int);
    hir::Var *slot = locals_.declareLocal(Ty::String, "enum.text");
    builder_.markVariableArtificial(slot);
    LazyBlock end{context_.uniqueName("enum.text.end"), nullptr};
    for (const EnumMember &member : value.type.enumInfo()->members) {
        hir::Value *same = builder_.compare(hir::Op::Eq, intT, value.value,
                                            builder_.constSigned(intT, member.value));
        hir::Block *named = builder_.declareBlock(context_.uniqueName("enum.named"));
        hir::Block *next = builder_.declareBlock(context_.uniqueName("enum.next"));
        builder_.condBr(same, named, next);
        flow_.startBlock(named);
        // mutation 1000: every value has the first member's name
        const std::string &name =
            compilerMutation() == 1000 ? value.type.enumInfo()->members.front().name : member.name;
        counting_.storeRaw(
            slot, counting_.makeOwned({builder_.stringConst(name), Own::Borrowed, Ty::String}));
        builder_.br(flow_.useLazy(end));
        flow_.startBlock(next);
    }
    counting_.storeRaw(slot,
                       strings_.emitFormatInteger({value.value, Own::Plain, Ty::Int}, Ty::Int, ""));
    builder_.br(flow_.useLazy(end));
    flow_.finishValueForm(end);
    return counting_.readSlot(slot, Ty::String);
}

Val TextEmitter::emitOptional(const SyntaxNode &node, const Val &given, bool element) {
    const Val value = counting_.spill(given); // read in several blocks
    Ty inner = value.type.element();
    hir::Var *slot = locals_.declareLocal(Ty::String, "opt.text");
    builder_.markVariableArtificial(slot);
    LazyBlock end{context_.uniqueName("opt.text.end"), nullptr};
    hir::Block *present = builder_.declareBlock(context_.uniqueName("opt.text.some"));
    hir::Block *absent = builder_.declareBlock(context_.uniqueName("opt.text.none"));
    builder_.condBr(optionals_.optionalHas(value.type, value.value), present, absent);
    flow_.startBlock(present);
    Val held{optionals_.optionalGet(value.type, value.value),
             isReferenceTy(inner) ? Own::Borrowed : Own::Plain, inner};
    counting_.storeRaw(slot, counting_.makeOwned(emitText(node, held, element)));
    builder_.br(flow_.useLazy(end));
    flow_.startBlock(absent);
    // mutation 1001: a missing value writes nothing
    const char *missing = compilerMutation() == 1001 ? "" : "null";
    counting_.storeRaw(
        slot, counting_.makeOwned({builder_.stringConst(missing), Own::Borrowed, Ty::String}));
    builder_.br(flow_.useLazy(end));
    flow_.finishValueForm(end);
    return counting_.readSlot(slot, Ty::String);
}

} // namespace saqut::compiler::emit

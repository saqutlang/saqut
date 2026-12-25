// ForeignEmitter: the `struct`s of `extern` blocks (runtime/foreign_struct.cpp). To saQut code one
// is an ordinary struct; C is given a copy of its fields in C layout, and what C gives is read
// into a new object.
#include "compiler/emit/ForeignEmitter.h"

#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using rt::ForeignKind;

void ForeignEmitter::packStruct(const StructInfo &info, hir::Value *object, hir::Value *address,
                                uint32_t start) {
    hir::Type *longT = types_.hirType(Ty::Long);
    for (size_t i = 0; i < info.fields.size(); ++i) {
        const CLayout::Member &member = info.layout->members[i];
        // mutation 1097: every field is written at the start of its struct
        uint32_t offset = start + (compilerMutation() == 1097 ? 0 : member.offset);
        hir::Value *field = number(static_cast<int64_t>(i));
        if (member.kind == ForeignKind::Struct) {
            packStruct(*info.fields[i].type.structInfo(),
                       runtime(longT, "rt_foreign_inner", {object, field}), address, offset);
        } else {
            runtime(builder_.voidType(), "rt_foreign_pack",
                    {address, builder_.constSigned(longT, offset), object, field,
                     number(static_cast<int64_t>(member.kind))});
        }
    }
}

Val ForeignEmitter::unpackStruct(const StructInfo &info, hir::Value *address, uint32_t start,
                                 std::vector<Required> &required) {
    hir::Type *longT = types_.hirType(Ty::Long);
    std::vector<hir::FieldValue> fields;
    for (size_t i = 0; i < info.fields.size(); ++i) {
        const CLayout::Member &member = info.layout->members[i];
        uint32_t offset = start + member.offset;
        Ty type = info.fields[i].type;
        std::vector<hir::Value *> operands{address, builder_.constSigned(longT, offset),
                                           number(static_cast<int64_t>(member.kind))};
        Val value;
        if (member.kind == ForeignKind::Struct)
            value = unpackStruct(*type.structInfo(), address, offset, required);
        else if (member.kind == ForeignKind::String || member.kind == ForeignKind::OptionalString) {
            bool optional = member.kind == ForeignKind::OptionalString;
            hir::Value *bits =
                runtime(longT, "rt_foreign_unpack_text",
                        {address, builder_.constSigned(longT, offset), number(optional ? 1 : 0)});
            if (!optional)
                required.push_back({bits, true, 0, info.name + "." + info.fields[i].name});
            value = {builder_.bitsRef(types_.hirType(type), bits), Own::Owned, type};
        } else if (member.kind == ForeignKind::Float32 || member.kind == ForeignKind::Float64)
            value = {runtime(types_.hirType(Ty::Double), "rt_foreign_unpack_real", operands),
                     Own::Plain, type};
        else
            value = fromWord(runtime(longT, "rt_foreign_unpack", operands), type);
        fields.push_back({static_cast<int>(i), value.value});
    }
    Ty type = Ty::structOf(const_cast<StructInfo *>(&info));
    return {builder_.objNew(types_.hirType(type), fields), Own::Owned, type};
}

void ForeignEmitter::handOverStruct(int index, const ForeignSignature::Parameter &parameter,
                                    const Val &value) {
    Ty concrete = context_.concrete(value.type);
    Ty plain = parameter.kind == ForeignKind::OptionalStruct ? concrete.element() : concrete;
    const StructInfo &info = *plain.structInfo();
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Value *object = builder_.refBits(types_.hirType(concrete), value.value);
    hir::Value *address =
        runtime(longT, "rt_foreign_struct",
                {number(index),
                 builder_.constSigned(longT, static_cast<int64_t>(info.layout->size)), object});
    packStruct(info, object, address, 0);
}

// The object is made for NULL too, of zeros, and the runtime drops it again (rt_foreign_keep): 0
// stands for NULL, as in the makers of handles (ForeignHandleEmitter.cpp).
Val ForeignEmitter::structAt(hir::Value *address, Ty resultType, std::vector<Required> &required) {
    Ty plain = resultType.is(TyKind::Optional) ? resultType.element() : resultType;
    Val object = unpackStruct(*plain.structInfo(), address, 0, required);
    hir::Value *bits = builder_.refBits(types_.hirType(plain), object.value);
    hir::Value *kept = runtime(types_.hirType(Ty::Long), "rt_foreign_keep", {bits, address});
    return {builder_.bitsRef(types_.hirType(resultType), kept), Own::Owned, resultType};
}

} // namespace saqut::compiler::emit

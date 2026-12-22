#include "backend/LoweringDebug.h"
#include <llvm/BinaryFormat/Dwarf.h>
#include <string>
#include <vector>

namespace saqut::backend::lowering {

using namespace saqut::lir;

llvm::DIType *DebugTypes::diOf(const DIType *t) {
    if (!t)
        return nullptr;
    auto it = diModel_.find(t);
    if (it != diModel_.end())
        return it->second;
    llvm::DIType *r = nullptr;
    switch (t->kind) {
    case DIType::Kind::Basic:
        r = basicType(t);
        break;
    case DIType::Kind::Pointer:
        r = dib_->createPointerType(diOf(t->target), 64, 0, std::nullopt, t->name);
        break;
    case DIType::Kind::FlexArray: { // an array whose length is kept in memory (no count)
        auto *sub = dib_->getOrCreateSubrange(0, (int64_t)-1);
        auto *e = diOf(t->target);
        r = dib_->createArrayType(0, e ? e->getAlignInBits() : 8, e, dib_->getOrCreateArray({sub}));
        break;
    }
    case DIType::Kind::Struct:
        r = compositeType(t);
        break;
    }
    diModel_[t] = r;
    return r;
}

llvm::DIType *DebugTypes::basicType(const DIType *t) {
    unsigned enc = t->enc == DIType::Enc::Signed     ? llvm::dwarf::DW_ATE_signed
                   : t->enc == DIType::Enc::Unsigned ? llvm::dwarf::DW_ATE_unsigned
                   : t->enc == DIType::Enc::Float    ? llvm::dwarf::DW_ATE_float
                   : t->enc == DIType::Enc::Bool     ? llvm::dwarf::DW_ATE_boolean
                                                     : llvm::dwarf::DW_ATE_signed_char;
    return dib_->createBasicType(t->name, t->bits, enc);
}

// for self-referencing types, first a temporary composite, then the real one
llvm::DIType *DebugTypes::compositeType(const DIType *t) {
    auto &DL = out_.getDataLayout();
    unsigned tag = t->isClass ? llvm::dwarf::DW_TAG_class_type : llvm::dwarf::DW_TAG_structure_type;
    auto *st = llvm::cast<llvm::StructType>(types_.ty(t->layout));
    auto *lay = DL.getStructLayout(st);
    auto *tmp = dib_->createReplaceableCompositeType(
        tag, t->name, namespace_, files_[0], 0, 0, lay->getSizeInBits(),
        DL.getABITypeAlign(st).value() * 8, llvm::DINode::FlagZero, t->name);
    diModel_[t] = tmp;
    auto members = compositeMembers(t, tmp, st);
    auto elems = dib_->getOrCreateArray(members);
    llvm::DICompositeType *real =
        t->isClass
            ? dib_->createClassType(namespace_, t->name, files_[0], 0, lay->getSizeInBits(),
                                    DL.getABITypeAlign(st).value() * 8, 0, llvm::DINode::FlagZero,
                                    nullptr, elems, 0, nullptr, nullptr, t->name)
            : dib_->createStructType(namespace_, t->name, files_[0], 0, lay->getSizeInBits(),
                                     DL.getABITypeAlign(st).value() * 8, llvm::DINode::FlagZero,
                                     nullptr, elems, 0, nullptr, t->name);
    // all uses of the temporary node (member scopes, self pointers) are redirected to the real one
    return dib_->replaceTemporary(llvm::TempDIType(tmp), real);
}

std::vector<llvm::Metadata *>
DebugTypes::compositeMembers(const DIType *t, llvm::DICompositeType *tmp, llvm::StructType *st) {
    auto &DL = out_.getDataLayout();
    auto *lay = DL.getStructLayout(st);
    std::vector<llvm::Metadata *> members;
    for (auto &m : t->members) {
        auto *ft = st->getElementType(m.field);
        members.push_back(dib_->createMemberType(
            tmp, m.name, files_[0], 0, DL.getTypeSizeInBits(ft), DL.getABITypeAlign(ft).value() * 8,
            lay->getElementOffsetInBits(m.field),
            m.artificial ? llvm::DINode::FlagArtificial : llvm::DINode::FlagZero, diOf(m.type)));
    }
    return members;
}

llvm::DIType *DebugTypes::diTy(const Type *t) {
    auto it = diTypes_.find(t);
    if (it != diTypes_.end())
        return it->second;
    llvm::DIType *r = nullptr;
    switch (t->kind) {
    case TypeKind::Void:
        r = nullptr;
        break;
    case TypeKind::Int:
        r = t->bits == 1 ? dib_->createBasicType("bool", 8, llvm::dwarf::DW_ATE_boolean)
                         : dib_->createBasicType("i" + std::to_string(t->bits), t->bits,
                                                 llvm::dwarf::DW_ATE_signed);
        break;
    case TypeKind::Float:
        r = dib_->createBasicType(t->str(), t->bits, llvm::dwarf::DW_ATE_float);
        break;
    case TypeKind::Ptr:
    case TypeKind::Func:
        r = dib_->createPointerType(nullptr, 64);
        break;
    // gdb shows the raw i128; the real value = raw / 10^18 (a pretty-printer in the future)
    case TypeKind::Dec:
        r = dib_->createBasicType("dec", 128, llvm::dwarf::DW_ATE_signed);
        break;
    case TypeKind::Array:
        r = arrayType(t);
        break;
    case TypeKind::Struct:
        r = structType(t);
        break;
    }
    diTypes_[t] = r;
    return r;
}

llvm::DIType *DebugTypes::arrayType(const Type *t) {
    auto &DL = out_.getDataLayout();
    auto *sub = dib_->getOrCreateSubrange(0, (int64_t)t->count);
    return dib_->createArrayType(DL.getTypeAllocSizeInBits(types_.ty(t)),
                                 DL.getABITypeAlign(types_.ty(t)).value() * 8, diTy(t->elem),
                                 dib_->getOrCreateArray({sub}));
}

llvm::DIType *DebugTypes::structType(const Type *t) {
    auto &DL = out_.getDataLayout();
    auto *st = llvm::cast<llvm::StructType>(types_.ty(t));
    auto *layout = DL.getStructLayout(st);
    std::vector<llvm::Metadata *> members;
    for (size_t i = 0; i < t->fields.size(); ++i) {
        auto *ft = types_.ty(t->fields[i]);
        members.push_back(dib_->createMemberType(
            nullptr, "f" + std::to_string(i), functionFile_, 0, DL.getTypeSizeInBits(ft),
            DL.getABITypeAlign(ft).value() * 8, layout->getElementOffsetInBits(i),
            llvm::DINode::FlagZero, diTy(t->fields[i])));
    }
    return dib_->createStructType(nullptr, t->name.empty() ? "struct" : t->name, functionFile_, 0,
                                  layout->getSizeInBits(), DL.getABITypeAlign(st).value() * 8,
                                  llvm::DINode::FlagZero, nullptr, dib_->getOrCreateArray(members));
}

} // namespace saqut::backend::lowering

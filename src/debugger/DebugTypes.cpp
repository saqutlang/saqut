// Copying DWARF types (DebugTypes.h).
#include "debugger/DebugTypes.h"

#include <llvm/BinaryFormat/Dwarf.h>
#include <llvm/DebugInfo/DWARF/DWARFContext.h>
#include <llvm/DebugInfo/DWARF/DWARFDie.h>

namespace saqut::debugger {

namespace dwarf = llvm::dwarf;

namespace {

llvm::DWARFDie referenced(const llvm::DWARFDie &die) {
    return die.getAttributeValueAsReferencedDie(dwarf::DW_AT_type);
}

std::string nameOf(const llvm::DWARFDie &die) {
    const char *name = die.getName(llvm::DINameKind::ShortName);
    return name != nullptr ? name : "";
}

uint64_t unsignedOf(const llvm::DWARFDie &die, dwarf::Attribute attribute) {
    return dwarf::toUnsigned(die.find(attribute), 0);
}

} // namespace

const DebugMember *DebugType::member(const std::string &wanted) const {
    for (const DebugMember &member : members)
        if (member.name == wanted)
            return &member;
    return nullptr;
}

const DebugType *DebugTypes::of(unsigned object, const llvm::DWARFDie &die) {
    if (!die.isValid())
        return nullptr;
    auto key = std::make_pair(object, die.getOffset());
    auto found = types_.find(key);
    if (found != types_.end())
        return found->second.get();
    // entered before it is filled: a type may refer to itself
    DebugType &type = *types_.emplace(key, std::make_unique<DebugType>()).first->second;
    fill(object, type, die);
    return &type;
}

const DebugType *DebugTypes::named(const std::string &name) const {
    auto found = named_.find(name);
    return found == named_.end() ? nullptr : found->second;
}

void DebugTypes::fillStructure(unsigned object, DebugType &type, const llvm::DWARFDie &die) {
    type.kind = DebugType::Kind::Structure;
    for (const llvm::DWARFDie &child : die.children()) {
        if (child.getTag() != dwarf::DW_TAG_member || child.find(dwarf::DW_AT_artificial))
            continue;
        type.members.push_back({nameOf(child),
                                unsignedOf(child, dwarf::DW_AT_data_member_location),
                                of(object, referenced(child))});
    }
    named_.emplace(type.name, &type);
}

void DebugTypes::fill(unsigned object, DebugType &type, const llvm::DWARFDie &die) {
    type.name = nameOf(die);
    type.size = unsignedOf(die, dwarf::DW_AT_byte_size);
    switch (die.getTag()) {
    case dwarf::DW_TAG_base_type: {
        uint64_t encoding = unsignedOf(die, dwarf::DW_AT_encoding);
        type.kind = encoding == dwarf::DW_ATE_float      ? DebugType::Kind::Float
                    : encoding == dwarf::DW_ATE_boolean  ? DebugType::Kind::Bool
                    : encoding == dwarf::DW_ATE_unsigned ? DebugType::Kind::Unsigned
                                                         : DebugType::Kind::Signed;
        break;
    }
    case dwarf::DW_TAG_pointer_type:
        type.kind = DebugType::Kind::Pointer;
        type.size = 8;
        type.target = of(object, referenced(die));
        if (type.name.empty() && type.target != nullptr)
            type.name = type.target->name + " *";
        break;
    case dwarf::DW_TAG_structure_type:
    case dwarf::DW_TAG_class_type:
        fillStructure(object, type, die);
        break;
    case dwarf::DW_TAG_array_type:
        type.kind = DebugType::Kind::FlexibleArray;
        type.target = of(object, referenced(die));
        break;
    default:
        break;
    }
}

} // namespace saqut::debugger

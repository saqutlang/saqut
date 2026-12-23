#include "heavyir/PrinterNames.h"
#include "heavyir/PrinterText.h"
#include "support/DecimalText.h"

namespace saqut::hir::printing {

std::string ValueNames::name(const Value *v) {
    switch (v->vkind) {
    case ValueKind::ConstInt:
        return fmtInt(static_cast<const ConstInt *>(v));
    case ValueKind::ConstFloat:
        return fmtFloat(static_cast<const ConstFloat *>(v)->value);
    case ValueKind::ConstDec:
        return decimal::format(static_cast<const ConstDec *>(v)->raw);
    case ValueKind::ConstBool:
        return static_cast<const ConstBool *>(v)->value ? "true" : "false";
    case ValueKind::ConstNull:
        return "null";
    case ValueKind::ConstZero:
        return "zeroinit";
    case ValueKind::ConstStr:
        return escape(static_cast<const ConstStr *>(v)->text);
    default:
        break;
    }
    auto it = names_.find(v);
    if (it != names_.end())
        return it->second;
    bool isVar = v->vkind == ValueKind::Var;
    auto &used = isVar ? usedVariables_ : used_;
    std::string base =
        nameOk(v->name) ? v->name : (isVar ? "v" : "") + std::to_string(isVar ? vnext_++ : next_++);
    std::string n = base;
    for (unsigned k = 1; used.count(n); ++k)
        n = base + "." + std::to_string(k);
    used.insert(n);
    return names_[v] = (isVar ? "$" : "%") + n;
}

std::string ValueNames::block(const Block *b) {
    auto it = blockNames_.find(b);
    if (it != blockNames_.end())
        return it->second;
    std::string base =
        nameOk(b->name) && b->name != "entry" && !(b->name[0] >= '0' && b->name[0] <= '9') ? b->name
                                                                                           : "bb";
    std::string n = base;
    for (unsigned k = 1; usedBlockNames_.count(n); ++k)
        n = base + "." + std::to_string(k);
    usedBlockNames_.insert(n);
    return blockNames_[b] = n;
}

void ValueNames::reserveEntry(const Block *entry) {
    blockNames_[entry] = "entry";
    usedBlockNames_.insert("entry");
}

} // namespace saqut::hir::printing

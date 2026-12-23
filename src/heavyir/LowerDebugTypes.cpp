#include "heavyir/LowerDebugTypes.h"

namespace saqut::hir::lowering {

L::DIType *DebugTypes::diBasic(const std::string &n, unsigned bits, L::DIType::Enc e) {
    auto &t = diBasic_[n];
    if (!t) {
        t = out_.addDIType(L::DIType::Kind::Basic);
        t->name = n;
        t->bits = bits;
        t->enc = e;
    }
    return t;
}
L::DIType *DebugTypes::diPtr(L::DIType *to, const std::string &name) {
    auto *p = out_.addDIType(L::DIType::Kind::Pointer);
    p->target = to;
    p->name = name;
    return p;
}
// composite type of an obj/struct definition (visible name; class_type if the visible kind is
// "class")
L::DIType *DebugTypes::diDef(const TypeDef *d) {
    auto it = diDef_.find(d);
    if (it != diDef_.end())
        return it->second;
    auto *t = out_.addDIType(L::DIType::Kind::Struct);
    diDef_[d] = t;
    t->name = d->dbgName.empty() ? d->name : d->dbgName;
    t->isClass = d->dbgKind == "class";
    t->layout = d->isObj ? layout_.objLayout(d) : layout_.ty(d->type);
    unsigned base = 0;
    if (d->isObj) { // common header: artificial members in the debugger
        t->members.push_back({"__rc", 0, diBasic("i64", 64, L::DIType::Enc::Signed), true});
        t->members.push_back({"__desc", 1, diPtr(nullptr), true});
        base = 2;
    }
    for (size_t i = 0; i < d->fields.size(); ++i) {
        auto &f = d->fields[i];
        t->members.push_back(
            {f.dbgName.empty() ? f.name : f.dbgName, base + (unsigned)i, diOf(f.type), false});
    }
    return t;
}
// string: { __rc, __desc, len, bytes[] }: bytes ends with NUL; the debugger shows text
L::DIType *DebugTypes::diStringStruct() {
    if (diString_)
        return diString_;
    diString_ = out_.addDIType(L::DIType::Kind::Struct);
    diString_->name = "string";
    diString_->layout = layout_.strHdr();
    auto *bytes = out_.addDIType(L::DIType::Kind::FlexArray);
    bytes->target = diBasic("char", 8, L::DIType::Enc::Char);
    diString_->members = {{"__rc", 0, diBasic("i64", 64, L::DIType::Enc::Signed), true},
                          {"__desc", 1, diPtr(nullptr), true},
                          {"len", 2, diBasic("i64", 64, L::DIType::Enc::Signed), false},
                          {"letters", 3, diBasic("i64", 64, L::DIType::Enc::Signed), false},
                          {"bytes", 4, bytes, false}};
    return diString_;
}
// HeavyIR type -> debug type of the variable/field
L::DIType *DebugTypes::diOf(const Type *t) {
    auto it = di_.find(t);
    if (it != di_.end())
        return it->second;
    L::DIType *r = nullptr;
    switch (t->kind) {
    case TypeKind::Void:
        return nullptr;
    case TypeKind::Bool:
        r = diBasic("bool", 8, L::DIType::Enc::Bool);
        break;
    case TypeKind::Dec: // the debugger reads the 16 bytes and formats them by this name
        r = diBasic("dec", 128, L::DIType::Enc::Signed);
        break;
    case TypeKind::Int:
        r = diBasic(t->str(), t->bits,
                    t->isSigned ? L::DIType::Enc::Signed : L::DIType::Enc::Unsigned);
        break;
    case TypeKind::Float:
        r = diBasic(t->str(), t->bits, L::DIType::Enc::Float);
        break;
    case TypeKind::Struct:
        r = diDef(t->def);
        break;
    case TypeKind::Obj:
        r = diPtr(diDef(t->def));
        break;
    case TypeKind::String:
        r = diPtr(diStringStruct());
        break;
    case TypeKind::Opt:
        di_[t] = r = diOf(t->elem);
        return r; // a nullable pointer: same as its target
    case TypeKind::Fn:
        r = diPtr(nullptr, t->str());
        break;
    case TypeKind::StackRef:
        r = diPtr(diOf(t->elem));
        break;
    case TypeKind::AnyObj:
        r = diPtr(nullptr, t->str());
        break; // the object's own desc names its type
    case TypeKind::Bound:
        r = boundStruct(t);
        break;
    case TypeKind::Array:
        return arrayPointer(t);
    }
    di_[t] = r;
    return r;
}

// { fn, env }: two addresses
L::DIType *DebugTypes::boundStruct(const Type *t) {
    auto *r = out_.addDIType(L::DIType::Kind::Struct);
    r->name = t->str();
    r->layout = layout_.ty(t);
    r->members = {{"fn", 0, diPtr(nullptr), false}, {"env", 1, diPtr(nullptr), false}};
    return r;
}

// array<T>: { __rc, __desc, len, cap, data: T* }; the entry is made before the element type, so a
// type that contains itself ends here
L::DIType *DebugTypes::arrayPointer(const Type *t) {
    L::DIType *r = nullptr;
    di_[t] = r = diPtr(nullptr);
    auto *a = out_.addDIType(L::DIType::Kind::Struct);
    a->name = t->str();
    a->layout = layout_.arrHdr();
    a->members = {{"__rc", 0, diBasic("i64", 64, L::DIType::Enc::Signed), true},
                  {"__desc", 1, diPtr(nullptr), true},
                  {"len", 2, diBasic("i64", 64, L::DIType::Enc::Signed), false},
                  {"cap", 3, diBasic("i64", 64, L::DIType::Enc::Signed), false},
                  {"data", 4, diPtr(diOf(t->elem)), false}};
    r->target = a;
    return r;
}

} // namespace saqut::hir::lowering

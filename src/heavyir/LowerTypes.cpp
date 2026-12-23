#include "heavyir/LowerTypes.h"
#include <cctype>
#include <vector>

namespace saqut::hir::lowering {

L::Type *TypeLayout::ty(const Type *t) {
    auto it = types_.find(t);
    if (it != types_.end())
        return it->second;
    L::Type *r = nullptr;
    switch (t->kind) {
    case TypeKind::Void:
        r = lt_.voidTy();
        break;
    case TypeKind::Bool:
        r = lt_.i1();
        break;
    case TypeKind::Int:
        r = lt_.intTy(t->bits);
        break;
    case TypeKind::Float:
        r = t->bits == 32 ? lt_.f32() : lt_.f64();
        break;
    case TypeKind::Dec:
        r = lt_.dec(); // i128, 16 bytes, 16-byte aligned
        break;
    case TypeKind::Struct: {
        std::vector<L::Type *> fs;
        for (auto &f : t->def->fields)
            fs.push_back(ty(f.type));
        r = lt_.structTy(fs, t->def->name);
        break;
    }
    case TypeKind::Bound:
        r = lt_.structTy({lt_.ptr(), lt_.ptr()});
        break; // { fn, env }: one literal struct for every bound type
    default:
        r = lt_.ptr();
        break; // obj, string, array, opt, fn, stackref
    }
    types_[t] = r;
    return r;
}

// obj memory layout: { i64 rc, ptr drop, fields... }  (rt.h)
L::Type *TypeLayout::objLayout(const TypeDef *d) {
    auto it = objLayout_.find(d);
    if (it != objLayout_.end())
        return it->second;
    std::vector<L::Type *> fs{lt_.i64(), lt_.ptr()};
    for (auto &f : d->fields)
        fs.push_back(ty(f.type));
    return objLayout_[d] = lt_.structTy(fs, d->name + ".obj");
}
// string: { i64 rc, ptr desc, i64 len, i64 letters, [0 x i8] bytes }: NUL after the bytes (not
// counted in len); `letters` is the code point count, -1 while not known (rt.h)
L::Type *TypeLayout::strHdr() {
    return strHdr_ ? strHdr_
                   : strHdr_ = lt_.structTy(
                         {lt_.i64(), lt_.ptr(), lt_.i64(), lt_.i64(), lt_.arrayTy(lt_.i8(), 0)},
                         "rt.string");
}
L::Type *TypeLayout::arrHdr() {
    return arrHdr_ ? arrHdr_
                   : arrHdr_ = lt_.structTy({lt_.i64(), lt_.ptr(), lt_.i64(), lt_.i64(), lt_.ptr()},
                                            "rt.array");
}

L::Type *TypeLayout::descTy() {
    if (!descTy_)
        descTy_ = lt_.structTy({lt_.i32(), lt_.i32(), lt_.ptr(), lt_.i64(), lt_.ptr(), lt_.ptr(),
                                lt_.i32(), lt_.i32(), lt_.ptr(), lt_.i64(), lt_.i32(), lt_.i32(),
                                lt_.ptr()},
                               "rt.typedesc");
    return descTy_;
}

std::string mangle(const Type *t) {
    std::string s = t->str(), o;
    for (char ch : s)
        o += (isalnum((unsigned char)ch) || ch == '_')
                 ? ch
                 : (ch == '<' ? '.' : (ch == '>' ? '_' : '_'));
    return o;
}

} // namespace saqut::hir::lowering

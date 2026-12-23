#include "heavyir/LowerDescriptors.h"
#include "runtime/rt.h"
#include <vector>

namespace saqut::hir::lowering {

namespace {

static uint32_t typeCode(const Type *t) {
    switch (t->kind) {
    case TypeKind::Bool:
        return rt::CODE_BOOL;
    case TypeKind::Int: {
        unsigned k = t->bits == 8 ? 0 : t->bits == 16 ? 1 : t->bits == 32 ? 2 : 3;
        return (t->isSigned ? rt::CODE_I8 : rt::CODE_U8) + k;
    }
    case TypeKind::Float:
        return t->bits == 32 ? rt::CODE_F32 : rt::CODE_F64;
    case TypeKind::Dec:
        return rt::CODE_DEC;
    case TypeKind::Obj:
    case TypeKind::String:
    case TypeKind::Array:
    case TypeKind::AnyObj:
        return rt::CODE_REF;
    case TypeKind::Opt:
        return rt::CODE_OPT;
    case TypeKind::Struct:
        return rt::CODE_STRUCT;
    case TypeKind::Fn:
        return rt::CODE_FN;
    default:
        return rt::CODE_VOID;
    }
}
static uint32_t fieldFlags(const Type *t) {
    if (t->isRef())
        return rt::FIELD_OWNED_REF;
    if (t->isOpt())
        return rt::FIELD_OWNED_REF | rt::FIELD_NULLABLE;
    if (t->isStruct() && t->hasRefs())
        return rt::FIELD_HAS_REFS;
    return 0;
}

} // namespace

// target descriptor of REF/OPT/STRUCT fields; null for the others
L::Value *DescriptorEmitter::targetDesc(const Type *t) {
    if (t->isAnyObj() || (t->isOpt() && t->elem->isAnyObj()))
        return out_.constNull(); // only the object knows
    if (t->isRef() || t->isStruct())
        return desc(t);
    if (t->isOpt())
        return desc(t->elem);
    return out_.constNull();
}

L::Global *DescriptorEmitter::desc(const Type *t) {
    if (t->isString())
        return runtime_.rtDescString_;
    auto it = descs_.find(t);
    if (it != descs_.end())
        return it->second;
    std::string m = mangle(t);
    auto *g = out_.addGlobal("desc." + m, layout_.descTy(), true);
    g->linkage = L::Linkage::Export; // a visible symbol: the debugger / .saqut_debug / tests
                                     // find it by name
    descs_[t] = g;
    auto *name = out_.addString("desc." + m + ".name", t->str(), true);

    uint32_t kind = t->isObj() ? rt::KIND_OBJ : t->isArray() ? rt::KIND_ARRAY : rt::KIND_STRUCT;
    const Contents contents = t->isArray() ? arrayContents(t) : fieldContents(t, m);
    L::Value *dropFn =
        kind == rt::KIND_STRUCT ? (L::Value *)out_.constNull() : drops_.dropFnOrNull(t);
    L::Value *tables = out_.constNull();
    uint32_t tableCount = t->isObj() ? (uint32_t)t->def->tables.size() : 0;
    if (tableCount)
        tables = functionTables(*t->def, m);
    g->elems = {literals_.i32k(rt::TYPEDESC_VERSION),
                literals_.i32k(kind),
                name,
                contents.size,
                dropFn,
                contents.elem,
                literals_.i32k(contents.elemCode),
                literals_.i32k(contents.fieldCount),
                contents.fields,
                contents.elemSize,
                literals_.i32k(tableCount),
                literals_.i32k((cycles_.mayCycle(t) ? rt::TYPEDESC_MAY_CYCLE : 0) |
                               (t->isObj() && t->def->atomicRc ? rt::TYPEDESC_HANDLE : 0)),
                tables};
    return g;
}

DescriptorEmitter::Contents DescriptorEmitter::arrayContents(const Type *t) {
    Contents contents;
    contents.size = out_.sizeOf(layout_.arrHdr());
    contents.elem = targetDesc(t->elem);
    contents.elemCode = typeCode(t->elem);
    contents.elemSize = out_.sizeOf(layout_.ty(t->elem));
    contents.fields = out_.constNull();
    return contents;
}

// obj: fields come after the header ({rc, desc}); struct: directly
DescriptorEmitter::Contents DescriptorEmitter::fieldContents(const Type *t, const std::string &m) {
    Contents contents;
    contents.elem = out_.constNull();
    contents.fields = out_.constNull();
    contents.elemSize = literals_.i64k(0);
    L::Type *lay = t->isObj() ? layout_.objLayout(t->def) : layout_.ty(t);
    contents.size = out_.sizeOf(lay);
    contents.fieldCount = (uint32_t)t->def->fields.size();
    if (contents.fieldCount)
        contents.fields = fieldTable(*t->def, lay, t->isObj() ? 2 : 0, m);
    return contents;
}

// FieldDesc array = { ptr name, i64 offset, ptr type, i32 code, i32 flags } x N
// (as a plain struct: the same layout in memory as FieldDesc[N])
L::Global *DescriptorEmitter::fieldTable(const TypeDef &d, L::Type *lay, unsigned base,
                                         const std::string &m) {
    std::vector<L::Type *> ft;
    std::vector<L::Value *> fe;
    for (unsigned i = 0; i < (uint32_t)d.fields.size(); ++i) {
        auto &f = d.fields[i];
        ft.insert(ft.end(), {lt_.ptr(), lt_.i64(), lt_.ptr(), lt_.i32(), lt_.i32()});
        fe.push_back(out_.addString("desc." + m + ".f" + std::to_string(i), f.name, true));
        fe.push_back(out_.offsetOf(lay, base + i));
        fe.push_back(targetDesc(f.type));
        fe.push_back(literals_.i32k(typeCode(f.type)));
        fe.push_back(literals_.i32k(fieldFlags(f.type)));
    }
    auto *fg = out_.addGlobal("desc." + m + ".fields", lt_.structTy(ft), true);
    fg->elems = std::move(fe);
    return fg;
}

// TableDesc[N] = { ptr shape, ptr functions } x N; functions = ptr[slots] (rt.h)
L::Global *DescriptorEmitter::functionTables(const TypeDef &d, const std::string &m) {
    std::vector<L::Type *> tt;
    std::vector<L::Value *> te;
    for (size_t i = 0; i < d.tables.size(); ++i) {
        auto &impl = d.tables[i];
        std::vector<L::Type *> ft;
        std::vector<L::Value *> fe;
        for (auto *f : impl.functions) {
            ft.push_back(lt_.ptr());
            fe.push_back(out_.funcAddr(funcs_.at(f)));
        }
        auto *fg = out_.addGlobal("desc." + m + ".t" + std::to_string(i), lt_.structTy(ft), true);
        fg->elems = std::move(fe);
        tt.insert(tt.end(), {lt_.ptr(), lt_.ptr()});
        te.push_back(tableShape(impl.table));
        te.push_back(fg);
    }
    auto *g = out_.addGlobal("desc." + m + ".tables", lt_.structTy(tt), true);
    g->elems = std::move(te);
    return g;
}
// The identity of a table shape: a read-only global holding its name; only its address matters
L::Global *DescriptorEmitter::tableShape(const FnTable *t) {
    auto &g = shapes_[t];
    if (!g)
        g = out_.addString("fntable." + t->name, t->name, true);
    return g;
}

} // namespace saqut::hir::lowering

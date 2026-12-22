#include "heavyir/HIR.h"


namespace saqut::hir {

// ---------------------------------------------------------------- Type

const char *typeKindName(TypeKind k) {
    static const char *n[] = {"void",  "bool", "int", "float",    "struct", "obj",   "string",
                              "array", "opt",  "fn",  "stackref", "bound",  "anyobj"};
    static_assert(sizeof(n) / sizeof(n[0]) == TYPE_KIND_COUNT);
    return n[(unsigned)k];
}

bool Type::hasRefs() const {
    switch (kind) {
    case TypeKind::Obj:
    case TypeKind::String:
    case TypeKind::Array:
    case TypeKind::Opt:
    case TypeKind::AnyObj:
        return true;
    case TypeKind::Struct:
        for (auto &f : def->fields)
            if (f.type->hasRefs())
                return true;
        return false;
    default:
        return false;
    }
}

bool Type::isStackBound() const {
    if (kind == TypeKind::StackRef || kind == TypeKind::Bound)
        return true;
    if (kind != TypeKind::Struct)
        return false;
    for (auto &f : def->fields)
        if (f.type->isStackBound())
            return true;
    return false;
}

bool Type::zeroable() const {
    switch (kind) {
    case TypeKind::Obj:
    case TypeKind::String:
    case TypeKind::Array:
    case TypeKind::Fn:
    case TypeKind::Void:
    case TypeKind::StackRef:
    case TypeKind::Bound:
    case TypeKind::AnyObj:
        return false;
    case TypeKind::Struct:
        for (auto &f : def->fields)
            if (!f.type->zeroable())
                return false;
        return true;
    default:
        return true; // numbers, bool, opt (null)
    }
}

std::string Type::str() const {
    switch (kind) {
    case TypeKind::Void:
        return "void";
    case TypeKind::Bool:
        return "bool";
    case TypeKind::Int:
        return (isSigned ? "i" : "u") + std::to_string(bits);
    case TypeKind::Float:
        return "f" + std::to_string(bits);
    case TypeKind::Struct:
    case TypeKind::Obj:
        return def->name;
    case TypeKind::String:
        return "string";
    case TypeKind::Array:
        return "array<" + elem->str() + ">";
    case TypeKind::Opt:
        return "opt<" + elem->str() + ">";
    case TypeKind::StackRef:
        return "stackref<" + elem->str() + ">";
    case TypeKind::AnyObj:
        return "anyobj<" + table->name + ">";
    case TypeKind::Fn:
    case TypeKind::Bound: {
        std::string s = kind == TypeKind::Fn ? "fn(" : "bound(";
        for (size_t i = 0; i < params.size(); ++i)
            s += (i ? ", " : "") + params[i]->str();
        return s + ") -> " + elem->str();
    }
    }
    return "?";
}

TypeContext::TypeContext() {
    void_ = make(TypeKind::Void);
    bool_ = make(TypeKind::Bool);
    f32_ = make(TypeKind::Float);
    f32_->bits = 32;
    f64_ = make(TypeKind::Float);
    f64_->bits = 64;
    string_ = make(TypeKind::String);
}

Type *TypeContext::make(TypeKind k) {
    owned_.push_back(std::make_unique<Type>(k));
    return owned_.back().get();
}

Type *TypeContext::intTy(unsigned bits, bool isSigned) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::Int && t->bits == bits && t->isSigned == isSigned)
            return t.get();
    auto *t = make(TypeKind::Int);
    t->bits = bits;
    t->isSigned = isSigned;
    return t;
}

Type *TypeContext::arrayTy(Type *elem) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::Array && t->elem == elem)
            return t.get();
    auto *t = make(TypeKind::Array);
    t->elem = elem;
    return t;
}

Type *TypeContext::optTy(Type *inner) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::Opt && t->elem == inner)
            return t.get();
    auto *t = make(TypeKind::Opt);
    t->elem = inner;
    return t;
}

Type *TypeContext::fnTy(Type *ret, std::vector<Type *> params) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::Fn && t->elem == ret && t->params == params)
            return t.get();
    auto *t = make(TypeKind::Fn);
    t->elem = ret;
    t->params = std::move(params);
    return t;
}

Type *TypeContext::stackRefTy(Type *target) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::StackRef && t->elem == target)
            return t.get();
    auto *t = make(TypeKind::StackRef);
    t->elem = target;
    return t;
}

Type *TypeContext::boundTy(Type *ret, std::vector<Type *> params) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::Bound && t->elem == ret && t->params == params)
            return t.get();
    auto *t = make(TypeKind::Bound);
    t->elem = ret;
    t->params = std::move(params);
    return t;
}

Type *TypeContext::anyObjTy(FnTable *table) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::AnyObj && t->table == table)
            return t.get();
    auto *t = make(TypeKind::AnyObj);
    t->table = table;
    return t;
}

FnTable *TypeContext::addTable(std::string name) {
    tables_.push_back(std::make_unique<FnTable>());
    tables_.back()->name = std::move(name);
    return tables_.back().get();
}

FnTable *TypeContext::getTable(const std::string &name) const {
    for (auto &t : tables_)
        if (t->name == name)
            return t.get();
    return nullptr;
}

TypeDef *TypeContext::addDef(std::string name, bool isObj) {
    defs_.push_back(std::make_unique<TypeDef>());
    auto *d = defs_.back().get();
    d->name = std::move(name);
    d->isObj = isObj;
    d->type = make(isObj ? TypeKind::Obj : TypeKind::Struct);
    d->type->def = d;
    return d;
}

TypeDef *TypeContext::weakBoxDef(const TypeDef *target) {
    std::string name = "weak." + target->name;
    if (TypeDef *existing = getDef(name))
        return existing;
    return addDef(name, true);
}

TypeDef *TypeContext::getDef(const std::string &name) const {
    for (auto &d : defs_)
        if (d->name == name)
            return d.get();
    return nullptr;
}

// ---------------------------------------------------------------- Function / Module

Function::Function(Module *m, std::string n, Type *ret, const std::vector<Type *> &ps)
    : name(std::move(n)), retType(ret), parent(m) {
    for (unsigned i = 0; i < ps.size(); ++i)
        params.push_back(std::make_unique<Param>(ps[i], this, i));
}

Var *Function::addVar(Type *t, std::string n, Value *init) {
    vars.push_back(std::make_unique<Var>(t, this, std::move(n)));
    vars.back()->init = init;
    return vars.back().get();
}

Var *Function::getVar(const std::string &n) const {
    for (auto &v : vars)
        if (v->name == n)
            return v.get();
    return nullptr;
}

Block *Function::addBlock(std::string n) {
    blocks.push_back(std::make_unique<Block>(std::move(n), this));
    return blocks.back().get();
}

Type *Function::fnType() {
    std::vector<Type *> ps;
    for (auto &p : params)
        ps.push_back(p->type);
    return parent->types.fnTy(retType, ps);
}

unsigned Module::addFile(const std::string &path) {
    for (size_t i = 0; i < files.size(); ++i)
        if (files[i] == path)
            return (unsigned)i + 1;
    files.push_back(path);
    return (unsigned)files.size();
}

Function *Module::addFunction(std::string n, Type *ret, const std::vector<Type *> &ps) {
    funcs_.push_back(std::make_unique<Function>(this, std::move(n), ret, ps));
    return funcs_.back().get();
}

Function *Module::getFunction(const std::string &n) const {
    for (auto &f : funcs_)
        if (f->name == n)
            return f.get();
    return nullptr;
}

template <typename T, typename... A>
static T *keep(std::vector<std::unique_ptr<Value>> &v, A &&...a) {
    v.push_back(std::make_unique<T>(std::forward<A>(a)...));
    return static_cast<T *>(v.back().get());
}
ConstInt *Module::constInt(Type *t, u128 v) {
    if (t->bits < 128)
        v &= (((u128)1) << t->bits) - 1;
    return keep<ConstInt>(consts_, t, v);
}
ConstFloat *Module::constFloat(Type *t, double v) { return keep<ConstFloat>(consts_, t, v); }
ConstBool *Module::constBool(bool v) { return keep<ConstBool>(consts_, types.boolTy(), v); }
ConstNull *Module::constNull(Type *t) { return keep<ConstNull>(consts_, t); }
ConstZero *Module::constZero(Type *t) { return keep<ConstZero>(consts_, t); }
ConstStr *Module::constStr(const std::string &s) {
    return keep<ConstStr>(consts_, types.stringTy(), s);
}

GlobalVariable *Module::addGlobal(std::string n, Type *type) {
    if (getGlobal(n))
        return nullptr;
    auto variable = std::make_unique<GlobalVariable>();
    variable->name = std::move(n);
    variable->type = type;
    globals_.push_back(std::move(variable));
    return globals_.back().get();
}

GlobalVariable *Module::getGlobal(const std::string &n) const {
    for (auto &variable : globals_)
        if (variable->name == n)
            return variable.get();
    return nullptr;
}

const char *runtimeSignature(const std::string &symbol) {
    static const struct {
        const char *name, *signature;
    } kRuntimeSymbols[] = {
        {"rt_cc_collect", "i64 ()"},
        {"rt_cc_set_mode", "void (i64)"},
        {"rt_cc_stat", "i64 (i64)"},
        // green threads (K-103, K-106, K-107; src/runtime/scheduler.cpp)
        {"rt_spawn", "i64 (fn() -> void)"},
        // language threads (K-120, K-121; src/runtime/thread.cpp)
        {"rt_spawn_with", "i64 (fn(i64) -> void, i64, string)"},
        {"rt_callback_with", "i64 (fn(i64) -> void, i64)"},
        {"rt_wait_threads", "void ()"},
        {"rt_transfer_check", "void (i64, string, i32, i32)"},
        {"rt_share_freeze", "void (i64, string, i32, i32)"},
        {"rt_deep_copy", "i64 (i64)"},
        {"rt_deep_copy_crossing", "i64 (i64)"},
        // handles (docs/ADR.md ADR-9/6; src/runtime/channel.cpp, mutex.cpp) and value slots
        {"rt_channel_new", "i64 (i64, i64)"},
        {"rt_channel_send", "bool (i64, i64)"},
        {"rt_channel_receive", "bool (i64)"},
        {"rt_channel_received", "i64 ()"},
        {"rt_channel_close", "void (i64)"},
        {"rt_channel_length", "i64 (i64)"},
        {"rt_channel_capacity", "i64 (i64)"},
        {"rt_mutex_new", "i64 (i64)"},
        {"rt_mutex_lock", "bool (i64, i64)"},
        {"rt_mutex_get", "i64 (i64)"},
        {"rt_mutex_unlock", "void (i64, i64)"},
        {"rt_mutex_enter", "i64 (i64, i64)"},
        {"rt_mutex_leave", "i64 (i64)"},
        {"rt_atomic_new", "i64 (i64)"},
        {"rt_held_enter", "i64 ()"},
        {"rt_held_set", "void (i64, i64, i64)"},
        {"rt_held_leave", "void (i64)"},
        // lowered to LLVM atomics (Lower.cpp); 32 / 64: the width of T
        {"rt_atomic_load32", "i64 (i64)"},
        {"rt_atomic_load64", "i64 (i64)"},
        {"rt_atomic_store32", "void (i64, i64)"},
        {"rt_atomic_store64", "void (i64, i64)"},
        {"rt_atomic_cas32", "bool (i64, i64, i64)"},
        {"rt_atomic_cas64", "bool (i64, i64, i64)"},
        {"rt_atomic_add_i32", "void (i64, i64)"},
        {"rt_atomic_add_u32", "void (i64, i64)"},
        {"rt_atomic_add_i64", "void (i64, i64)"},
        {"rt_atomic_sub_i32", "void (i64, i64)"},
        {"rt_atomic_sub_u32", "void (i64, i64)"},
        {"rt_atomic_sub_i64", "void (i64, i64)"},
        {"rt_bits_of_f64", "i64 (f64)"},
        {"rt_f64_of_bits", "f64 (i64)"},
        {"rt_string_immortalize", "void (i64)"},
        {"rt_cpu_count", "i64 ()"},
        {"rt_set_max_running", "void (i64)"},
        {"rt_max_running", "i64 ()"},
        {"rt_set_preemption", "void (i64)"},
        {"rt_yield", "void ()"},
        {"rt_park", "void ()"},
        {"rt_unpark", "void (i64)"},
        {"rt_join", "void (i64)"},
        {"rt_sleep", "void (i64)"},
        {"rt_thread_self", "i64 ()"},
        {"rt_thread_alive", "bool (i64)"},
        {"rt_thread_count", "i64 ()"},
        {"rt_test_block", "void (i64)"},
    };
    for (const auto &entry : kRuntimeSymbols)
        if (symbol == entry.name)
            return entry.signature;
    return nullptr;
}

const char *opName(Op op) {
    static const char *names[] = {
        "add",          "sub",
        "mul",          "div",
        "rem",          "neg",
        "add_wrap",     "sub_wrap",
        "mul_wrap",     "and",
        "or",           "xor",
        "not",          "shl",
        "shr",          "eq",
        "ne",           "lt",
        "le",           "gt",
        "ge",           "conv",
        "conv_wrap",    "copy",
        "select",       "struct_new",
        "obj_new",      "field_get",
        "field_set",    "global_load",
        "global_store", "string_const",
        "string_len",   "string_concat",
        "string_eq",    "string_get",
        "string_get_unchecked", "string_new", "string_set_unchecked", "bytes_copy",
        "bytes_find", "string_letters", "string_set_letters", "string_new_uninit", "array_new",    "array_new_zero", "array_new_uninit",
        "array_len",    "array_get",
        "array_set",    "array_push",   "array_push_reserved", "array_fill", "array_set_len", "array_reserve", "array_pop",
        "array_get_unchecked", "array_set_unchecked",
        "opt_none",     "opt_some",
        "opt_is",       "opt_unwrap",
        "retain",       "release",
        "init",         "fn_ref",
        "call",         "call_indirect",
        "var_ref",      "ref_load",
        "ref_store",    "bind",
        "call_bound",   "obj_view",
        "anyobj_from",  "call_table",
        "weak_new",     "weak_get",
        "ref_bits",     "bits_ref",
        "call_runtime",     "safepoint",
        "ret",          "br",
        "condbr",       "unreachable",
    };
    static_assert(sizeof(names) / sizeof(names[0]) == (size_t)Op::Unreachable + 1);
    return names[(unsigned)op];
}

void stripDebug(Module &m) {
    for (auto &d : m.types.defs()) {
        d->dbgName.clear();
        d->dbgKind.clear();
        for (auto &f : d->fields)
            f.dbgName.clear();
    }
    for (auto &f : m.functions()) {
        f->dbgName.clear();
        f->dbgKind.clear();
        f->dbgOwner = nullptr;
        f->dbgSelf = -1;
        for (auto &v : f->vars) {
            v->dbgName.clear();
            v->dbgArtificial = false;
        }
    }
}

} // namespace saqut::hir

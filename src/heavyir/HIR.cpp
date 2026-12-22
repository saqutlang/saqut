#include "heavyir/HIR.h"

#include "compiler/CompilerMutation.h"

#include <algorithm>
#include <functional>
#include <unordered_map>
#include <unordered_set>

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

// ---------------------------------------------------------------- Verifier

namespace {

class Verifier {
  public:
    explicit Verifier(const Module &m) : m_(m), tc_(const_cast<TypeContext &>(m.types)) {}

    std::vector<std::string> run() {
        typeDefs();
        globalDeclarations();
        for (auto &f : m_.functions()) {
            if (!f->isExtern) {
                fn(*f);
                continue;
            }
            // C code could keep the address past the call
            for (auto &p : f->params)
                if (p->owned)
                    errs_.push_back("@" + f->name + ": parameter " + std::to_string(p->index + 1) +
                                    " is owned but an extern function has no body to release it");
            for (auto &p : f->params)
                if (p->type->isStackBound())
                    errs_.push_back("@" + f->name + ": an extern function cannot take " +
                                    p->type->str() + "; " + stackBoundRule);
        }
        return std::move(errs_);
    }

  private:
    const Module &m_;
    TypeContext &tc_;
    std::vector<std::string> errs_;
    const Function *f_ = nullptr;

    static std::string pos(unsigned l, unsigned c) {
        return std::to_string(l) + ":" + std::to_string(c) + ": ";
    }
    void at(const Instruction *I, const Block *bb, const std::string &msg) {
        if (I && I->textLine)
            errs_.push_back(pos(I->textLine, I->textCol) + msg);
        else if (!I && bb && bb->textLine)
            errs_.push_back(pos(bb->textLine, bb->textCol) + msg);
        else
            errs_.push_back("@" + (f_ ? f_->name : std::string("?")) + (bb ? "/" + bb->name : "") +
                            ": " + msg);
    }

    // stackref/bound values point into a frame: they may never outlive it (docs/heavyir-lowering.md
    // "Stack references")
    static constexpr const char *stackBoundRule =
        "a stack-bound value (stackref, bound, or a struct holding one) lives only in "
        "%temporaries, parameters, arguments and struct values";

    // is the type well formed (opt only around a reference, void only as a return type...)
    bool typeOk(const Type *t, std::string &why) {
        switch (t->kind) {
        case TypeKind::Void:
            why = "void cannot be used here";
            return false;
        case TypeKind::Opt:
            if (!t->elem->isRef()) {
                why = "opt<" + t->elem->str() + ">: opt wraps only obj, string or array";
                return false;
            }
            return true;
        case TypeKind::Array:
            if (t->elem->isStackBound()) {
                why = t->str() + ": " + stackBoundRule;
                return false;
            }
            return typeOk(t->elem, why);
        case TypeKind::Fn:
        case TypeKind::Bound:
            for (auto *p : t->params)
                if (!typeOk(p, why))
                    return false;
            if (t->elem->isStackBound()) {
                why = t->str() + ": the return type cannot be stack-bound; " + stackBoundRule;
                return false;
            }
            return t->elem->isVoid() || typeOk(t->elem, why);
        case TypeKind::StackRef:
            return typeOk(t->elem, why);
        default:
            return true;
        }
    }

    void globalDeclarations() {
        for (auto &variable : m_.globals()) {
            std::string why;
            std::string where = variable->textLine ? pos(variable->textLine, variable->textCol)
                                                   : "@" + variable->name + ": ";
            if (!typeOk(variable->type, why))
                errs_.push_back(where + "global @" + variable->name + ": " + why);
            else if (variable->type->isStackBound())
                errs_.push_back(where + "global @" + variable->name + ": " + stackBoundRule);
        }
    }

    void typeDefs() {
        for (auto &d : tc_.defs()) {
            auto where = [&](const std::string &m) {
                errs_.push_back(d->textLine ? pos(d->textLine, d->textCol) + m
                                            : d->name + ": " + m);
            };
            std::unordered_set<std::string> seen;
            for (auto &f : d->fields) {
                if (!seen.insert(f.name).second)
                    where(d->name + "." + f.name + " defined twice");
                std::string why;
                if (!typeOk(f.type, why))
                    where(d->name + "." + f.name + ": " + why);
                else if (d->isObj && f.type->isStackBound())
                    where(d->name + "." + f.name + ": an obj field cannot be stack-bound; " +
                          stackBoundRule);
            }
            // a value-type struct cannot contain itself (directly or through inner structs)
            if (!d->isObj) {
                std::unordered_set<const TypeDef *> path;
                std::function<bool(const TypeDef *)> cyc = [&](const TypeDef *x) {
                    if (!path.insert(x).second)
                        return x == d.get();
                    for (auto &f : x->fields)
                        if (f.type->isStruct() && cyc(f.type->def))
                            return true;
                    path.erase(x);
                    return false;
                };
                if (cyc(d.get()))
                    where("struct " + d->name +
                          " contains itself by value (infinite size); use obj or array");
            }
            layoutPrefix(*d, where);
            tableImpls(*d, where);
        }
        for (auto &t : tc_.tables()) {
            auto where = [&](const std::string &m) {
                errs_.push_back(t->textLine ? pos(t->textLine, t->textCol) + m
                                            : t->name + ": " + m);
            };
            std::unordered_set<std::string> seen;
            for (auto &slot : t->slots) {
                if (!seen.insert(slot.name).second)
                    where(t->name + "." + slot.name + " defined twice");
                std::string why;
                if (!slot.type->isFn())
                    where(t->name + "." + slot.name + ": a slot must have a function type");
                else if (!typeOk(slot.type, why))
                    where(t->name + "." + slot.name + ": " + why);
            }
        }
    }

    // obj D : P  -> D's first fields are exactly P's fields, P's tables come first in D (same
    // order)
    template <typename W> void layoutPrefix(const TypeDef &d, W &where) {
        if (!d.prefix)
            return;
        if (!d.isObj || !d.prefix->isObj) {
            where(d.name + ": only an obj can have a layout prefix, and only an obj can be one");
            return;
        }
        size_t steps = 0;
        for (const TypeDef *x = d.prefix; x; x = x->prefix)
            if (x == &d || ++steps > tc_.defs().size()) {
                where(d.name + ": its layout prefix chain loops");
                return;
            }
        const TypeDef &p = *d.prefix;
        if (p.fields.size() > d.fields.size()) {
            where(d.name + " has fewer fields than its prefix " + p.name);
            return;
        }
        for (size_t i = 0; i < p.fields.size(); ++i)
            if (p.fields[i].name != d.fields[i].name || p.fields[i].type != d.fields[i].type)
                where(d.name + ": field " + std::to_string(i) + " must be " + p.fields[i].name +
                      ": " + p.fields[i].type->str() + " (the layout of prefix " + p.name + ")");
        if (p.tables.size() > d.tables.size()) {
            where(d.name + " must carry every function table of its prefix " + p.name + " first");
            return;
        }
        for (size_t i = 0; i < p.tables.size(); ++i)
            if (p.tables[i].table != d.tables[i].table)
                where(d.name + ": function table " + std::to_string(i) + " must be " +
                      p.tables[i].table->name + " (the order of prefix " + p.name + ")");
    }

    // every slot is implemented by a function taking the receiver first (this type or a prefix of
    // it)
    template <typename W> void tableImpls(const TypeDef &d, W &where) {
        if (!d.tables.empty() && !d.isObj) {
            where(d.name + ": only an obj can carry function tables");
            return;
        }
        std::unordered_set<const FnTable *> seen;
        for (auto &impl : d.tables) {
            const FnTable &t = *impl.table;
            if (!seen.insert(&t).second)
                where(d.name + " carries function table " + t.name + " twice");
            if (impl.functions.size() != t.slots.size()) {
                where(d.name + ": function table " + t.name + " has " +
                      std::to_string(t.slots.size()) + " slot(s), " +
                      std::to_string(impl.functions.size()) + " function(s) given");
                continue;
            }
            for (size_t k = 0; k < t.slots.size(); ++k) {
                const Function &f = *impl.functions[k];
                const Type *slot = t.slots[k].type;
                std::string at =
                    d.name + ": " + t.name + "." + t.slots[k].name + " = @" + f.name + ": ";
                if (f.params.size() != slot->params.size() + 1) {
                    where(at + "it must take the receiver and " +
                          std::to_string(slot->params.size()) + " argument(s)");
                    continue;
                }
                const Type *self = f.params[0]->type;
                if (!self->isObj() || !d.hasPrefix(self->def))
                    where(at + "the receiver is " + self->str() + ", expected " + d.name +
                          " or one of its prefixes");
                for (size_t i = 0; i < slot->params.size(); ++i)
                    if (f.params[i + 1]->type != slot->params[i])
                        where(at + "parameter " + std::to_string(i + 2) + " is " +
                              f.params[i + 1]->type->str() + ", the slot wants " +
                              slot->params[i]->str());
                if (f.retType != slot->elem)
                    where(at + "it returns " + f.retType->str() + ", the slot returns " +
                          slot->elem->str());
                for (auto &p : f.params)
                    if (p->owned)
                        where(at + "parameter " + std::to_string(p->index + 1) +
                              " is owned; a table call borrows its arguments");
            }
        }
    }

    // type rules of constants
    bool constOk(const Value *v, std::string &why) {
        switch (v->vkind) {
        case ValueKind::ConstNull:
            if (!v->type->isOpt()) {
                why = "null can only be opt<T>, " + v->type->str() + " is never null";
                return false;
            }
            return true;
        case ValueKind::ConstZero:
            if (!v->type->zeroable()) {
                why = "zeroinit is invalid for " + v->type->str() +
                      " (it contains a non-null reference)";
                return false;
            }
            return true;
        case ValueKind::ConstStr:
            if (!v->type->isString()) {
                why = "a string literal cannot be " + v->type->str();
                return false;
            }
            return true;
        case ValueKind::ConstBool:
            if (!v->type->isBool()) {
                why = "true/false can only be bool";
                return false;
            }
            return true;
        case ValueKind::ConstInt:
            if (!v->type->isInt()) {
                why = "an integer constant cannot be " + v->type->str();
                return false;
            }
            return true;
        case ValueKind::ConstFloat:
            if (!v->type->isFloat()) {
                why = "a float constant cannot be " + v->type->str();
                return false;
            }
            return true;
        default:
            return true;
        }
    }

    // debug tags must point at existing types/fields/functions/parameters
    void debugTags(const Function &f) {
        auto E = [&](const std::string &m) { errs_.push_back("@" + f.name + ": debug: " + m); };
        if (f.dbgOwner && !tc_.getDef(f.dbgOwner->name))
            E("the owner type is not defined");
        if (f.dbgSelf >= 0) {
            if (f.dbgSelf >= (int)f.params.size())
                E("self parameter " + std::to_string(f.dbgSelf) +
                  " does not exist (the function has " + std::to_string(f.params.size()) +
                  " parameter(s))");
            else if (!f.dbgOwner)
                E("self is given but there is no owner type (owner)");
            else if (f.params[f.dbgSelf]->type != f.dbgOwner->type)
                E("the self parameter has type " + f.params[f.dbgSelf]->type->str() +
                  ", the owner type is " + f.dbgOwner->name);
        }
    }

    void fn(const Function &f) {
        f_ = &f;
        debugTags(f);
        for (auto &p : f.params) {
            std::string why;
            if (!typeOk(p->type, why))
                at(nullptr, nullptr, "%" + p->name + ": " + why);
            if (p->owned && !p->type->hasRefs())
                at(nullptr, nullptr,
                   "@" + f.name + ": parameter " + std::to_string(p->index + 1) +
                       " is owned but " + p->type->str() + " contains no references");
        }
        if (f.retType->isStackBound())
            at(nullptr, nullptr,
               "@" + f.name + " returns " + f.retType->str() + "; " + stackBoundRule);
        for (auto &v : f.vars) {
            auto E = [&](const std::string &m) {
                errs_.push_back(v->textLine ? pos(v->textLine, v->textCol) + m
                                            : "@" + f.name + ": $" + v->name + ": " + m);
            };
            std::string why;
            if (!typeOk(v->type, why))
                E("$" + v->name + ": " + why);
            else if (v->type->isStackBound())
                E("$" + v->name + ": a $variable cannot be " + v->type->str() + "; " +
                  stackBoundRule);
            if (v->initInst) {
                auto *I = v->initInst;
                // struct_new: it moves the fields, so the result is owned
                bool owned = I->op == Op::ObjNew || I->op == Op::ArrayNew ||
                             I->op == Op::ArrayNewZero || I->op == Op::StringConcat ||
                             I->op == Op::StringNew ||
                             I->op == Op::Call || I->op == Op::StructNew;
                if (!owned)
                    at(I, nullptr,
                       std::string("$") + v->name +
                           ": the initial instruction must return an owned (+1) result (obj_new, "
                           "array_new, array_new_zero, struct_new, string_new, string_concat, call); '" +
                           opName(I->op) + "' is not allowed");
                else if (I->type != v->type)
                    at(I, nullptr,
                       "$" + v->name + " has type " + v->type->str() +
                           ", the initial instruction's result has type " + I->type->str());
                // operands: only constants, %param and an EARLIER declared $variable
                for (auto *op : I->ops)
                    if (op && op->vkind == ValueKind::Var) {
                        bool earlier = false;
                        for (auto &w : f.vars) {
                            if (w.get() == v.get())
                                break;
                            if (w.get() == op)
                                earlier = true;
                        }
                        if (!earlier)
                            at(I, nullptr,
                               "$" + v->name + " initializer uses $" + op->name +
                                   ", which is not declared yet");
                        else if (static_cast<const Var *>(op)->uninit)
                            at(I, nullptr,
                               "$" + v->name + " initializer cannot read uninit $" + op->name +
                                   " (not initialized)");
                    }
                inst(nullptr, *I, 0, {});
                continue;
            }
            if (v->uninit) {
                // uninit: only types that cannot be given an initial value (a non-null reference, a
                // struct containing references)
                if (!(v->type->isRef() || (v->type->isStruct() && !v->type->zeroable())))
                    E("$" + v->name + ": " + v->type->str() +
                      ": uninit cannot be used for this type; only obj/string/array and structs "
                      "with reference fields can be uninit, "
                      "give other types a normal initial value");
                continue;
            }
            if (!v->init) {
                E("$" + v->name + " requires an initial value");
                continue;
            }
            if (v->init->vkind == ValueKind::Inst || v->init->vkind == ValueKind::Var)
                E("$" + v->name +
                  " initial value must be a constant, a %param or a string literal");
            else if (!constOk(v->init, why))
                E("$" + v->name + ": " + why);
            else if (v->init->type != v->type)
                E("$" + v->name + " has type " + v->type->str() + ", initial value has type " +
                  v->init->type->str());
        }
        std::unordered_map<const Instruction *, size_t> idx;
        for (auto &bb : f.blocks)
            for (size_t i = 0; i < bb->insts.size(); ++i)
                idx[bb->insts[i].get()] = i;
        for (auto &bb : f.blocks) {
            bool anyTerm = false;
            for (auto &I : bb->insts)
                anyTerm |= I->isTerminator();
            if (!anyTerm)
                at(nullptr, bb.get(),
                   "block '" + bb->name + "' does not end with a terminator (ret/br/unreachable)");
            for (size_t i = 0; i < bb->insts.size(); ++i) {
                auto &I = *bb->insts[i];
                if (I.isTerminator() && i + 1 < bb->insts.size())
                    at(bb->insts[i + 1].get(), bb.get(),
                       "unreachable instruction: block '" + bb->name +
                           "' already ended with a terminator");
                inst(bb.get(), I, i, idx);
            }
        }
        definiteAssign(f);
        uninitializedFill(f);
    }

    // ---- UNINITIALIZED ALLOCATION (docs/heavyir-ownership.md "array_new_uninit"): the result of
    // array_new_uninit / string_new_uninit lives in its block only (the general %temporary rule), and its FIRST use is the full
    // copy `bytes_copy %result, <source>, <offset>, <the allocation's own length value>`. So no
    // instruction can read, release, store or return the garbage bytes before they are written.
    static bool isZeroConstant(const Value *value) {
        return value->vkind == ValueKind::ConstInt && static_cast<const ConstInt *>(value)->value == 0;
    }

    void uninitializedFill(const Function &f) {
        for (auto &bb : f.blocks)
            for (size_t i = 0; i < bb->insts.size(); ++i) {
                const Instruction &made = *bb->insts[i];
                if (made.op != Op::ArrayNewUninit && made.op != Op::StringNewUninit)
                    continue;
                bool filled = false;
                for (auto &other : f.blocks)
                    for (size_t j = 0; j < other->insts.size(); ++j) {
                        const Instruction &use = *other->insts[j];
                        if (std::find(use.ops.begin(), use.ops.end(), &made) == use.ops.end())
                            continue;
                        if (other.get() != bb.get())
                            continue; // a %temporary never leaves its block (checked elsewhere)
                        if (j > i && !filled && compiler::compilerMutation() != 127) { // mutation 127
                            filled = true;
                            bool fullCopy = use.op == Op::BytesCopy && use.ops.size() == 5 && use.ops[0] == &made &&
                                            (isZeroConstant(use.ops[1]) || compiler::compilerMutation() == 138) && use.ops[2] != &made &&
                                            use.ops[4] == made.ops[0];
                            if (!fullCopy)
                                at(&use, bb.get(),
                                   std::string(opName(made.op)) +
                                       " result is used before it is filled: its first use must "
                                       "be bytes_copy into it at destination offset 0 with the "
                                       "very same length value as the allocation");
                        }
                    }
            }
    }

    // ---- DEFINITE ASSIGNMENT: forward dataflow over the CFG for uninit $variables.
    // State: U = definitely uninitialized, I = definitely initialized, M = maybe. (0 = no path
    // reaches this point yet)
    enum : uint8_t { DA_NONE = 0, DA_U = 1, DA_I = 2, DA_M = 3 };
    static uint8_t daJoin(uint8_t a, uint8_t b) {
        if (a == DA_NONE)
            return b;
        if (b == DA_NONE)
            return a;
        return a == b ? a : (uint8_t)DA_M;
    }

    void definiteAssign(const Function &f) {
        std::vector<const Var *> uv;
        std::unordered_map<const Value *, size_t> ui;
        for (auto &v : f.vars)
            if (v->uninit) {
                ui[v.get()] = uv.size();
                uv.push_back(v.get());
            }
        if (uv.empty())
            return;
        const size_t nb = f.blocks.size(), nv = uv.size();
        std::unordered_map<const Block *, size_t> bi;
        for (size_t i = 0; i < nb; ++i)
            bi[f.blocks[i].get()] = i;
        std::vector<std::vector<size_t>> preds(nb);
        for (size_t i = 0; i < nb; ++i)
            if (auto *t = f.blocks[i]->terminator())
                for (auto *s : t->blocks)
                    if (bi.count(s))
                        preds[bi[s]].push_back(i);
        using St = std::vector<uint8_t>;
        std::vector<St> in(nb, St(nv, DA_NONE)), out(nb, St(nv, DA_NONE));
        auto varOps = [&](const Instruction &I, std::vector<size_t> &reads, int &initTarget,
                          int &assigned) {
            initTarget = -1;
            assigned = -1;
            size_t from = 0;
            if (I.op == Op::Init && !I.ops.empty()) {
                auto it = ui.find(I.ops[0]);
                if (it != ui.end())
                    initTarget = (int)it->second;
                from = 1;
            }
            for (size_t k = from; k < I.ops.size(); ++k) {
                auto it = ui.find(I.ops[k]);
                if (it != ui.end())
                    reads.push_back(it->second);
            }
            if (I.dest) {
                auto it = ui.find(I.dest);
                if (it != ui.end())
                    assigned = (int)it->second;
            }
        };
        // transfer: init -> I; (other operations do not change the state)
        auto transfer = [&](size_t b, St s) {
            for (auto &I : f.blocks[b]->insts) {
                std::vector<size_t> r;
                int it, as;
                varOps(I.operator*(), r, it, as);
                if (it >= 0)
                    s[it] = DA_I;
            }
            return s;
        };
        // entry: all U
        std::vector<size_t> work{0};
        in[0].assign(nv, DA_U);
        std::vector<bool> queued(nb, false);
        queued[0] = true;
        // start: begin at entry and revisit the blocks that changed
        while (!work.empty()) {
            size_t b = work.back();
            work.pop_back();
            queued[b] = false;
            St o = transfer(b, in[b]);
            out[b] = o;
            if (auto *t = f.blocks[b]->terminator())
                for (auto *s : t->blocks) {
                    if (!bi.count(s))
                        continue;
                    size_t sb = bi[s];
                    bool ch = false;
                    for (size_t v = 0; v < nv; ++v) {
                        uint8_t j = daJoin(in[sb][v], o[v]);
                        if (j != in[sb][v]) {
                            in[sb][v] = j;
                            ch = true;
                        }
                    }
                    if (ch && !queued[sb]) {
                        queued[sb] = true;
                        work.push_back(sb);
                    }
                }
        }
        // The reason for state M: via which path the value does / does not have the 'target' state
        std::function<std::string(size_t, size_t, uint8_t, std::unordered_set<size_t> &)> via =
            [&](size_t b, size_t v, uint8_t want, std::unordered_set<size_t> &seen) -> std::string {
            if (!seen.insert(b).second)
                return "";
            for (size_t p : preds[b])
                if (out[p][v] == want)
                    return f.blocks[p]->name;
            for (size_t p : preds[b])
                if (out[p][v] == DA_M) {
                    auto r = via(p, v, want, seen);
                    if (!r.empty())
                        return r;
                }
            return "";
        };
        auto why = [&](size_t b, size_t v, uint8_t s) -> std::string {
            // s = the state at this point is M; what is missing for the use: the 'uninitialized
            // path'
            std::unordered_set<size_t> seen;
            std::string n = via(b, v, s, seen);
            return n.empty()
                       ? std::string()
                       : ": '" + n + "' branch is " + (s == DA_U ? "uninitialized" : "initialized");
        };
        for (size_t b = 0; b < nb; ++b) {
            if (b != 0 && preds[b].empty())
                continue; // unreachable block
            const Block &bb = *f.blocks[b];
            St s = in[b];
            for (auto &Ip : bb.insts) {
                const Instruction &I = *Ip;
                std::vector<size_t> r;
                int it, as;
                varOps(I, r, it, as);
                auto needInit = [&](size_t v, const char *what) {
                    std::string n = "$" + uv[v]->name;
                    if (s[v] == DA_U)
                        at(&I, &bb,
                           std::string(opName(I.op)) + ": " + n + " is uninitialized; 'init " +
                               uv[v]->type->str() + " " + n + ", ...' is required before " + what);
                    else if (s[v] == DA_M)
                        at(&I, &bb,
                           std::string(opName(I.op)) + ": " + n + " may be uninitialized (" + what +
                               " is not allowed)" + why(b, v, DA_U));
                };
                for (size_t v : r)
                    needInit(v, "reading");
                if (as >= 0)
                    needInit((size_t)as, "assignment");
                if (it >= 0) {
                    std::string n = "$" + uv[it]->name;
                    if (s[it] == DA_I)
                        at(&I, &bb,
                           "init: " + n +
                               " is already initialized (later changes are the assignment '" + n +
                               " = ...')");
                    else if (s[it] == DA_M)
                        at(&I, &bb,
                           "init: " + n + " may already be initialized" + why(b, it, DA_I));
                    s[it] = DA_I;
                }
                if (I.op == Op::Ret)
                    for (size_t v = 0; v < nv; ++v)
                        if (s[v] == DA_M)
                            at(&I, &bb,
                               "ret: $" + uv[v]->name +
                                   " may be uninitialized (it must be definite at ret)" +
                                   why(b, v, DA_U));
            }
        }
    }

    // bb == nullptr: a $variable initial instruction (there is no %temporary yet)
    void inst(const Block *bbp, const Instruction &I, size_t i,
              const std::unordered_map<const Instruction *, size_t> &idx) {
        std::string on = opName(I.op);
        auto E = [&](const std::string &m) { at(&I, bbp, m); };
        for (auto *v : I.ops) {
            if (!v) {
                E(on + ": missing operand");
                return;
            }
            std::string why;
            if (v->isConstant() && !constOk(v, why))
                E(on + ": " + why);
            if (v->vkind == ValueKind::Inst && !bbp) {
                E("a %temporary cannot be used in a $variable initializer");
                continue;
            }
            if (v->vkind == ValueKind::Inst) {
                const Block &bb = *bbp;
                auto *d = static_cast<const Instruction *>(v);
                if (d->parent != &bb)
                    E("%" + d->name + " is defined in block '" + d->parent->name +
                      "'; it cannot be used in block '" + bb.name +
                      "' (values between blocks are carried through $variables)");
                else if (idx.at(d) >= i)
                    E("%" + d->name + " is used before it is defined");
            }
            if (v->vkind == ValueKind::ConstStr)
                E(on + ": a string literal is allowed only as a $variable initializer; use "
                       "string_const");
        }
        if (I.dest) {
            if (I.type->isVoid())
                E(on + " produces no value, so it cannot be assigned to $" + I.dest->name);
            else if (I.dest->type != I.type)
                E("$" + I.dest->name + " has type " + I.dest->type->str() +
                  ", assigned value has type " + I.type->str());
        }
        auto opT = [&](size_t k, const Type *t, const char *what) {
            if (k < I.ops.size() && I.ops[k]->type != t)
                E(on + ": " + what + " has type " + I.ops[k]->type->str() + ", expected " +
                  t->str());
        };
        auto need = [&](bool ok, const std::string &m) {
            if (!ok)
                E(on + ": " + m);
        };
        Type *T = I.aux;

        switch (I.op) {
        case Op::Add:
        case Op::Sub:
        case Op::Mul:
        case Op::Div:
        case Op::Rem:
            need(T->isNumeric(), "arithmetic is not allowed on " + T->str());
            opT(0, T, "operand");
            opT(1, T, "operand");
            break;
        case Op::Neg:
            need((T->isInt() && T->isSigned) || T->isFloat(),
                 "neg requires a signed integer or float");
            opT(0, T, "operand");
            break;
        case Op::AddWrap:
        case Op::SubWrap:
        case Op::MulWrap:
            need(T->isInt(), "wrapping arithmetic is only for integers");
            opT(0, T, "operand");
            opT(1, T, "operand");
            break;
        case Op::And:
        case Op::Or:
        case Op::Xor:
            need(T->isInt() || T->isBool(), "bit operations require an integer or bool");
            opT(0, T, "operand");
            opT(1, T, "operand");
            break;
        case Op::Not:
            need(T->isInt() || T->isBool(), "not requires an integer or bool");
            opT(0, T, "operand");
            break;
        case Op::Shl:
        case Op::Shr:
            need(T->isInt(), "a shift requires an integer");
            opT(0, T, "operand");
            opT(1, T, "shift amount");
            break;
        case Op::Eq:
        case Op::Ne:
            need(T->isNumeric() || T->isBool() || T->isObj() || T->isArray() || T->isOpt() ||
                     T->isFn(),
                 T->isString() ? "compare string contents with string_eq"
                               : T->str() + " cannot be compared for equality");
            opT(0, T, "operand");
            opT(1, T, "operand");
            break;
        case Op::Lt:
        case Op::Le:
        case Op::Gt:
        case Op::Ge:
            need(T->isNumeric(), T->str() + " cannot be compared by ordering");
            opT(0, T, "operand");
            opT(1, T, "operand");
            break;
        case Op::Conv:
            opT(0, T, "source");
            need((T->isNumeric() || T->isBool()) && I.type->isNumeric(),
                 T->str() + " -> " + I.type->str() +
                     " conversion does not exist (for a conversion to bool use ne 0)");
            break;
        case Op::ConvWrap:
            opT(0, T, "source");
            need(T->isInt() && I.type->isInt(), T->str() + " -> " + I.type->str() +
                                                    " conv_wrap needs integer types on both sides");
            break;
        case Op::Copy:
            opT(0, T, "value");
            need(I.dest != nullptr, "the result of copy must be written to a $variable");
            break;
        case Op::Select:
            opT(0, tc_.boolTy(), "condition");
            opT(1, T, "value");
            opT(2, T, "value");
            break;
        case Op::StructNew:
        case Op::ObjNew: {
            bool obj = I.op == Op::ObjNew;
            if (!T->def || T->def->isObj != obj) {
                E(on + ": " + T->str() + (obj ? " is not an obj" : " is not a struct"));
                break;
            }
            if (obj && T->def->atomicRc) {
                E(on + ": " + T->str() + " is atomic_rc; only the runtime creates it");
                break;
            }
            std::vector<int> count(T->def->fields.size(), 0);
            for (size_t k = 0; k < I.fieldOrder.size(); ++k) {
                int fi = I.fieldOrder[k];
                if (fi < 0)
                    continue;
                if (++count[fi] > 1)
                    E(on + ": field '" + T->def->fields[fi].name + "' given twice");
                opT(k, T->def->fields[fi].type, ("alan '" + T->def->fields[fi].name + "'").c_str());
            }
            for (size_t k = 0; k < count.size(); ++k)
                if (!count[k])
                    E(on + ": field '" + T->def->fields[k].name +
                      "' is missing (an uninitialized field is not allowed)");
            break;
        }
        case Op::FieldGet:
        case Op::FieldSet:
            if (!T->def) {
                E(on + ": " + T->str() + " is not a type with fields");
                break;
            }
            opT(0, T, "target");
            if (I.op == Op::FieldSet) {
                if (!T->def->isObj && (I.ops.empty() || I.ops[0]->vkind != ValueKind::Var))
                    E("field_set: a struct is a value type; only a struct in a $variable can be "
                      "modified");
                opT(1, T->def->fields[I.field].type, "value");
            }
            break;
        case Op::GlobalLoad:
        case Op::GlobalStore:
            if (!I.global) {
                E(on + ": the global is missing");
                break;
            }
            need(T == I.global->type, "global @" + I.global->name + " has type " +
                                          I.global->type->str() + ", the instruction says " +
                                          T->str());
            if (I.op == Op::GlobalStore)
                opT(0, I.global->type, "value");
            break;
        case Op::StringLen:
        case Op::StringLetters:
            opT(0, tc_.stringTy(), "operand");
            break;
        case Op::BytesFind: {
            Type *bytes = tc_.arrayTy(tc_.intTy(8, false));
            need(I.ops.size() > 0 && (I.ops[0]->type == tc_.stringTy() || I.ops[0]->type == bytes),
                 "source must be a string or an array<u8>");
            opT(1, tc_.intTy(8, false), "byte");
            opT(2, tc_.i64(), "start offset");
            break;
        }
        case Op::StringSetLetters:
            opT(0, tc_.stringTy(), "string");
            opT(1, tc_.i64(), "letter count");
            break;
        case Op::StringConcat:
        case Op::StringEq:
            opT(0, tc_.stringTy(), "operand");
            opT(1, tc_.stringTy(), "operand");
            break;
        case Op::StringGet:
        case Op::StringGetUnchecked:
            opT(0, tc_.stringTy(), "string");
            opT(1, tc_.i64(), "index");
            break;
        case Op::StringNew:
        case Op::StringNewUninit:
            opT(0, tc_.i64(), "length");
            break;
        case Op::StringSetUnchecked:
            opT(0, tc_.stringTy(), "string");
            opT(1, tc_.i64(), "index");
            opT(2, tc_.intTy(8, false), "byte");
            break;
        case Op::BytesCopy: {
            Type *bytes = tc_.arrayTy(tc_.intTy(8, false));
            for (size_t k = 0; k < 3 && k < I.ops.size(); k += 2)
                need(I.ops[k]->type == tc_.stringTy() || I.ops[k]->type == bytes,
                     std::string(k == 0 ? "destination" : "source") +
                         " must be a string or an array<u8>, found " + I.ops[k]->type->str());
            opT(1, tc_.i64(), "destination offset");
            opT(3, tc_.i64(), "source offset");
            opT(4, tc_.i64(), "count");
            break;
        }
        case Op::ArrayNew: {
            std::string why;
            need(typeOk(tc_.arrayTy(T), why), why);
            opT(0, tc_.i64(), "capacity");
            break;
        }
        case Op::ArrayNewUninit: {
            std::string why;
            need(typeOk(tc_.arrayTy(T), why), why);
            need(!T->hasRefs(), "an uninitialized array may only hold elements without references "
                                "(its elements are garbage until filled and are never released)");
            opT(0, tc_.i64(), "length");
            break;
        }
        case Op::ArrayNewZero: {
            std::string why;
            need(typeOk(tc_.arrayTy(T), why), why);
            need(T->zeroable(), T->str() + " elements are not valid as zero (it contains a "
                                           "non-null reference): use array_new + array_push; "
                                           "a zeroed array is only possible for numbers/bool, "
                                           "structs with primitive fields and opt<T> elements");
            opT(0, tc_.i64(), "length");
            break;
        }
        case Op::ArrayLen:
            opT(0, tc_.arrayTy(T), "array");
            break;
        case Op::ArrayGet:
        case Op::ArrayGetUnchecked:
            opT(0, tc_.arrayTy(T), "array");
            opT(1, tc_.i64(), "index");
            break;
        case Op::ArraySet:
        case Op::ArraySetUnchecked:
            if (I.op == Op::ArraySetUnchecked)
                need(!T->hasRefs(), "the old element is not released, so only elements without "
                                    "references are allowed");
            opT(0, tc_.arrayTy(T), "array");
            opT(1, tc_.i64(), "index");
            opT(2, T, "value");
            break;
        case Op::ArrayPush:
        case Op::ArrayPushReserved:
            opT(0, tc_.arrayTy(T), "array");
            opT(1, T, "value");
            break;
        case Op::ArrayPop:
            opT(0, tc_.arrayTy(T), "array");
            break;
        case Op::ArrayFill:
            opT(0, tc_.arrayTy(T), "array");
            opT(1, tc_.i64(), "index");
            opT(2, T, "value");
            break;
        case Op::ArraySetLen:
            opT(0, tc_.arrayTy(T), "array");
            opT(1, tc_.i64(), "length");
            break;
        case Op::ArrayReserve:
            opT(0, tc_.arrayTy(T), "array");
            opT(1, tc_.i64(), "capacity");
            break;
        case Op::OptNone:
        case Op::OptSome:
        case Op::OptIs:
        case Op::OptUnwrap: {
            need(T->isRef(), "opt wraps only obj, string or array");
            if (I.op == Op::OptSome)
                opT(0, T, "value");
            if (I.op == Op::OptIs || I.op == Op::OptUnwrap)
                opT(0, tc_.optTy(T), "operand");
            break;
        }
        case Op::Retain:
        case Op::Release:
            opT(0, T, "operand");
            need(T->hasRefs(), T->str() + " contains no references; " + on + " has no effect");
            if (I.ops.size() == 2) {
                need(I.ops[1]->vkind == ValueKind::Var && I.ops[1]->type == tc_.i64(),
                     on + ": the stamp must be an i64 $variable");
            } else {
                need(I.ops.size() == 1, on + " takes a value and an optional stamp");
            }
            break;
        case Op::Init: {
            auto *x = I.ops.empty() ? nullptr : I.ops[0];
            if (!x || x->vkind != ValueKind::Var) {
                E("init: the target must be a $variable");
                break;
            }
            if (!static_cast<const Var *>(x)->uninit)
                E("init: $" + x->name + " is not declared uninit; it already has an initial value");
            opT(0, T, "target");
            opT(1, T, "value");
            break;
        }
        case Op::FnRef:
            need(I.callee && !I.callee->isExtern ? true : I.callee != nullptr, "no such function");
            if (I.callee && const_cast<Function *>(I.callee)->fnType() != I.type)
                E("fn_ref: @" + I.callee->name + " has type " +
                  const_cast<Function *>(I.callee)->fnType()->str());
            if (I.callee)
                for (auto &p : I.callee->params)
                    if (p->owned)
                        E("fn_ref: @" + I.callee->name +
                          " has an owned parameter; only a direct call can hand over a count");
            break;
        case Op::Call:
            if (I.ops.size() != I.callee->params.size())
                E("@" + I.callee->name + " expects " + std::to_string(I.callee->params.size()) +
                  " arguments, got " + std::to_string(I.ops.size()));
            else
                for (size_t k = 0; k < I.ops.size(); ++k)
                    opT(k, I.callee->params[k]->type, "argument");
            if (I.type != I.callee->retType)
                E("call: @" + I.callee->name + " returns " + I.callee->retType->str());
            break;
        case Op::Safepoint: {
            const Function *function = bbp->parent;
            bool atEntry = function->blocks[0].get() == bbp && i == 0;
            bool beforeBackEdge = false;
            if (const Instruction *terminator = bbp->terminator(); terminator && i + 2 == bbp->insts.size()) {
                size_t own = 0;
                for (size_t k = 0; k < function->blocks.size(); ++k)
                    if (function->blocks[k].get() == bbp) own = k;
                for (const Block *target : terminator->blocks)
                    for (size_t k = 0; k <= own; ++k)
                        if (function->blocks[k].get() == target) beforeBackEdge = true;
            }
            if (!atEntry && !beforeBackEdge)
                E("safepoint: only at the start of the entry block or right before the branch of a back edge");
            if (!I.ops.empty())
                E("safepoint takes no operands");
            break;
        }
        case Op::CallRuntime: {
            const char *signature = runtimeSignature(I.str);
            if (signature == nullptr) {
                E("call_runtime: @" + I.str + " is not a registered runtime symbol");
                break;
            }
            std::string actual = I.type->str() + " (";
            for (size_t k = 0; k < I.ops.size(); ++k)
                actual += (k ? ", " : "") + I.ops[k]->type->str();
            actual += ")";
            if (actual != signature)
                E("call_runtime: @" + I.str + " has the signature " + signature + ", the call has " + actual);
            break;
        }
        case Op::CallIndirect: {
            auto *ft = I.ops.empty() ? nullptr : I.ops[0]->type;
            if (!ft || !ft->isFn()) {
                E("call: the called value is not a function pointer");
                break;
            }
            if (I.ops.size() - 1 != ft->params.size())
                E("call: the argument count does not match the function type");
            else
                for (size_t k = 1; k < I.ops.size(); ++k)
                    opT(k, ft->params[k - 1], "argument");
            if (I.type != ft->elem)
                E("call: the return type is " + ft->elem->str());
            break;
        }
        case Op::VarRef: {
            auto *x = I.ops.empty() ? nullptr : I.ops[0];
            if (!x || x->vkind != ValueKind::Var) {
                E("var_ref: the operand must be a $variable");
                break;
            }
            opT(0, T, "$variable");
            if (static_cast<const Var *>(x)->uninit)
                E("var_ref: $" + x->name +
                  " is declared uninit; only a $variable with an initial value can be referenced");
            if (I.type != tc_.stackRefTy(T))
                E("var_ref: the result must be " + tc_.stackRefTy(T)->str());
            break;
        }
        case Op::RefLoad:
            opT(0, tc_.stackRefTy(T), "reference");
            if (I.type != T)
                E("ref_load: the result must be " + T->str());
            break;
        case Op::RefStore:
            opT(0, tc_.stackRefTy(T), "reference");
            opT(1, T, "value");
            need(!T->isStackBound(), "a stack-bound value cannot be stored through a reference (it "
                                     "could outlive its frame)");
            break;
        case Op::Bind: {
            if (!T->isFn() || T->params.empty() || !T->params[0]->isStackRef()) {
                E("bind: the function type must take the environment as its first parameter: "
                  "fn(stackref<E>, ...) -> R");
                break;
            }
            opT(0, T, "function");
            opT(1, T->params[0]->elem, "environment");
            std::vector<Type *> rest(T->params.begin() + 1, T->params.end());
            if (I.type != tc_.boundTy(T->elem, rest))
                E("bind: the result must be " + tc_.boundTy(T->elem, rest)->str());
            break;
        }
        case Op::CallBound: {
            auto *bt = I.ops.empty() ? nullptr : I.ops[0]->type;
            if (!bt || !bt->isBound()) {
                E("call_bound: the called value is not a bound function");
                break;
            }
            if (I.ops.size() - 1 != bt->params.size())
                E("call_bound: the argument count does not match the bound type");
            else
                for (size_t k = 1; k < I.ops.size(); ++k)
                    opT(k, bt->params[k - 1], "argument");
            if (I.type != bt->elem)
                E("call_bound: the return type is " + bt->elem->str());
            break;
        }
        case Op::ObjView: {
            auto *from = I.ops.empty() ? nullptr : I.ops[0]->type;
            if (!T->isObj() || !from || !from->isObj() || !from->def->hasPrefix(T->def))
                E("obj_view: " + (from ? from->str() : std::string("?")) + " cannot be viewed as " +
                  T->str() + " (only as itself or one of its layout prefixes)");
            break;
        }
        case Op::AnyObjFrom: {
            auto *from = I.ops.empty() ? nullptr : I.ops[0]->type;
            if (!from || !from->isObj() || from->def->tableIndex(I.table) < 0)
                E("anyobj_from: " + (from ? from->str() : std::string("?")) +
                  " does not carry function table " + I.table->name);
            break;
        }
        case Op::RefBits:
        case Op::BitsRef: {
            const bool toBits = I.op == Op::RefBits;
            if (!T->isRef() && !(T->isOpt() && T->elem->isRef())) {
                E(std::string(toBits ? "ref_bits" : "bits_ref") + ": " + T->str() +
                  " is not a reference type (obj, string, array, anyobj)");
                break;
            }
            if (toBits) {
                opT(0, T, "reference");
                if (I.type->kind != TypeKind::Int || I.type->bits != 64 || !I.type->isSigned)
                    E("ref_bits: the result type is " + I.type->str() + ", not i64");
            } else {
                auto *from = I.ops.empty() ? nullptr : I.ops[0]->type;
                if (!from || from->kind != TypeKind::Int || from->bits != 64 || !from->isSigned)
                    E("bits_ref: the operand is " + (from ? from->str() : std::string("?")) + ", not i64");
                if (I.type != T)
                    E("bits_ref: the result type is " + I.type->str());
            }
            break;
        }
        case Op::WeakNew:
        case Op::WeakGet: {
            const bool isNew = I.op == Op::WeakNew;
            if (!T->isObj()) {
                E(on + ": the target type must be an obj, found " + T->str());
                break;
            }
            TypeDef *box = tc_.weakBoxDef(T->def);
            // the box type of every target is made on demand; a box def is never a target itself
            if (T->def->name.compare(0, 5, "weak.") == 0)
                E(on + ": a weak box cannot be the target of a weak reference");
            opT(0, isNew ? T : box->type, isNew ? "target" : "weak box");
            if (I.type != (isNew ? box->type : tc_.optTy(T)))
                E(on + ": the result type is " + (isNew ? box->type->str() : tc_.optTy(T)->str()));
            break;
        }
        case Op::CallTable: {
            auto *self = I.ops.empty() ? nullptr : I.ops[0]->type;
            bool carries = self && ((self->isAnyObj() && self->table == I.table) ||
                                    (self->isObj() && self->def->tableIndex(I.table) >= 0));
            if (!carries) {
                E("call_table: the receiver " + (self ? self->str() : std::string("?")) +
                  " does not carry function table " + I.table->name);
                break;
            }
            const Type *slot = I.table->slots[I.field].type;
            if (I.ops.size() - 1 != slot->params.size())
                E("call_table: the argument count does not match " + I.table->name + "." +
                  I.table->slots[I.field].name);
            else
                for (size_t k = 1; k < I.ops.size(); ++k)
                    opT(k, slot->params[k - 1], "argument");
            if (I.type != slot->elem)
                E("call_table: the slot returns " + slot->elem->str());
            break;
        }
        case Op::Ret:
            if (f_->retType->isVoid() ? !I.ops.empty() : I.ops.size() != 1)
                E("ret: the function returns " + f_->retType->str());
            else if (!I.ops.empty())
                opT(0, f_->retType, "return value");
            break;
        case Op::CondBr:
            opT(0, tc_.boolTy(), "condition");
            break;
        default:
            break;
        }
    }
};

} // namespace

std::vector<std::string> verify(const Module &m) { return Verifier(m).run(); }

} // namespace saqut::hir

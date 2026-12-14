#include "heavyir/HIR.h"

#include <functional>
#include <unordered_map>
#include <unordered_set>

namespace saqut::hir {

// ---------------------------------------------------------------- Type

const char *typeKindName(TypeKind k) {
    static const char *n[] = {"void", "bool", "int", "float", "struct", "obj", "string", "array", "opt", "fn"};
    static_assert(sizeof(n) / sizeof(n[0]) == TYPE_KIND_COUNT);
    return n[(unsigned)k];
}

bool Type::hasRefs() const {
    switch (kind) {
    case TypeKind::Obj: case TypeKind::String: case TypeKind::Array: case TypeKind::Opt: return true;
    case TypeKind::Struct:
        for (auto &f : def->fields)
            if (f.type->hasRefs()) return true;
        return false;
    default: return false;
    }
}

bool Type::zeroable() const {
    switch (kind) {
    case TypeKind::Obj: case TypeKind::String: case TypeKind::Array: case TypeKind::Fn: case TypeKind::Void:
        return false;
    case TypeKind::Struct:
        for (auto &f : def->fields)
            if (!f.type->zeroable()) return false;
        return true;
    default: return true; // sayılar, bool, opt (null)
    }
}

std::string Type::str() const {
    switch (kind) {
    case TypeKind::Void: return "void";
    case TypeKind::Bool: return "bool";
    case TypeKind::Int: return (isSigned ? "i" : "u") + std::to_string(bits);
    case TypeKind::Float: return "f" + std::to_string(bits);
    case TypeKind::Struct: case TypeKind::Obj: return def->name;
    case TypeKind::String: return "string";
    case TypeKind::Array: return "array<" + elem->str() + ">";
    case TypeKind::Opt: return "opt<" + elem->str() + ">";
    case TypeKind::Fn: {
        std::string s = "fn(";
        for (size_t i = 0; i < params.size(); ++i) s += (i ? ", " : "") + params[i]->str();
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
        if (t->kind == TypeKind::Int && t->bits == bits && t->isSigned == isSigned) return t.get();
    auto *t = make(TypeKind::Int);
    t->bits = bits;
    t->isSigned = isSigned;
    return t;
}

Type *TypeContext::arrayTy(Type *elem) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::Array && t->elem == elem) return t.get();
    auto *t = make(TypeKind::Array);
    t->elem = elem;
    return t;
}

Type *TypeContext::optTy(Type *inner) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::Opt && t->elem == inner) return t.get();
    auto *t = make(TypeKind::Opt);
    t->elem = inner;
    return t;
}

Type *TypeContext::fnTy(Type *ret, std::vector<Type *> params) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::Fn && t->elem == ret && t->params == params) return t.get();
    auto *t = make(TypeKind::Fn);
    t->elem = ret;
    t->params = std::move(params);
    return t;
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

TypeDef *TypeContext::getDef(const std::string &name) const {
    for (auto &d : defs_)
        if (d->name == name) return d.get();
    return nullptr;
}

// ---------------------------------------------------------------- Function / Module

Function::Function(Module *m, std::string n, Type *ret, const std::vector<Type *> &ps)
    : name(std::move(n)), retType(ret), parent(m) {
    for (unsigned i = 0; i < ps.size(); ++i) params.push_back(std::make_unique<Param>(ps[i], this, i));
}

Var *Function::addVar(Type *t, std::string n, Value *init) {
    vars.push_back(std::make_unique<Var>(t, this, std::move(n)));
    vars.back()->init = init;
    return vars.back().get();
}

Var *Function::getVar(const std::string &n) const {
    for (auto &v : vars)
        if (v->name == n) return v.get();
    return nullptr;
}

Block *Function::addBlock(std::string n) {
    blocks.push_back(std::make_unique<Block>(std::move(n), this));
    return blocks.back().get();
}

Type *Function::fnType() {
    std::vector<Type *> ps;
    for (auto &p : params) ps.push_back(p->type);
    return parent->types.fnTy(retType, ps);
}

unsigned Module::addFile(const std::string &path) {
    for (size_t i = 0; i < files.size(); ++i)
        if (files[i] == path) return (unsigned)i + 1;
    files.push_back(path);
    return (unsigned)files.size();
}

Function *Module::addFunction(std::string n, Type *ret, const std::vector<Type *> &ps) {
    funcs_.push_back(std::make_unique<Function>(this, std::move(n), ret, ps));
    return funcs_.back().get();
}

Function *Module::getFunction(const std::string &n) const {
    for (auto &f : funcs_)
        if (f->name == n) return f.get();
    return nullptr;
}

template <typename T, typename... A> static T *keep(std::vector<std::unique_ptr<Value>> &v, A &&...a) {
    v.push_back(std::make_unique<T>(std::forward<A>(a)...));
    return static_cast<T *>(v.back().get());
}
ConstInt *Module::constInt(Type *t, u128 v) {
    if (t->bits < 128) v &= (((u128)1) << t->bits) - 1;
    return keep<ConstInt>(consts_, t, v);
}
ConstFloat *Module::constFloat(Type *t, double v) { return keep<ConstFloat>(consts_, t, v); }
ConstBool *Module::constBool(bool v) { return keep<ConstBool>(consts_, types.boolTy(), v); }
ConstNull *Module::constNull(Type *t) { return keep<ConstNull>(consts_, t); }
ConstZero *Module::constZero(Type *t) { return keep<ConstZero>(consts_, t); }
ConstStr *Module::constStr(const std::string &s) { return keep<ConstStr>(consts_, types.stringTy(), s); }

const char *opName(Op op) {
    static const char *names[] = {
        "add", "sub", "mul", "div", "rem", "neg",
        "add_wrap", "sub_wrap", "mul_wrap",
        "and", "or", "xor", "not", "shl", "shr",
        "eq", "ne", "lt", "le", "gt", "ge",
        "conv",
        "copy", "select",
        "struct_new", "obj_new", "field_get", "field_set",
        "string_const", "string_len", "string_concat", "string_eq", "string_get",
        "array_new", "array_new_zero", "array_len", "array_get", "array_set", "array_push",
        "opt_none", "opt_some", "opt_is", "opt_unwrap",
        "retain", "release", "init",
        "fn_ref", "call", "call_indirect",
        "ret", "br", "condbr", "unreachable",
    };
    static_assert(sizeof(names) / sizeof(names[0]) == (size_t)Op::Unreachable + 1);
    return names[(unsigned)op];
}

void stripDebug(Module &m) {
    for (auto &d : m.types.defs()) {
        d->dbgName.clear();
        d->dbgKind.clear();
        for (auto &f : d->fields) f.dbgName.clear();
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
        for (auto &f : m_.functions())
            if (!f->isExtern) fn(*f);
        return std::move(errs_);
    }

private:
    const Module &m_;
    TypeContext &tc_;
    std::vector<std::string> errs_;
    const Function *f_ = nullptr;

    static std::string pos(unsigned l, unsigned c) { return std::to_string(l) + ":" + std::to_string(c) + ": "; }
    void at(const Instruction *I, const Block *bb, const std::string &msg) {
        if (I && I->textLine) errs_.push_back(pos(I->textLine, I->textCol) + msg);
        else if (!I && bb && bb->textLine) errs_.push_back(pos(bb->textLine, bb->textCol) + msg);
        else errs_.push_back("@" + (f_ ? f_->name : std::string("?")) + (bb ? "/" + bb->name : "") + ": " + msg);
    }

    // tip iyi biçimli mi (opt sadece referansla, void sadece dönüşte...)
    bool typeOk(const Type *t, std::string &why) {
        switch (t->kind) {
        case TypeKind::Void: why = "void burada kullanılamaz"; return false;
        case TypeKind::Opt:
            if (!t->elem->isRef()) { why = "opt<" + t->elem->str() + ">: opt sadece obj, string veya array sarar"; return false; }
            return true;
        case TypeKind::Array: return typeOk(t->elem, why);
        case TypeKind::Fn:
            for (auto *p : t->params)
                if (!typeOk(p, why)) return false;
            return t->elem->isVoid() || typeOk(t->elem, why);
        default: return true;
        }
    }

    void typeDefs() {
        for (auto &d : tc_.defs()) {
            auto where = [&](const std::string &m) {
                errs_.push_back(d->textLine ? pos(d->textLine, d->textCol) + m : d->name + ": " + m);
            };
            std::unordered_set<std::string> seen;
            for (auto &f : d->fields) {
                if (!seen.insert(f.name).second) where(d->name + "." + f.name + " iki kez tanımlandı");
                std::string why;
                if (!typeOk(f.type, why)) where(d->name + "." + f.name + ": " + why);
            }
            // değer tipi struct kendini (doğrudan veya iç struct'lar üzerinden) içeremez
            if (!d->isObj) {
                std::unordered_set<const TypeDef *> path;
                std::function<bool(const TypeDef *)> cyc = [&](const TypeDef *x) {
                    if (!path.insert(x).second) return x == d.get();
                    for (auto &f : x->fields)
                        if (f.type->isStruct() && cyc(f.type->def)) return true;
                    path.erase(x);
                    return false;
                };
                if (cyc(d.get())) where("struct " + d->name + " kendini değer olarak içeriyor (sonsuz boyut); obj veya array kullanın");
            }
        }
    }

    // sabitlerin tip kuralları
    bool constOk(const Value *v, std::string &why) {
        switch (v->vkind) {
        case ValueKind::ConstNull:
            if (!v->type->isOpt()) { why = "null sadece opt<T> olabilir, " + v->type->str() + " asla null olamaz"; return false; }
            return true;
        case ValueKind::ConstZero:
            if (!v->type->zeroable()) { why = "zeroinit " + v->type->str() + " için geçersiz (null olamayan referans içeriyor)"; return false; }
            return true;
        case ValueKind::ConstStr:
            if (!v->type->isString()) { why = "string literal " + v->type->str() + " olamaz"; return false; }
            return true;
        case ValueKind::ConstBool:
            if (!v->type->isBool()) { why = "true/false sadece bool"; return false; }
            return true;
        case ValueKind::ConstInt:
            if (!v->type->isInt()) { why = "tamsayı sabiti " + v->type->str() + " olamaz"; return false; }
            return true;
        case ValueKind::ConstFloat:
            if (!v->type->isFloat()) { why = "float sabiti " + v->type->str() + " olamaz"; return false; }
            return true;
        default: return true;
        }
    }

    // debug etiketleri var olan tip/alan/fonksiyon/parametrelere işaret etmeli
    void debugTags(const Function &f) {
        auto E = [&](const std::string &m) { errs_.push_back("@" + f.name + ": debug: " + m); };
        if (f.dbgOwner && !tc_.getDef(f.dbgOwner->name)) E("sahip tip tanımlı değil");
        if (f.dbgSelf >= 0) {
            if (f.dbgSelf >= (int)f.params.size()) E("self parametresi " + std::to_string(f.dbgSelf) + " yok (" + std::to_string(f.params.size()) + " parametre)");
            else if (!f.dbgOwner) E("self verilmiş ama sahip tip (owner) yok");
            else if (f.params[f.dbgSelf]->type != f.dbgOwner->type)
                E("self parametresinin tipi " + f.params[f.dbgSelf]->type->str() + ", sahip tip " + f.dbgOwner->name);
        }
    }

    void fn(const Function &f) {
        f_ = &f;
        debugTags(f);
        for (auto &p : f.params) {
            std::string why;
            if (!typeOk(p->type, why)) at(nullptr, nullptr, "%" + p->name + ": " + why);
        }
        for (auto &v : f.vars) {
            auto E = [&](const std::string &m) {
                errs_.push_back(v->textLine ? pos(v->textLine, v->textCol) + m : "@" + f.name + ": $" + v->name + ": " + m);
            };
            std::string why;
            if (!typeOk(v->type, why)) E("$" + v->name + ": " + why);
            if (v->initInst) {
                auto *I = v->initInst;
                // struct_new: alanları taşıdığı (move) için sonuç sahiplidir
                bool owned = I->op == Op::ObjNew || I->op == Op::ArrayNew || I->op == Op::ArrayNewZero || I->op == Op::StringConcat ||
                             I->op == Op::Call || I->op == Op::StructNew;
                if (!owned)
                    at(I, nullptr, std::string("$") + v->name + ": başlangıç komutu +1 sahipli sonuç dönmeli (obj_new, array_new, array_new_zero, struct_new, string_concat, call); '" + opName(I->op) + "' olamaz");
                else if (I->type != v->type)
                    at(I, nullptr, "$" + v->name + " tipi " + v->type->str() + ", başlangıç komutunun sonucu " + I->type->str());
                // operandlar: sadece sabit, %param ve DAHA ÖNCE bildirilmiş $değişken
                for (auto *op : I->ops)
                    if (op && op->vkind == ValueKind::Var) {
                        bool earlier = false;
                        for (auto &w : f.vars) {
                            if (w.get() == v.get()) break;
                            if (w.get() == op) earlier = true;
                        }
                        if (!earlier) at(I, nullptr, "$" + v->name + " başlangıcında $" + op->name + " henüz bildirilmemiş");
                        else if (static_cast<const Var *>(op)->uninit)
                            at(I, nullptr, "$" + v->name + " başlangıcında uninit $" + op->name + " okunamaz (başlatılmamış)");
                    }
                inst(nullptr, *I, 0, {});
                continue;
            }
            if (v->uninit) {
                // uninit: sadece başlangıç değeri verilemeyen tipler (null olamayan referans, referans içeren struct)
                if (!(v->type->isRef() || (v->type->isStruct() && !v->type->zeroable())))
                    E("$" + v->name + ": " + v->type->str() + " için uninit kullanılamaz; sadece obj/string/array ve referans alanlı struct uninit olabilir, "
                      "diğer tiplere normal başlangıç değeri verin");
                continue;
            }
            if (!v->init) { E("$" + v->name + " başlangıç değeri zorunlu"); continue; }
            if (v->init->vkind == ValueKind::Inst || v->init->vkind == ValueKind::Var)
                E("$" + v->name + " başlangıç değeri sabit, %param veya string literal olmalı");
            else if (!constOk(v->init, why)) E("$" + v->name + ": " + why);
            else if (v->init->type != v->type) E("$" + v->name + " tipi " + v->type->str() + ", başlangıç değeri " + v->init->type->str());
        }
        std::unordered_map<const Instruction *, size_t> idx;
        for (auto &bb : f.blocks)
            for (size_t i = 0; i < bb->insts.size(); ++i) idx[bb->insts[i].get()] = i;
        for (auto &bb : f.blocks) {
            bool anyTerm = false;
            for (auto &I : bb->insts) anyTerm |= I->isTerminator();
            if (!anyTerm) at(nullptr, bb.get(), "blok '" + bb->name + "' bir terminator (ret/br/unreachable) ile bitmiyor");
            for (size_t i = 0; i < bb->insts.size(); ++i) {
                auto &I = *bb->insts[i];
                if (I.isTerminator() && i + 1 < bb->insts.size())
                    at(bb->insts[i + 1].get(), bb.get(), "ulaşılamaz komut: blok '" + bb->name + "' daha önce bir terminator ile bitti");
                inst(bb.get(), I, i, idx);
            }
        }
        definiteAssign(f);
    }

    // ---- KESİN ATAMA (definite assignment): uninit $değişkenler için CFG üzerinde ileri veri akışı.
    // Durum: U = kesin başlatılmamış, I = kesin başlatılmış, M = belki. (0 = bu noktaya henüz yol yok)
    enum : uint8_t { DA_NONE = 0, DA_U = 1, DA_I = 2, DA_M = 3 };
    static uint8_t daJoin(uint8_t a, uint8_t b) { if (a == DA_NONE) return b; if (b == DA_NONE) return a; return a == b ? a : (uint8_t)DA_M; }

    void definiteAssign(const Function &f) {
        std::vector<const Var *> uv;
        std::unordered_map<const Value *, size_t> ui;
        for (auto &v : f.vars)
            if (v->uninit) { ui[v.get()] = uv.size(); uv.push_back(v.get()); }
        if (uv.empty()) return;
        const size_t nb = f.blocks.size(), nv = uv.size();
        std::unordered_map<const Block *, size_t> bi;
        for (size_t i = 0; i < nb; ++i) bi[f.blocks[i].get()] = i;
        std::vector<std::vector<size_t>> preds(nb);
        for (size_t i = 0; i < nb; ++i)
            if (auto *t = f.blocks[i]->terminator())
                for (auto *s : t->blocks)
                    if (bi.count(s)) preds[bi[s]].push_back(i);
        using St = std::vector<uint8_t>;
        std::vector<St> in(nb, St(nv, DA_NONE)), out(nb, St(nv, DA_NONE));
        auto varOps = [&](const Instruction &I, std::vector<size_t> &reads, int &initTarget, int &assigned) {
            initTarget = -1; assigned = -1;
            size_t from = 0;
            if (I.op == Op::Init && !I.ops.empty()) {
                auto it = ui.find(I.ops[0]);
                if (it != ui.end()) initTarget = (int)it->second;
                from = 1;
            }
            for (size_t k = from; k < I.ops.size(); ++k) {
                auto it = ui.find(I.ops[k]);
                if (it != ui.end()) reads.push_back(it->second);
            }
            if (I.dest) {
                auto it = ui.find(I.dest);
                if (it != ui.end()) assigned = (int)it->second;
            }
        };
        // geçiş: init -> I; (diğer işlemler durumu değiştirmez)
        auto transfer = [&](size_t b, St s) {
            for (auto &I : f.blocks[b]->insts) {
                std::vector<size_t> r; int it, as;
                varOps(I.operator*(), r, it, as);
                if (it >= 0) s[it] = DA_I;
            }
            return s;
        };
        // entry: hepsi U
        std::vector<size_t> work{0};
        in[0].assign(nv, DA_U);
        std::vector<bool> queued(nb, false);
        queued[0] = true;
        // başlangıç: entry'den başla, değişen blokları yeniden dolaş
        while (!work.empty()) {
            size_t b = work.back();
            work.pop_back();
            queued[b] = false;
            St o = transfer(b, in[b]);
            out[b] = o;
            if (auto *t = f.blocks[b]->terminator())
                for (auto *s : t->blocks) {
                    if (!bi.count(s)) continue;
                    size_t sb = bi[s];
                    bool ch = false;
                    for (size_t v = 0; v < nv; ++v) {
                        uint8_t j = daJoin(in[sb][v], o[v]);
                        if (j != in[sb][v]) { in[sb][v] = j; ch = true; }
                    }
                    if (ch && !queued[sb]) { queued[sb] = true; work.push_back(sb); }
                }
        }
        // M durumunun nedeni: hangi yoldan 'hedef' durumuna sahip değil / sahip
        std::function<std::string(size_t, size_t, uint8_t, std::unordered_set<size_t> &)> via =
            [&](size_t b, size_t v, uint8_t want, std::unordered_set<size_t> &seen) -> std::string {
            if (!seen.insert(b).second) return "";
            for (size_t p : preds[b])
                if (out[p][v] == want) return f.blocks[p]->name;
            for (size_t p : preds[b])
                if (out[p][v] == DA_M) {
                    auto r = via(p, v, want, seen);
                    if (!r.empty()) return r;
                }
            return "";
        };
        auto why = [&](size_t b, size_t v, uint8_t s) -> std::string {
            // s = bu noktadaki durum M; kullanım için eksik olan: 'başlatılmamış yol'
            std::unordered_set<size_t> seen;
            std::string n = via(b, v, s, seen);
            return n.empty() ? std::string() : ": '" + n + "' dalında " + (s == DA_U ? "başlatılmamış" : "başlatılmış");
        };
        for (size_t b = 0; b < nb; ++b) {
            if (b != 0 && preds[b].empty()) continue; // ulaşılamaz blok
            const Block &bb = *f.blocks[b];
            St s = in[b];
            for (auto &Ip : bb.insts) {
                const Instruction &I = *Ip;
                std::vector<size_t> r; int it, as;
                varOps(I, r, it, as);
                auto needInit = [&](size_t v, const char *what) {
                    std::string n = "$" + uv[v]->name;
                    if (s[v] == DA_U) at(&I, &bb, std::string(opName(I.op)) + ": " + n + " başlatılmamış; " + what + " öncesi 'init " + uv[v]->type->str() + " " + n + ", ...' gerekir");
                    else if (s[v] == DA_M) at(&I, &bb, std::string(opName(I.op)) + ": " + n + " belki başlatılmamış (" + what + " yapılamaz)" + why(b, v, DA_U));
                };
                for (size_t v : r) needInit(v, "okuma");
                if (as >= 0) needInit((size_t)as, "atama");
                if (it >= 0) {
                    std::string n = "$" + uv[it]->name;
                    if (s[it] == DA_I) at(&I, &bb, "init: " + n + " zaten başlatılmış (sonraki değişiklikler '" + n + " = ...' atamasıdır)");
                    else if (s[it] == DA_M) at(&I, &bb, "init: " + n + " belki zaten başlatılmış" + why(b, it, DA_I));
                    s[it] = DA_I;
                }
                if (I.op == Op::Ret)
                    for (size_t v = 0; v < nv; ++v)
                        if (s[v] == DA_M)
                            at(&I, &bb, "ret: $" + uv[v]->name + " belki başlatılmamış (ret'te kesin durumlu olmalı)" + why(b, v, DA_U));
            }
        }
    }

    // bb == nullptr: $değişken başlangıç komutu (henüz hiçbir %geçici yok)
    void inst(const Block *bbp, const Instruction &I, size_t i, const std::unordered_map<const Instruction *, size_t> &idx) {
        std::string on = opName(I.op);
        auto E = [&](const std::string &m) { at(&I, bbp, m); };
        for (auto *v : I.ops) {
            if (!v) { E(on + ": eksik operand"); return; }
            std::string why;
            if (v->isConstant() && !constOk(v, why)) E(on + ": " + why);
            if (v->vkind == ValueKind::Inst && !bbp) { E("$değişken başlangıcında %geçici kullanılamaz"); continue; }
            if (v->vkind == ValueKind::Inst) {
                const Block &bb = *bbp;
                auto *d = static_cast<const Instruction *>(v);
                if (d->parent != &bb)
                    E("%" + d->name + " blok '" + d->parent->name + "' içinde tanımlı; blok '" + bb.name +
                      "' içinde kullanılamaz (bloklar arası değerler $değişken ile taşınır)");
                else if (idx.at(d) >= i) E("%" + d->name + " tanımlanmadan önce kullanılıyor");
            }
            if (v->vkind == ValueKind::ConstStr) E(on + ": string literal sadece $değişken başlangıcında; string_const kullanın");
        }
        if (I.dest) {
            if (I.type->isVoid()) E(on + " değer üretmiyor, $" + I.dest->name + " değişkenine atanamaz");
            else if (I.dest->type != I.type) E("$" + I.dest->name + " tipi " + I.dest->type->str() + ", atanan değer " + I.type->str());
        }
        auto opT = [&](size_t k, const Type *t, const char *what) {
            if (k < I.ops.size() && I.ops[k]->type != t)
                E(on + ": " + what + " tipi " + I.ops[k]->type->str() + ", beklenen " + t->str());
        };
        auto need = [&](bool ok, const std::string &m) { if (!ok) E(on + ": " + m); };
        Type *T = I.aux;

        switch (I.op) {
        case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Rem:
            need(T->isNumeric(), T->str() + " ile aritmetik yapılamaz");
            opT(0, T, "operand"); opT(1, T, "operand");
            break;
        case Op::Neg:
            need((T->isInt() && T->isSigned) || T->isFloat(), "neg işaretli tamsayı veya float ister");
            opT(0, T, "operand");
            break;
        case Op::AddWrap: case Op::SubWrap: case Op::MulWrap:
            need(T->isInt(), "taşmalı aritmetik sadece tamsayılarda");
            opT(0, T, "operand"); opT(1, T, "operand");
            break;
        case Op::And: case Op::Or: case Op::Xor:
            need(T->isInt() || T->isBool(), "bit işlemleri tamsayı veya bool ister");
            opT(0, T, "operand"); opT(1, T, "operand");
            break;
        case Op::Not:
            need(T->isInt() || T->isBool(), "not tamsayı veya bool ister");
            opT(0, T, "operand");
            break;
        case Op::Shl: case Op::Shr:
            need(T->isInt(), "kaydırma tamsayı ister");
            opT(0, T, "operand"); opT(1, T, "kaydırma miktarı");
            break;
        case Op::Eq: case Op::Ne:
            need(T->isNumeric() || T->isBool() || T->isObj() || T->isArray() || T->isOpt() || T->isFn(),
                 T->isString() ? "string içerik karşılaştırması string_eq ile yapılır" : T->str() + " eşitlikle karşılaştırılamaz");
            opT(0, T, "operand"); opT(1, T, "operand");
            break;
        case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge:
            need(T->isNumeric(), T->str() + " sıralamayla karşılaştırılamaz");
            opT(0, T, "operand"); opT(1, T, "operand");
            break;
        case Op::Conv:
            opT(0, T, "kaynak");
            need((T->isNumeric() || T->isBool()) && I.type->isNumeric(),
                 T->str() + " -> " + I.type->str() + " dönüşümü yok (bool'a dönüşüm için ne 0 kullanın)");
            break;
        case Op::Copy:
            opT(0, T, "değer");
            need(I.dest != nullptr, "copy sonucu bir $değişkene yazılmalı");
            break;
        case Op::Select:
            opT(0, tc_.boolTy(), "koşul"); opT(1, T, "değer"); opT(2, T, "değer");
            break;
        case Op::StructNew: case Op::ObjNew: {
            bool obj = I.op == Op::ObjNew;
            if (!T->def || T->def->isObj != obj) { E(on + ": " + T->str() + (obj ? " bir obj değil" : " bir struct değil")); break; }
            std::vector<int> count(T->def->fields.size(), 0);
            for (size_t k = 0; k < I.fieldOrder.size(); ++k) {
                int fi = I.fieldOrder[k];
                if (fi < 0) continue;
                if (++count[fi] > 1) E(on + ": alan '" + T->def->fields[fi].name + "' iki kez verildi");
                opT(k, T->def->fields[fi].type, ("alan '" + T->def->fields[fi].name + "'").c_str());
            }
            for (size_t k = 0; k < count.size(); ++k)
                if (!count[k]) E(on + ": alan '" + T->def->fields[k].name + "' verilmedi (başlatılmamış alan olamaz)");
            break;
        }
        case Op::FieldGet: case Op::FieldSet:
            if (!T->def) { E(on + ": " + T->str() + " alanı olan bir tip değil"); break; }
            opT(0, T, "hedef");
            if (I.op == Op::FieldSet) {
                if (!T->def->isObj && (I.ops.empty() || I.ops[0]->vkind != ValueKind::Var))
                    E("field_set: struct bir değer tipidir; sadece $değişkendeki struct değiştirilebilir");
                opT(1, T->def->fields[I.field].type, "değer");
            }
            break;
        case Op::StringLen: opT(0, tc_.stringTy(), "operand"); break;
        case Op::StringConcat: case Op::StringEq: opT(0, tc_.stringTy(), "operand"); opT(1, tc_.stringTy(), "operand"); break;
        case Op::StringGet: opT(0, tc_.stringTy(), "string"); opT(1, tc_.i64(), "indeks"); break;
        case Op::ArrayNew: {
            std::string why;
            need(typeOk(T, why), why);
            opT(0, tc_.i64(), "kapasite");
            break;
        }
        case Op::ArrayNewZero: {
            std::string why;
            need(typeOk(T, why), why);
            need(T->zeroable(), T->str() + " elemanı sıfır değeriyle geçerli değil (null olamayan referans içeriyor): array_new + array_push kullanın; "
                                "sıfırlı dizi sadece sayı/bool, ilkel alanlı struct ve opt<T> elemanlarında olur");
            opT(0, tc_.i64(), "uzunluk");
            break;
        }
        case Op::ArrayLen: opT(0, tc_.arrayTy(T), "dizi"); break;
        case Op::ArrayGet: opT(0, tc_.arrayTy(T), "dizi"); opT(1, tc_.i64(), "indeks"); break;
        case Op::ArraySet: opT(0, tc_.arrayTy(T), "dizi"); opT(1, tc_.i64(), "indeks"); opT(2, T, "değer"); break;
        case Op::ArrayPush: opT(0, tc_.arrayTy(T), "dizi"); opT(1, T, "değer"); break;
        case Op::OptNone: case Op::OptSome: case Op::OptIs: case Op::OptUnwrap: {
            need(T->isRef(), "opt sadece obj, string veya array sarar");
            if (I.op == Op::OptSome) opT(0, T, "değer");
            if (I.op == Op::OptIs || I.op == Op::OptUnwrap) opT(0, tc_.optTy(T), "operand");
            break;
        }
        case Op::Retain: case Op::Release:
            opT(0, T, "operand");
            need(T->hasRefs(), T->str() + " referans içermiyor; " + on + "'in etkisi yok");
            break;
        case Op::Init: {
            auto *x = I.ops.empty() ? nullptr : I.ops[0];
            if (!x || x->vkind != ValueKind::Var) { E("init: hedef bir $değişken olmalı"); break; }
            if (!static_cast<const Var *>(x)->uninit) E("init: $" + x->name + " 'uninit' bildirilmemiş; başlangıç değeri zaten var");
            opT(0, T, "hedef");
            opT(1, T, "değer");
            break;
        }
        case Op::FnRef:
            need(I.callee && !I.callee->isExtern ? true : I.callee != nullptr, "fonksiyon yok");
            if (I.callee && const_cast<Function *>(I.callee)->fnType() != I.type)
                E("fn_ref: @" + I.callee->name + " tipi " + const_cast<Function *>(I.callee)->fnType()->str());
            break;
        case Op::Call:
            if (I.ops.size() != I.callee->params.size())
                E("@" + I.callee->name + " " + std::to_string(I.callee->params.size()) + " argüman bekliyor, " +
                  std::to_string(I.ops.size()) + " verildi");
            else
                for (size_t k = 0; k < I.ops.size(); ++k) opT(k, I.callee->params[k]->type, "argüman");
            if (I.type != I.callee->retType) E("call: @" + I.callee->name + " dönüş tipi " + I.callee->retType->str());
            break;
        case Op::CallIndirect: {
            auto *ft = I.ops.empty() ? nullptr : I.ops[0]->type;
            if (!ft || !ft->isFn()) { E("call: çağrılan değer bir fonksiyon pointer'ı değil"); break; }
            if (I.ops.size() - 1 != ft->params.size()) E("call: argüman sayısı fonksiyon tipiyle uyuşmuyor");
            else
                for (size_t k = 1; k < I.ops.size(); ++k) opT(k, ft->params[k - 1], "argüman");
            if (I.type != ft->elem) E("call: dönüş tipi " + ft->elem->str());
            break;
        }
        case Op::Ret:
            if (f_->retType->isVoid() ? !I.ops.empty() : I.ops.size() != 1) E("ret: fonksiyon " + f_->retType->str() + " döndürüyor");
            else if (!I.ops.empty()) opT(0, f_->retType, "dönüş değeri");
            break;
        case Op::CondBr: opT(0, tc_.boolTy(), "koşul"); break;
        default: break;
        }
    }
};

} // namespace

std::vector<std::string> verify(const Module &m) { return Verifier(m).run(); }

} // namespace saqut::hir

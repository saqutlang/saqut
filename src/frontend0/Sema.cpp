// Anlam çözümleme: isim çözümü, tip denetimi, T? daraltma (flow-sensitive), erişilemeyen kod / eksik return.
#include "frontend0/Fe0.h"

#include <algorithm>
#include <functional>

namespace saqut::fe0 {

// ------------------------------------------------------------------ TypeTable
Ty *TypeTable::mk(K k, std::string n) {
    pool_.emplace_back();
    pool_.back().k = k;
    pool_.back().name = std::move(n);
    return &pool_.back();
}
TypeTable::TypeTable() {
    void_ = mk(K::Void, "void");
    int_ = mk(K::Int, "int");
    float_ = mk(K::Float, "float");
    bool_ = mk(K::Bool, "bool");
    byte_ = mk(K::Byte, "byte");
    string_ = mk(K::String, "string");
    null_ = mk(K::Null, "null");
}
Ty *TypeTable::array(Ty *e) {
    auto it = arrays_.find(e);
    if (it != arrays_.end()) return it->second;
    auto *t = mk(K::Array, e->name + "[]");
    t->elem = e;
    return arrays_[e] = t;
}
Ty *TypeTable::opt(Ty *e) {
    auto it = opts_.find(e);
    if (it != opts_.end()) return it->second;
    auto *t = mk(K::Opt, e->name + "?");
    t->elem = e;
    return opts_[e] = t;
}
Ty *TypeTable::named(TypeInfo *ti) {
    if (!ti->ty) {
        ti->ty = mk(ti->isClass ? K::Class : K::Struct, ti->name);
        ti->ty->ti = ti;
    }
    return ti->ty;
}
Ty *TypeTable::builtinByName(const std::string &n) const {
    if (n == "int") return int_;
    if (n == "float") return float_;
    if (n == "bool") return bool_;
    if (n == "byte") return byte_;
    if (n == "string") return string_;
    if (n == "void") return void_;
    return nullptr;
}

bool isReservedName(const std::string &n) {
    static const char *r[] = {"int", "float", "bool", "byte", "string", "void", "print", "println", "toString", "push"};
    for (auto *x : r)
        if (n == x) return true;
    return false;
}

namespace {

using NS = std::set<Sym *>;
struct Nar {
    std::vector<Sym *> t, f;
};

NS unite(const NS &a, const std::vector<Sym *> &b) {
    NS r = a;
    r.insert(b.begin(), b.end());
    return r;
}
NS intersect(const NS &a, const NS &b) {
    NS r;
    for (auto *x : a)
        if (b.count(x)) r.insert(x);
    return r;
}
std::vector<Sym *> vunion(const std::vector<Sym *> &a, const std::vector<Sym *> &b) {
    auto r = a;
    for (auto *x : b)
        if (std::find(r.begin(), r.end(), x) == r.end()) r.push_back(x);
    return r;
}
std::vector<Sym *> vinter(const std::vector<Sym *> &a, const std::vector<Sym *> &b) {
    std::vector<Sym *> r;
    for (auto *x : a)
        if (std::find(b.begin(), b.end(), x) != b.end()) r.push_back(x);
    return r;
}

struct Sema {
    Program &P;
    TypeTable &tt;
    explicit Sema(Program &p) : P(p), tt(p.tt) {}

    FuncInfo *fn = nullptr;
    std::vector<std::map<std::string, Sym *>> scopes;
    int loopDepth = 0;
    std::vector<bool> loopBreaks;

    // ---------------------------------------------------------- tipler
    Ty *resolve(const TypeExpr &te, bool allowVoid = false) {
        Ty *base = tt.builtinByName(te.base);
        if (!base) {
            TypeInfo *ti = P.findType(te.base);
            if (!ti) fail(te.pos, "tanımsız tip '" + te.base + "'");
            base = tt.named(ti);
        }
        if (base->k == K::Void) {
            if (!allowVoid || !te.suffix.empty()) fail(te.pos, "'void' burada kullanılamaz");
            return base;
        }
        Ty *t = base;
        for (char c : te.suffix) {
            if (c == '[') t = tt.array(t);
            else {
                if (t->k == K::Opt) fail(te.pos, "'" + t->name + "?' geçersiz: T?? yok");
                if (t->k != K::Class && t->k != K::String && t->k != K::Array)
                    fail(te.pos, "'" + t->name + "?' geçersiz: ? yalnızca class, string ve dizi tiplerine uygulanır");
                t = tt.opt(t);
            }
        }
        return t;
    }

    static bool assignable(Ty *from, Ty *to) {
        if (from == to) return true;
        if (to->k == K::Opt && (from->k == K::Null || from == to->elem)) return true;
        return false;
    }
    std::string why(Ty *from, Ty *to) {
        std::string m = "'" + from->name + "' tipi '" + to->name + "' tipine atanamaz";
        if (from->k == K::Null) m = "null yalnızca T? tiplerine atanabilir ('" + to->name + "' null olamaz)";
        else if (from->k == K::Opt && from->elem == to)
            m = "'" + from->name + "' değeri '" + to->name + "' olarak kullanılamaz: önce 'if (x != null)' ile denetleyin";
        else m += " (örtük dönüşüm yok)";
        return m;
    }

    // ---------------------------------------------------------- bildirimler
    void declareTypes() {
        for (size_t i = 0; i < P.types.size(); ++i) {
            auto &t = P.types[i];
            if (isReservedName(t.name)) fail(t.pos, "'" + t.name + "' ayrılmış bir ad");
            for (size_t j = 0; j < i; ++j)
                if (P.types[j].name == t.name) fail(t.pos, "tip '" + t.name + "' iki kez tanımlandı");
            tt.named(&t);
        }
        for (auto &t : P.types) {
            for (auto &d : t.decls) {
                if (t.fieldIndex(d.name) >= 0) fail(d.pos, "alan '" + t.name + "." + d.name + "' iki kez tanımlandı");
                Ty *ft = resolve(d.te);
                if (!t.isClass && isRef(ft))
                    fail(d.pos, "struct '" + t.name + "' alanı '" + d.name + "' referans tipinde ('" + ft->name +
                                    "') olamaz: struct yalnızca sayısal/bool/byte ve struct alanları taşır");
                t.fields.push_back({d.name, ft, d.pos});
            }
        }
        // değer struct'ı kendini içeremez
        for (auto &t : P.types) {
            if (t.isClass) continue;
            std::function<bool(TypeInfo *, int)> cyc = [&](TypeInfo *x, int depth) {
                if (depth > 64) return true;
                for (auto &f : x->fields)
                    if (f.ty->k == K::Struct && (f.ty->ti == &t || cyc(f.ty->ti, depth + 1))) return true;
                return false;
            };
            if (cyc(&t, 0)) fail(t.pos, "struct '" + t.name + "' kendini değer olarak içeriyor (sonsuz boyut)");
        }
    }

    void declareFuncs() {
        for (size_t fi = 0; fi < P.funcs.size(); ++fi) {
            auto &f = P.funcs[fi];
            if (isReservedName(f.name)) fail(f.pos, "'" + f.name + "' yerleşik/ayrılmış bir ad");
            if (P.findType(f.name)) fail(f.pos, "'" + f.name + "' bir tip adı, fonksiyon adı olamaz");
            for (size_t gi = 0; gi < fi; ++gi)
                if (P.funcs[gi].name == f.name) fail(f.pos, "fonksiyon '" + f.name + "' iki kez tanımlandı (aşırı yükleme yok)");
            f.ret = resolve(f.retTexpr, true);
            std::set<std::string> seen;
            for (size_t i = 0; i < f.paramDecls.size(); ++i) {
                auto &[te, n] = f.paramDecls[i];
                Ty *pt = resolve(te);
                if (isReservedName(n) || P.findFunc(n) || P.findType(n)) fail(f.paramPos[i], "parametre adı '" + n + "' bir fonksiyon/tip/yerleşik adıyla çakışıyor");
                if (!seen.insert(n).second) fail(f.paramPos[i], "parametre '" + n + "' iki kez tanımlandı");
                P.syms.emplace_back();
                Sym &s = P.syms.back();
                s.name = n; s.ty = pt; s.isParam = true; s.paramIdx = (unsigned)i; s.pos = f.paramPos[i];
                f.params.push_back(&s);
            }
            if (f.name == "main") {
                f.isMain = true;
                if (f.ret->k != K::Void || f.params.size() != 1 || f.params[0]->ty != tt.array(tt.string_))
                    fail(f.pos, "giriş noktası 'void main(string[] args)' olmalı");
            }
        }
        if (!P.findFunc("main")) fail({1, 1}, "giriş noktası yok: 'void main(string[] args)' tanımlayın");
    }

    // ---------------------------------------------------------- kapsam
    Sym *lookup(const std::string &n) {
        for (size_t i = scopes.size(); i-- > 0;) {
            auto it = scopes[i].find(n);
            if (it != scopes[i].end()) return it->second;
        }
        return nullptr;
    }
    Sym *declare(const std::string &n, Ty *ty, Pos pos) {
        if (isReservedName(n) || P.findFunc(n) || P.findType(n))
            fail(pos, "değişken adı '" + n + "' bir fonksiyon/tip/yerleşik adıyla çakışıyor");
        if (Sym *o = lookup(n))
            fail(pos, "'" + n + "' zaten tanımlı (" + std::to_string(o->pos.line) + ":" + std::to_string(o->pos.col) + "); gölgeleme yasak");
        P.syms.emplace_back();
        Sym &s = P.syms.back();
        s.name = n; s.ty = ty; s.pos = pos;
        scopes.back()[n] = &s;
        return &s;
    }

    // ---------------------------------------------------------- ifadeler
    static bool isNullLit(Expr *e) { return e->k == EK::NullLit; }

    Nar check(Expr *e, const NS &in) {
        Nar res;
        switch (e->k) {
        case EK::IntLit:
            if (e->iv > (((unsigned __int128)1) << 63) - 1) fail(e->pos, "tamsayı sabiti int aralığına sığmıyor");
            e->ty = tt.int_;
            break;
        case EK::FloatLit: e->ty = tt.float_; break;
        case EK::BoolLit: e->ty = tt.bool_; break;
        case EK::StrLit: e->ty = tt.string_; break;
        case EK::NullLit: e->ty = tt.null_; break;
        case EK::Name: nameExpr(e, in, true); break;
        case EK::Unary: {
            Expr *x = e->args[0];
            if (e->op == T::Minus && x->k == EK::IntLit && x->iv == (((unsigned __int128)1) << 63)) { x->ty = tt.int_; e->ty = tt.int_; break; }
            Nar a = check(x, in);
            if (e->op == T::Bang) {
                if (x->ty->k != K::Bool) fail(e->pos, "'!' yalnızca bool üzerinde kullanılır, '" + x->ty->name + "' verildi");
                e->ty = tt.bool_;
                res.t = a.f;
                res.f = a.t;
            } else {
                if (x->ty->k != K::Int && x->ty->k != K::Float) fail(e->pos, "tekli '-' yalnızca int veya float üzerinde kullanılır, '" + x->ty->name + "' verildi");
                e->ty = x->ty;
            }
            break;
        }
        case EK::Binary: res = binary(e, in); break;
        case EK::Call: call(e, in); break;
        case EK::Cast: cast(e, in); break;
        case EK::Field: field(e, in); break;
        case EK::Index: {
            Expr *b = e->args[0], *i = e->args[1];
            check(b, in);
            check(i, in);
            if (i->ty->k != K::Int) fail(i->pos, "indeks int olmalı, '" + i->ty->name + "' verildi");
            if (b->ty->k == K::Array) e->ty = b->ty->elem;
            else if (b->ty->k == K::String) e->ty = tt.byte_;
            else if (b->ty->k == K::Opt) fail(b->pos, optUse(b));
            else fail(e->pos, "'" + b->ty->name + "' indekslenemez");
            break;
        }
        case EK::New: newObj(e, in); break;
        case EK::NewArray: {
            Ty *et = resolve(e->texpr);
            Expr *n = e->args[0];
            check(n, in);
            if (n->ty->k != K::Int) fail(n->pos, "dizi boyutu int olmalı, '" + n->ty->name + "' verildi");
            bool zeroOk = et->k == K::Int || et->k == K::Float || et->k == K::Bool || et->k == K::Byte || et->k == K::Struct || et->k == K::Opt;
            if (!zeroOk && !(n->k == EK::IntLit && n->iv == 0))
                fail(e->pos, "null olamayan '" + et->name + "' tipinde n elemanlı dizi oluşturulamaz; '" + et->name +
                                 "?[n]' veya boş dizi + push kullanın");
            e->ty = tt.array(et);
            break;
        }
        }
        for (auto *c : e->args) {
            e->hasCall |= c->hasCall;
            e->hasBranch |= c->hasBranch;
        }
        if (e->k == EK::Call && e->fn) e->hasCall = true;
        if (e->k == EK::Binary && (e->op == T::AndAnd || e->op == T::OrOr)) e->hasBranch = true;
        return res;
    }

    std::string optUse(Expr *b) {
        return "'" + b->ty->name + "' tipindeki değer null olabilir: önce 'if (x != null)' ile denetleyin" +
               (b->k == EK::Name ? "" : " (daraltma yalnızca yerel değişkenlerde çalışır; değeri bir değişkene kopyalayın)");
    }

    // narrow=false: bildirilen (T?) tipiyle oku (atama hedefi, == null)
    void nameExpr(Expr *e, const NS &in, bool narrow) {
        Sym *s = lookup(e->sv);
        if (!s) {
            if (P.findFunc(e->sv)) fail(e->pos, "'" + e->sv + "' bir fonksiyon; değer olarak kullanılamaz (çağrı için '" + e->sv + "(...)')");
            fail(e->pos, "tanımsız değişken '" + e->sv + "'");
        }
        e->sym = s;
        e->ty = s->ty;
        if (narrow && s->ty->k == K::Opt && in.count(s)) {
            e->unwrap = true;
            e->ty = s->ty->elem;
        }
    }

    Nar binary(Expr *e, const NS &in) {
        Nar res;
        Expr *l = e->args[0], *r = e->args[1];
        T op = e->op;
        if (op == T::AndAnd || op == T::OrOr) {
            Nar a = check(l, in);
            if (l->ty->k != K::Bool) fail(l->pos, std::string(op == T::AndAnd ? "'&&'" : "'||'") + " bool ister, '" + l->ty->name + "' verildi");
            Nar b = check(r, unite(in, op == T::AndAnd ? a.t : a.f));
            if (r->ty->k != K::Bool) fail(r->pos, std::string(op == T::AndAnd ? "'&&'" : "'||'") + " bool ister, '" + r->ty->name + "' verildi");
            e->ty = tt.bool_;
            if (op == T::AndAnd) { res.t = vunion(a.t, b.t); res.f = vinter(a.f, b.f); }
            else { res.t = vinter(a.t, b.t); res.f = vunion(a.f, b.f); }
            return res;
        }
        bool isEq = op == T::Eq || op == T::Ne;
        if (isEq && (isNullLit(l) || isNullLit(r))) { // x == null / x != null
            Expr *x = isNullLit(l) ? r : l;
            Expr *nl = isNullLit(l) ? l : r;
            nl->ty = tt.null_;
            if (x->k == EK::Name) nameExpr(x, in, false); else check(x, in);
            if (x->ty->k != K::Opt) fail(e->pos, "null ile karşılaştırma yalnızca T? tiplerinde anlamlı: '" + x->ty->name + "' null olamaz");
            e->ty = tt.bool_;
            if (x->k == EK::Name) {
                if (op == T::Ne) res.t.push_back(x->sym); else res.f.push_back(x->sym);
            }
            return res;
        }
        check(l, in);
        check(r, in);
        auto opS = [&] {
            switch (op) {
            case T::Plus: return "+"; case T::Minus: return "-"; case T::Star: return "*"; case T::Slash: return "/"; case T::Percent: return "%";
            case T::Eq: return "=="; case T::Ne: return "!="; case T::Lt: return "<"; case T::Le: return "<="; case T::Gt: return ">"; default: return ">=";
            }
        };
        if (l->ty->k == K::Opt) fail(l->pos, optUse(l));
        if (r->ty->k == K::Opt) fail(r->pos, optUse(r));
        if (l->ty != r->ty)
            fail(e->pos, std::string("'") + opS() + "' işleci '" + l->ty->name + "' ve '" + r->ty->name +
                             "' tiplerine uygulanamaz (örtük dönüşüm yok; int(...), float(...), byte(...), toString(...) kullanın)");
        Ty *t = l->ty;
        switch (op) {
        case T::Plus:
            if (!isNum(t) && t->k != K::String) fail(e->pos, "'+' '" + t->name + "' üzerinde tanımlı değil");
            e->ty = t;
            break;
        case T::Minus: case T::Star: case T::Slash: case T::Percent:
            if (!isNum(t)) fail(e->pos, std::string("'") + opS() + "' '" + t->name + "' üzerinde tanımlı değil");
            e->ty = t;
            break;
        case T::Lt: case T::Le: case T::Gt: case T::Ge:
            if (!isNum(t)) fail(e->pos, std::string("'") + opS() + "' '" + t->name + "' üzerinde tanımlı değil");
            e->ty = tt.bool_;
            break;
        default: // == !=
            if (!isNum(t) && t->k != K::Bool && t->k != K::String)
                fail(e->pos, std::string("'") + opS() + "' '" + t->name + "' üzerinde tanımlı değil (class/dizi/struct için yalnızca '== null')");
            e->ty = tt.bool_;
        }
        return res;
    }

    void cast(Expr *e, const NS &in) {
        if (e->args.size() != 1) fail(e->pos, "'" + e->sv + "(x)' tek argüman ister");
        Expr *x = e->args[0];
        check(x, in);
        K k = x->ty->k;
        if (e->sv == "int") {
            if (k != K::Int && k != K::Float && k != K::Byte) fail(x->pos, "int(...) int, float veya byte alır, '" + x->ty->name + "' verildi");
            e->ty = tt.int_;
            e->builtin = B_CAST_INT;
        } else if (e->sv == "float") {
            if (k != K::Int && k != K::Float) fail(x->pos, "float(...) int veya float alır, '" + x->ty->name + "' verildi");
            e->ty = tt.float_;
            e->builtin = B_CAST_FLOAT;
        } else {
            if (k != K::Int && k != K::Byte) fail(x->pos, "byte(...) int veya byte alır, '" + x->ty->name + "' verildi");
            e->ty = tt.byte_;
            e->builtin = B_CAST_BYTE;
        }
    }

    void argCount(Expr *e, size_t n) {
        if (e->args.size() != n)
            fail(e->pos, "'" + e->sv + "' " + std::to_string(n) + " argüman bekliyor, " + std::to_string(e->args.size()) + " verildi");
    }

    void call(Expr *e, const NS &in) {
        const std::string &n = e->sv;
        for (auto *a : e->args) check(a, in);
        auto needArg = [&](size_t i, Ty *t) {
            if (!assignable(e->args[i]->ty, t))
                fail(e->args[i]->pos, "'" + n + "' " + std::to_string(i + 1) + ". argüman: " + why(e->args[i]->ty, t));
        };
        if (n == "print" || n == "println") {
            argCount(e, 1);
            needArg(0, tt.string_);
            e->builtin = n == "print" ? B_PRINT : B_PRINTLN;
            e->ty = tt.void_;
        } else if (n == "toString") {
            argCount(e, 1);
            K k = e->args[0]->ty->k;
            if (k != K::Int && k != K::Float && k != K::Bool) fail(e->args[0]->pos, "toString int, float veya bool alır, '" + e->args[0]->ty->name + "' verildi");
            e->builtin = B_TOSTRING;
            e->ty = tt.string_;
        } else if (n == "push") {
            argCount(e, 2);
            if (e->args[0]->ty->k != K::Array) fail(e->args[0]->pos, "push ilk argüman olarak dizi ister, '" + e->args[0]->ty->name + "' verildi");
            needArg(1, e->args[0]->ty->elem);
            e->builtin = B_PUSH;
            e->ty = tt.void_;
        } else {
            FuncInfo *f = P.findFunc(n);
            if (!f) fail(e->pos, "tanımsız fonksiyon '" + n + "'");
            if (f->isMain) fail(e->pos, "main çağrılamaz");
            argCount(e, f->params.size());
            for (size_t i = 0; i < f->params.size(); ++i)
                if (!assignable(e->args[i]->ty, f->params[i]->ty))
                    fail(e->args[i]->pos, "'" + n + "' " + std::to_string(i + 1) + ". argüman: " + why(e->args[i]->ty, f->params[i]->ty));
            e->fn = f;
            e->ty = f->ret;
        }
    }

    void field(Expr *e, const NS &in) {
        Expr *b = e->args[0];
        check(b, in);
        Ty *bt = b->ty;
        if (e->sv == "len" && (bt->k == K::String || bt->k == K::Array)) { e->isLen = true; e->ty = tt.int_; return; }
        if (bt->k == K::Opt) fail(b->pos, optUse(b));
        if (bt->k != K::Struct && bt->k != K::Class) fail(e->pos, "'" + bt->name + "' tipinin alanı yok ('" + e->sv + "')");
        int fi = bt->ti->fieldIndex(e->sv);
        if (fi < 0) fail(e->pos, "'" + bt->name + "' tipinde '" + e->sv + "' alanı yok");
        e->fieldIdx = fi;
        e->ty = bt->ti->fields[fi].ty;
    }

    void newObj(Expr *e, const NS &in) {
        TypeInfo *ti = P.findType(e->sv);
        if (!ti) fail(e->pos, "tanımsız tip '" + e->sv + "'");
        e->ti = ti;
        std::set<std::string> seen;
        for (size_t i = 0; i < e->args.size(); ++i) {
            int fi = ti->fieldIndex(e->fnames[i]);
            if (fi < 0) fail(e->fpos[i], "'" + ti->name + "' tipinde '" + e->fnames[i] + "' alanı yok");
            if (!seen.insert(e->fnames[i]).second) fail(e->fpos[i], "alan '" + e->fnames[i] + "' iki kez verildi");
            check(e->args[i], in);
            if (!assignable(e->args[i]->ty, ti->fields[fi].ty))
                fail(e->args[i]->pos, "alan '" + ti->name + "." + e->fnames[i] + "': " + why(e->args[i]->ty, ti->fields[fi].ty));
        }
        for (auto &f : ti->fields)
            if (!seen.count(f.name)) fail(e->pos, "'" + ti->name + "' için alan '" + f.name + "' verilmedi (başlatılmamış alan olamaz)");
        e->ty = tt.named(ti);
    }

    // ---------------------------------------------------------- deyimler
    static void assignedNames(const std::vector<Stmt *> &v, std::set<std::string> &out) {
        for (auto *s : v) assignedNames(s, out);
    }
    static void assignedNames(Stmt *s, std::set<std::string> &out) {
        if (!s) return;
        if (s->k == SK::Assign && s->lhs->k == EK::Name) out.insert(s->lhs->sv);
        assignedNames(s->init, out);
        assignedNames(s->step, out);
        assignedNames(s->body, out);
        assignedNames(s->elseBody, out);
    }
    static NS without(const NS &ns, const std::set<std::string> &names) {
        NS r;
        for (auto *s : ns)
            if (!names.count(s->name)) r.insert(s);
        return r;
    }

    bool lvalueOk(Expr *e) {
        switch (e->k) {
        case EK::Name: return true;
        case EK::Field: {
            if (e->isLen) return false;
            Expr *b = e->args[0];
            if (b->ty->k == K::Class) return true;
            return b->ty->k == K::Struct && lvalueOk(b);
        }
        case EK::Index: return e->args[0]->ty->k == K::Array;
        default: return false;
        }
    }

    bool checkBlock(std::vector<Stmt *> &v, NS &ns) {
        scopes.emplace_back();
        bool term = false;
        for (auto *s : v) {
            if (term) fail(s->pos, "erişilemeyen kod (önceki deyim her yolda çıkıyor)");
            term = checkStmt(s, ns);
        }
        scopes.pop_back();
        return term;
    }

    bool isTrueLit(Expr *e) { return !e || (e->k == EK::BoolLit && e->bv); }

    bool checkStmt(Stmt *s, NS &ns) {
        switch (s->k) {
        case SK::VarDecl: {
            Ty *t = resolve(s->texpr);
            check(s->e, ns);
            if (!assignable(s->e->ty, t)) fail(s->e->pos, "'" + s->name + "' başlangıcı: " + why(s->e->ty, t));
            s->sym = declare(s->name, t, s->pos);
            if (t->k == K::Opt && s->e->ty->k != K::Null && s->e->ty->k != K::Opt) ns.insert(s->sym);
            return false;
        }
        case SK::Assign: {
            Expr *l = s->lhs;
            if (l->k == EK::Name) {
                nameExpr(l, ns, false);
                if (l->sym->isParam) fail(l->pos, "parametre '" + l->sv + "' atanamaz (parametreler değişmez; yerel kopya kullanın)");
            } else check(l, ns);
            if (!lvalueOk(l)) fail(l->pos, l->k == EK::Field && l->isLen ? "'len' salt okunur" : "atama hedefi geçersiz");
            check(s->e, ns);
            if (!assignable(s->e->ty, l->ty)) fail(s->e->pos, why(s->e->ty, l->ty));
            if (l->k == EK::Name && l->sym->ty->k == K::Opt) {
                if (s->e->ty->k != K::Null && s->e->ty->k != K::Opt) ns.insert(l->sym); else ns.erase(l->sym);
            }
            return false;
        }
        case SK::ExprStmt: {
            if (s->e->k != EK::Call) fail(s->e->pos, "yalnızca fonksiyon çağrısı deyim olabilir");
            check(s->e, ns);
            return false;
        }
        case SK::Block: return checkBlock(s->body, ns);
        case SK::If: {
            Nar c = check(s->e, ns);
            if (s->e->ty->k != K::Bool) fail(s->e->pos, "if koşulu bool olmalı, '" + s->e->ty->name + "' verildi (int → bool örtük dönüşümü yok)");
            NS tns = unite(ns, c.t), ens = unite(ns, c.f);
            bool tt_ = checkBlock(s->body, tns);
            bool et = false;
            if (s->hasElse) et = checkBlock(s->elseBody, ens);
            if (tt_ && s->hasElse && et) return true;
            if (tt_) ns = ens;
            else if (s->hasElse && et) ns = tns;
            else ns = intersect(tns, ens);
            return false;
        }
        case SK::While: {
            std::set<std::string> asg;
            assignedNames(s->body, asg);
            NS head = without(ns, asg);
            Nar c = check(s->e, head);
            if (s->e->ty->k != K::Bool) fail(s->e->pos, "while koşulu bool olmalı, '" + s->e->ty->name + "' verildi (int → bool örtük dönüşümü yok)");
            NS bns = unite(head, c.t);
            ++loopDepth;
            loopBreaks.push_back(false);
            checkBlock(s->body, bns);
            bool hadBreak = loopBreaks.back();
            loopBreaks.pop_back();
            --loopDepth;
            ns = head;
            s->loopTerminates = isTrueLit(s->e) && !hadBreak;
            return s->loopTerminates;
        }
        case SK::For: {
            scopes.emplace_back();
            if (s->init) checkStmt(s->init, ns);
            std::set<std::string> asg;
            assignedNames(s->body, asg);
            assignedNames(s->step, asg);
            NS head = without(ns, asg);
            NS bns = head;
            if (s->e) {
                Nar c = check(s->e, head);
                if (s->e->ty->k != K::Bool) fail(s->e->pos, "for koşulu bool olmalı, '" + s->e->ty->name + "' verildi");
                bns = unite(head, c.t);
            }
            ++loopDepth;
            loopBreaks.push_back(false);
            checkBlock(s->body, bns);
            bool hadBreak = loopBreaks.back();
            loopBreaks.pop_back();
            --loopDepth;
            if (s->step) { NS sn = head; checkStmt(s->step, sn); }
            scopes.pop_back();
            ns = head;
            s->loopTerminates = isTrueLit(s->e) && !hadBreak;
            return s->loopTerminates;
        }
        case SK::Break:
            if (!loopDepth) fail(s->pos, "'break' döngü dışında");
            loopBreaks.back() = true;
            return true;
        case SK::Continue:
            if (!loopDepth) fail(s->pos, "'continue' döngü dışında");
            return true;
        case SK::Return: {
            if (fn->ret->k == K::Void) {
                if (s->e) fail(s->e->pos, "void fonksiyon değer döndüremez");
            } else {
                if (!s->e) fail(s->pos, "'" + fn->name + "' '" + fn->ret->name + "' döndürmeli");
                check(s->e, ns);
                if (!assignable(s->e->ty, fn->ret)) fail(s->e->pos, "return: " + why(s->e->ty, fn->ret));
            }
            return true;
        }
        }
        return false;
    }

    void checkFuncs() {
        for (auto &f : P.funcs) {
            fn = &f;
            scopes.clear();
            scopes.emplace_back();
            for (auto *p : f.params) scopes.back()[p->name] = p;
            NS ns;
            bool term = checkBlock(f.body->body, ns);
            if (f.ret->k != K::Void && !term)
                fail(f.body->endPos, "'" + f.name + "' her yolda '" + f.ret->name + "' döndürmüyor (eksik return)");
        }
    }
};

} // namespace

void checkProgram(Program &P) {
    Sema s(P);
    s.declareTypes();
    s.declareFuncs();
    s.checkFuncs();
}

} // namespace saqut::fe0

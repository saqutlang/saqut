// HeavyIR üretimi + RC yerleştirme (docs/heavyir-lowering.md "Sahiplik sözleşmesi" birebir).
//
// RC modeli:
//  - Null olamayan referans yerel (string/class/dizi): `var T $x = uninit` + `init T $x, v` (kesin atama analizi denetler),
//    ama yalnızca fonksiyon gövdesinin en dış kapsamında; iç kapsamdaki (if/döngü/blok) yereller `opt<T>` slotudur
//    (null = sahip değil, doluysa +1 sahip) — `init` döngüde/dal birleşiminde BELKİ durumu yüzünden orada kullanılamaz.
//    T? yereller kaynakta zaten opt<T>'dir.
//  - İfade değerleri Val ile taşınır: Plain (RC'siz), Stable (yerel/param'dan ödünç), Volatile (alan/eleman okumasından
//    ödünç: sonraki bir çağrı nesneyi serbest bırakabilir), Owned (+1 sahipli geçici).
//  - Sahipli bir yere (yerel, alan, eleman, obj_new, push, return) yazan her yer asOwned() ile retain eder (taşır).
//  - Çağrı argümanları ödünç: Volatile olanlar çağrı süresince retain edilir, sahipli geçiciler çağrıdan sonra release edilir.
#include "frontend0/Fe0.h"

#include <cstdlib>
#include <functional>

namespace H = saqut::hir;

namespace saqut::fe0 {

namespace {

enum class Own { Plain, Stable, Volatile, Owned };
struct Val {
    Ty *t = nullptr;
    Own own = Own::Plain;
    H::Value *v = nullptr;   // %geçici / sabit / %param / $değişken
    H::Var *slot = nullptr;  // null olamayan referans: opt<T> slotu (okuma = opt_unwrap)
    bool imm = false;        // ölümsüz (string literal): retain/release gerekmez
};

struct Loc {
    enum Kind { Local, ObjField, ArrElem, StructPart } k = Local;
    Sym *sym = nullptr;
    Val base, idx;
    Ty *baseTy = nullptr;
    int field = -1;
    Ty *ty = nullptr;
    std::shared_ptr<Loc> parent;
};

struct Gen {
    Program &P;
    H::Module &M;
    H::TypeContext &TC;
    unsigned file = 1;
    // TEST AMAÇLI mutasyon anahtarı: FE0_MUTATE=N belirli bir RC kuralını bilerek bozar (docs/reports/frontend0.md
    // "RC kurallarının yakalanma yolları"). Normal derlemede 0.
    int mut = 0;
    explicit Gen(Program &p, H::Module &m) : P(p), M(m), TC(m.types) {
        if (const char *e = std::getenv("FE0_MUTATE")) mut = std::atoi(e);
    }

    // ---- fonksiyon durumu
    H::Function *F = nullptr;
    H::Block *cur = nullptr;
    Pos at;
    int tmpN = 0, blkN = 0;
    std::set<std::string> usedNames;
    std::map<std::pair<std::string, H::Type *>, std::vector<H::Var *>> pool;
    struct Scope { std::vector<Sym *> syms; };
    std::vector<Scope> scopes;
    struct Loop { H::Block *brk, *cont; size_t depth; };
    std::vector<Loop> loops;

    // ------------------------------------------------------------ tip eşlemesi
    H::Type *hty(Ty *t) {
        if (t->h) return t->h;
        switch (t->k) {
        case K::Void: t->h = TC.voidTy(); break;
        case K::Int: t->h = TC.i64(); break;
        case K::Float: t->h = TC.floatTy(64); break;
        case K::Bool: t->h = TC.boolTy(); break;
        case K::Byte: t->h = TC.intTy(8, false); break;
        case K::String: t->h = TC.stringTy(); break;
        case K::Struct: case K::Class: t->h = t->ti->def->type; break;
        case K::Array: t->h = TC.arrayTy(hty(t->elem)); break;
        case K::Opt: t->h = TC.optTy(hty(t->elem)); break;
        case K::Null: fail({0, 0}, "iç hata: null tipinin HeavyIR karşılığı yok");
        }
        return t->h;
    }
    H::Type *slotTy(Ty *t) { return t->k == K::Opt ? hty(t) : TC.optTy(hty(t)); }

    // ------------------------------------------------------------ komut üretimi
    H::Instruction *emit(H::Op op, H::Type *ty, H::Type *aux, std::vector<H::Value *> ops, H::Var *dest = nullptr) {
        auto I = std::make_unique<H::Instruction>(op, ty);
        I->aux = aux;
        I->ops = std::move(ops);
        I->dest = dest;
        I->loc = {file, (unsigned)at.line, (unsigned)at.col};
        I->parent = cur;
        if (!ty->isVoid() && !dest) I->name = "t" + std::to_string(++tmpN);
        auto *p = I.get();
        cur->insts.push_back(std::move(I));
        return p;
    }
    H::Value *ci(int64_t v) { return M.constInt(TC.i64(), (H::u128)(__int128)v); }
    H::Value *cb(bool v) { return M.constBool(v); }

    H::Block *newBlock(const std::string &base) { return F->addBlock(base + "." + std::to_string(++blkN)); }
    void jump(H::Block *b) {
        auto *I = emit(H::Op::Br, TC.voidTy(), nullptr, {});
        I->blocks = {b};
        cur = nullptr;
    }
    void condbr(H::Value *c, H::Block *t, H::Block *f) {
        auto *I = emit(H::Op::CondBr, TC.voidTy(), nullptr, {c});
        I->blocks = {t, f};
        cur = nullptr;
    }

    H::Value *zeroOf(Ty *t) {
        switch (t->k) {
        case K::Int: return ci(0);
        case K::Float: return M.constFloat(TC.floatTy(64), 0.0);
        case K::Bool: return cb(false);
        case K::Byte: return M.constInt(hty(t), 0);
        case K::Struct: return M.constZero(hty(t));
        default: return M.constNull(slotTy(t));
        }
    }

    // ------------------------------------------------------------ değişkenler
    H::Var *newVar(H::Type *t, const std::string &base, H::Value *init, bool artificial, const std::string &dbg) {
        std::string name = base;
        for (int k = 1; usedNames.count(name);) name = base + "_" + std::to_string(++k);
        usedNames.insert(name);
        auto *v = F->addVar(t, name, init);
        v->loc = F->loc; // başlangıç atamaları fonksiyon girişinde yapılır: bildirim satırına değil fonksiyon satırına bağlansın
        if (artificial) v->dbgArtificial = true;
        else if (dbg != name) v->dbgName = dbg;
        return v;
    }
    H::Var *tmpVar(H::Type *t, H::Value *init) { return newVar(t, "_t" + std::to_string(++tmpN), init, true, ""); }

    // Null olamayan referans yerel (string/class/dizi) → `var T $x = uninit` + `init`; T? ve ilkel yereller normal başlangıçlı.
    // Kesin atama analizi (verifier) `release`'i durum değiştirmeyen bir işlem sayar ve `init` yalnızca bir kez, yalnızca
    // kesin-başlatılmamışken geçerlidir; bu yüzden SADECE fonksiyon gövdesinin en dış kapsamında (iç içe if/döngü/blok
    // dışında) bildirilen yereller bu biçimi kullanabilir. İç kapsamlarda `init` döngüde ikinci turda (BELKİ) ya da
    // dallar birleşince `ret`'te (BELKİ) reddedilir; orada eski `opt<T>` slotu kalır (docs/reports/frontend1.md, soru 1).
    bool canLateInit(const Sym *s) const { return isRef(s->ty) && s->ty->k != K::Opt && scopes.size() == 1; }

    H::Var *declareLocal(Sym *s) {
        if (canLateInit(s)) {
            H::Var *v = newVar(hty(s->ty), s->name, nullptr, false, s->name);
            v->uninit = true;
            s->lateInit = true;
            s->var = v;
            scopes.back().syms.push_back(s);
            return v;
        }
        s->lateInit = false;
        H::Type *vt = isRef(s->ty) ? slotTy(s->ty) : hty(s->ty);
        auto &fl = pool[{s->name, vt}];
        H::Var *v;
        if (!fl.empty()) { v = fl.back(); fl.pop_back(); }
        else v = newVar(vt, s->name, zeroOf(s->ty), false, s->name);
        s->var = v;
        scopes.back().syms.push_back(s);
        return v;
    }

    void openScope() { scopes.emplace_back(); }
    // Bildirilmiş (kaynakta o noktaya kadar görülmüş) yerelleri bırak. Slotları null'lamaya gerek YOK: erken çıkışlar
    // yalnızca o ana kadar bildirilmiş yerelleri bırakır ve her bildirim slotu yeniden başlatır (docs/reports/frontend0.md §2.7).
    void releaseSyms(const std::vector<Sym *> &syms) {
        for (size_t i = syms.size(); i-- > 0;) {
            Sym *s = syms[i];
            if (!isRef(s->ty)) continue;
            emit(H::Op::Release, TC.voidTy(), s->var->type, {s->var});
        }
    }
    void closeScope() {
        if (cur && mut != 7) releaseSyms(scopes.back().syms);
        for (Sym *s : scopes.back().syms) {
            if (s->lateInit) continue; // uninit değişkenler yeniden kullanılamaz (init yalnızca bir kez)
            H::Type *vt = s->var->type;
            pool[{s->name, vt}].push_back(s->var);
        }
        scopes.pop_back();
    }
    // break/continue/return: scopes[from..) içindekileri bırak, scope'ları kapatma
    void releaseFrom(size_t from) {
        for (size_t i = scopes.size(); i-- > from;) releaseSyms(scopes[i].syms);
    }

    // ------------------------------------------------------------ RC ilkelleri
    H::Value *use(const Val &x) {
        if (x.slot) {
            if (x.t->k == K::Opt) return x.slot;
            return emit(H::Op::OptUnwrap, hty(x.t), hty(x.t), {x.slot});
        }
        return x.v;
    }
    void rc(H::Op op, const Val &x) {
        if (!isRef(x.t) || x.imm) return;
        H::Value *v = x.slot ? (H::Value *)x.slot : x.v;
        H::Type *ty = x.slot ? x.slot->type : hty(x.t);
        emit(op, TC.voidTy(), ty, {v});
    }
    Val asOwned(Val x) {
        if (x.own == Own::Owned || x.own == Own::Plain) return x;
        if (mut == 6 && x.own == Own::Stable) { x.own = Own::Owned; return x; }
        rc(H::Op::Retain, x);
        x.own = Own::Owned;
        return x;
    }
    void drop(const Val &x) {
        if (x.own == Own::Owned) rc(H::Op::Release, x);
    }
    Val plain(Ty *t, H::Value *v) { Val x; x.t = t; x.v = v; return x; }

    Val convertTo(Val x, Ty *to) {
        if (x.t == to) return x;
        if (to->k == K::Opt) {
            if (x.t->k == K::Null) {
                Val r;
                r.t = to;
                r.v = M.constNull(hty(to));
                return r;
            }
            if (x.slot) { // slot zaten opt<T>: aynen kullan
                Val r = x;
                r.t = to;
                r.v = x.slot;
                r.slot = nullptr;
                return r;
            }
            H::Value *inner = use(x);
            Val r = x;
            r.t = to;
            r.slot = nullptr;
            r.v = emit(H::Op::OptSome, hty(to), hty(x.t), {inner});
            return r;
        }
        return x;
    }

    // sahipli değeri (to'ya çevrilmiş) $slot'a yaz (eski değeri bırakmaz)
    void storeSlot(H::Var *slot, Ty *declTy, H::Value *vv) {
        if (declTy->k == K::Opt) emit(H::Op::Copy, slot->type, slot->type, {vv}, slot);
        else emit(H::Op::OptSome, slot->type, hty(declTy), {vv}, slot);
    }

    // soldan sağa operand değerlendirme: ödünç değerlerin ömrünü koru, blok bölen operandlardan önce spill et
    Val spill(Val x) {
        if (x.slot) return x;
        if (!x.v || x.v->vkind != H::ValueKind::Inst) return x;
        if (isRef(x.t)) {
            H::Var *slot = tmpVar(slotTy(x.t), M.constNull(slotTy(x.t)));
            if (x.t->k == K::Opt) {
                emit(H::Op::Copy, slot->type, slot->type, {x.v}, slot);
                x.v = slot;
            } else {
                emit(H::Op::OptSome, slot->type, hty(x.t), {x.v}, slot);
                x.v = nullptr;
                x.slot = slot;
            }
            return x;
        }
        H::Var *v = tmpVar(x.v->type, zeroOf(x.t));
        emit(H::Op::Copy, v->type, v->type, {x.v}, v);
        x.v = v;
        return x;
    }
    std::vector<Val> evalList(const std::vector<Expr *> &es) {
        std::vector<Val> out;
        for (size_t i = 0; i < es.size(); ++i) {
            Val v = gen(es[i]);
            bool laterCall = false, laterBranch = false;
            for (size_t j = i + 1; j < es.size(); ++j) {
                laterCall |= es[j]->hasCall;
                laterBranch |= es[j]->hasBranch;
            }
            if (v.own == Own::Volatile && isRef(v.t) && laterCall && mut != 2) v = asOwned(v);
            if (laterBranch) v = spill(v);
            out.push_back(v);
        }
        return out;
    }

    // ------------------------------------------------------------ yerleşik (runtime) fonksiyonlar
    H::Function *rtFn(const std::string &name, H::Type *ret, std::vector<H::Type *> ps) {
        if (auto *f = M.getFunction(name)) return f;
        auto *f = M.addFunction(name, ret, ps);
        f->isExtern = true;
        return f;
    }
    H::Instruction *callFn(H::Function *f, std::vector<H::Value *> args) {
        auto *I = emit(H::Op::Call, f->retType, nullptr, std::move(args));
        I->callee = f;
        return I;
    }

    // ------------------------------------------------------------ ifadeler
    Val gen(Expr *e) {
        at = e->pos;
        switch (e->k) {
        case EK::IntLit: return plain(e->ty, M.constInt(TC.i64(), (H::u128)e->iv));
        case EK::FloatLit: return plain(e->ty, M.constFloat(TC.floatTy(64), e->fv));
        case EK::BoolLit: return plain(e->ty, cb(e->bv));
        case EK::StrLit: {
            auto *I = emit(H::Op::StringConst, TC.stringTy(), nullptr, {});
            I->str = e->sv;
            Val r;
            r.t = e->ty;
            r.own = Own::Stable;
            r.v = I;
            r.imm = true;
            return r;
        }
        case EK::NullLit: { Val r; r.t = P.tt.null_; return r; }
        case EK::Name: return genName(e);
        case EK::Unary: return genUnary(e);
        case EK::Binary: return genBinary(e);
        case EK::Call: return genCall(e);
        case EK::Cast: return genCast(e);
        case EK::Field: return genField(e);
        case EK::Index: return genIndex(e);
        case EK::New: return genNew(e);
        case EK::NewArray: return genNewArray(e);
        }
        fail(e->pos, "iç hata: bilinmeyen ifade");
    }

    Val genName(Expr *e) {
        Sym *s = e->sym;
        if (!isRef(s->ty)) return plain(s->ty, s->isParam ? (H::Value *)s->param : (H::Value *)s->var);
        Val r;
        r.own = Own::Stable;
        if (e->unwrap) {
            H::Value *src = s->isParam ? (H::Value *)s->param : (H::Value *)s->var;
            r.t = e->ty;
            at = e->pos;
            r.v = emit(H::Op::OptUnwrap, hty(e->ty), hty(e->ty), {src});
            return r;
        }
        r.t = s->ty;
        if (s->isParam) r.v = s->param;
        else if (s->ty->k == K::Opt || s->lateInit) r.v = s->var;
        else r.slot = s->var;
        return r;
    }

    Val genUnary(Expr *e) {
        Expr *x = e->args[0];
        if (e->op == T::Minus && x->k == EK::IntLit) return plain(e->ty, M.constInt(TC.i64(), (H::u128)(-(__int128)x->iv)));
        if (e->op == T::Minus && x->k == EK::FloatLit) return plain(e->ty, M.constFloat(TC.floatTy(64), -x->fv));
        Val a = gen(x);
        at = e->pos;
        H::Value *av = use(a);
        if (e->op == T::Bang) return plain(e->ty, emit(H::Op::Not, TC.boolTy(), TC.boolTy(), {av}));
        return plain(e->ty, emit(H::Op::Neg, hty(e->ty), hty(e->ty), {av}));
    }

    Val genBinary(Expr *e) {
        T op = e->op;
        if (op == T::AndAnd || op == T::OrOr) {
            H::Var *r = tmpVar(TC.boolTy(), cb(false));
            auto *tb = newBlock("sc.true"), *fb = newBlock("sc.false"), *end = newBlock("sc.end");
            genCond(e, tb, fb);
            cur = tb; at = e->pos;
            emit(H::Op::Copy, TC.boolTy(), TC.boolTy(), {cb(true)}, r);
            jump(end);
            cur = fb;
            emit(H::Op::Copy, TC.boolTy(), TC.boolTy(), {cb(false)}, r);
            jump(end);
            cur = end;
            return plain(e->ty, r);
        }
        bool isEq = op == T::Eq || op == T::Ne;
        if (isEq && (e->args[0]->k == EK::NullLit || e->args[1]->k == EK::NullLit)) {
            Expr *x = e->args[0]->k == EK::NullLit ? e->args[1] : e->args[0];
            Val a = gen(x);
            at = e->pos;
            H::Value *is = emit(H::Op::OptIs, TC.boolTy(), hty(x->ty->elem), {use(a)});
            if (op == T::Ne) return plain(e->ty, is);
            return plain(e->ty, emit(H::Op::Not, TC.boolTy(), TC.boolTy(), {is}));
        }
        auto vs = evalList(e->args);
        Ty *ot = e->args[0]->ty;
        at = e->pos;
        H::Value *a = use(vs[0]), *b = use(vs[1]);
        at = e->pos;
        if (ot->k == K::String) {
            if (op == T::Plus) {
                auto *r = emit(H::Op::StringConcat, TC.stringTy(), nullptr, {a, b});
                drop(vs[0]);
                drop(vs[1]);
                Val o;
                o.t = e->ty;
                o.own = Own::Owned;
                o.v = r;
                return o;
            }
            H::Value *r = emit(H::Op::StringEq, TC.boolTy(), nullptr, {a, b});
            drop(vs[0]);
            drop(vs[1]);
            if (op == T::Ne) r = emit(H::Op::Not, TC.boolTy(), TC.boolTy(), {r});
            return plain(e->ty, r);
        }
        H::Op hop;
        switch (op) {
        case T::Plus: hop = H::Op::Add; break; case T::Minus: hop = H::Op::Sub; break; case T::Star: hop = H::Op::Mul; break;
        case T::Slash: hop = H::Op::Div; break; case T::Percent: hop = H::Op::Rem; break;
        case T::Lt: hop = H::Op::Lt; break; case T::Le: hop = H::Op::Le; break; case T::Gt: hop = H::Op::Gt; break;
        case T::Ge: hop = H::Op::Ge; break; case T::Eq: hop = H::Op::Eq; break; default: hop = H::Op::Ne; break;
        }
        return plain(e->ty, emit(hop, hty(e->ty), hty(ot), {a, b}));
    }

    Val genCast(Expr *e) {
        Val a = gen(e->args[0]);
        Ty *from = e->args[0]->ty, *to = e->ty;
        if (from == to) return a;
        at = e->pos;
        return plain(to, emit(H::Op::Conv, hty(to), hty(from), {use(a)}));
    }

    Val genCall(Expr *e) {
        auto vs = evalList(e->args);
        at = e->pos;
        switch (e->builtin) {
        case B_PRINT: case B_PRINTLN: {
            H::Value *a = use(vs[0]);
            at = e->pos;
            callFn(rtFn(e->builtin == B_PRINT ? "rt_print" : "rt_println", TC.voidTy(), {TC.stringTy()}), {a});
            drop(vs[0]);
            return plain(tyVoid(), nullptr);
        }
        case B_TOSTRING: {
            Ty *at0 = e->args[0]->ty;
            H::Value *a = use(vs[0]);
            at = e->pos;
            const char *fn = at0->k == K::Int ? "rt_i64_to_string" : at0->k == K::Float ? "rt_f64_to_string" : "rt_bool_to_string";
            auto *I = callFn(rtFn(fn, TC.stringTy(), {hty(at0)}), {a});
            Val o;
            o.t = e->ty;
            o.own = Own::Owned;
            o.v = I;
            return o;
        }
        case B_PUSH: {
            Ty *elem = e->args[0]->ty->elem;
            Val x = asOwned(convertTo(vs[1], elem));
            H::Value *a = use(vs[0]), *xv = use(x);
            at = e->pos;
            emit(H::Op::ArrayPush, TC.voidTy(), hty(elem), {a, xv});
            drop(vs[0]);
            return plain(tyVoid(), nullptr);
        }
        default: break;
        }
        FuncInfo *f = e->fn;
        std::vector<H::Value *> ops;
        for (size_t i = 0; i < vs.size(); ++i) {
            vs[i] = convertTo(vs[i], f->params[i]->ty);
            if (vs[i].own == Own::Volatile && isRef(vs[i].t) && mut != 1) vs[i] = asOwned(vs[i]); // çağrı süresince canlı kalsın
        }
        for (auto &v : vs) ops.push_back(use(v));
        at = e->pos;
        auto *I = callFn(f->hf, ops);
        if (mut != 5)
            for (auto &v : vs) drop(v);
        Val o;
        o.t = e->ty;
        if (e->ty->k == K::Void) return o;
        o.v = I;
        o.own = isRef(e->ty) ? Own::Owned : Own::Plain;
        return o;
    }
    Ty *tyVoid() { return P.tt.void_; }

    Val genField(Expr *e) {
        Val b = gen(e->args[0]);
        at = e->pos;
        H::Value *bv = use(b);
        at = e->pos;
        if (e->isLen) {
            H::Instruction *I = e->args[0]->ty->k == K::String
                                    ? emit(H::Op::StringLen, TC.i64(), nullptr, {bv})
                                    : emit(H::Op::ArrayLen, TC.i64(), hty(e->args[0]->ty->elem), {bv});
            drop(b);
            return plain(e->ty, I);
        }
        auto *I = emit(H::Op::FieldGet, hty(e->ty), hty(e->args[0]->ty), {bv});
        I->field = e->fieldIdx;
        return afterRead(b, e->ty, I);
    }
    // alan/eleman okuması sonrası: sahipli tabandan ödünç alınan referans taban bırakılmadan önce retain edilir
    Val afterRead(const Val &base, Ty *t, H::Value *v) {
        Val r;
        r.t = t;
        r.v = v;
        if (isRef(t)) {
            r.own = Own::Volatile;
            if (base.own == Own::Owned && mut != 10) r = asOwned(r);
        }
        if (mut != 3) drop(base);
        return r;
    }

    Val genIndex(Expr *e) {
        auto vs = evalList(e->args);
        at = e->pos;
        H::Value *a = use(vs[0]), *i = use(vs[1]);
        at = e->pos;
        if (e->args[0]->ty->k == K::String) {
            auto *I = emit(H::Op::StringGet, hty(e->ty), nullptr, {a, i});
            drop(vs[0]);
            return plain(e->ty, I);
        }
        auto *I = emit(H::Op::ArrayGet, hty(e->ty), hty(e->ty), {a, i});
        return afterRead(vs[0], e->ty, I);
    }

    Val genNew(Expr *e) {
        TypeInfo *ti = e->ti;
        auto vs = evalList(e->args);
        std::vector<H::Value *> ops;
        std::vector<int> order;
        for (size_t i = 0; i < vs.size(); ++i) {
            int fi = ti->fieldIndex(e->fnames[i]);
            Val v = convertTo(vs[i], ti->fields[fi].ty);
            if (isRef(ti->fields[fi].ty)) v = asOwned(v); // alana taşınır
            ops.push_back(use(v));
            order.push_back(fi);
        }
        at = e->pos;
        auto *I = emit(ti->isClass ? H::Op::ObjNew : H::Op::StructNew, hty(e->ty), hty(e->ty), ops);
        I->fieldOrder = order;
        Val o;
        o.t = e->ty;
        o.v = I;
        o.own = ti->isClass ? Own::Owned : Own::Plain;
        return o;
    }

    Val genNewArray(Expr *e) {
        Ty *et = e->ty->elem;
        Expr *n = e->args[0];
        Val nv = gen(n);
        at = e->pos;
        // new T[0]: boş dizi (her eleman tipi için). new T[n]: sıfırlı dizi — sema yalnızca sıfırın geçerli olduğu eleman
        // tiplerine (sayı/bool/byte/struct/T?) izin verir; push döngüsü yok, tek komut.
        bool empty = n->k == EK::IntLit && n->iv == 0;
        auto *I = emit(empty ? H::Op::ArrayNew : H::Op::ArrayNewZero, hty(e->ty), hty(et), {use(nv)});
        Val o;
        o.t = e->ty;
        o.v = I;
        o.own = Own::Owned;
        return o;
    }

    // ------------------------------------------------------------ koşul bağlamı (kısa devre)
    void genCond(Expr *e, H::Block *T_, H::Block *F_) {
        at = e->pos;
        if (e->k == EK::Unary && e->op == T::Bang) return genCond(e->args[0], F_, T_);
        if (e->k == EK::Binary && (e->op == T::AndAnd || e->op == T::OrOr)) {
            auto *mid = newBlock(e->op == T::AndAnd ? "and.rhs" : "or.rhs");
            if (e->op == T::AndAnd) genCond(e->args[0], mid, F_);
            else genCond(e->args[0], T_, mid);
            cur = mid;
            return genCond(e->args[1], T_, F_);
        }
        Val c = gen(e);
        H::Value *cv = use(c);
        at = e->pos;
        condbr(cv, T_, F_);
    }

    // ------------------------------------------------------------ l-değerler
    std::shared_ptr<Loc> genLoc(Expr *l) {
        auto L = std::make_shared<Loc>();
        L->ty = l->k == EK::Name ? l->sym->ty : l->ty;
        if (l->k == EK::Name) { L->k = Loc::Local; L->sym = l->sym; return L; }
        if (l->k == EK::Field) {
            Ty *bt = l->args[0]->ty;
            L->baseTy = bt;
            L->field = l->fieldIdx;
            if (bt->k == K::Class) { L->k = Loc::ObjField; L->base = gen(l->args[0]); }
            else { L->k = Loc::StructPart; L->parent = genLoc(l->args[0]); }
            return L;
        }
        auto vs = evalList(l->args); // Index
        L->k = Loc::ArrElem;
        L->base = vs[0];
        L->idx = vs[1];
        return L;
    }
    Val loadLoc(Loc &L) {
        switch (L.k) {
        case Loc::Local: return plain(L.sym->ty, L.sym->var);
        case Loc::ObjField: case Loc::StructPart: {
            Val b = L.k == Loc::ObjField ? L.base : loadLoc(*L.parent);
            auto *I = emit(H::Op::FieldGet, hty(L.ty), hty(L.baseTy), {use(b)});
            I->field = L.field;
            return plain(L.ty, I);
        }
        case Loc::ArrElem: {
            auto *I = emit(H::Op::ArrayGet, hty(L.ty), hty(L.ty), {use(L.base), use(L.idx)});
            return plain(L.ty, I);
        }
        }
        return {};
    }
    // r: L.ty'ye çevrilmiş; referans ise sahipli (taşınır)
    void storeLoc(Loc &L, const Val &r) {
        switch (L.k) {
        case Loc::Local: {
            H::Var *v = L.sym->var;
            if (isRef(L.ty)) {
                H::Value *vv = use(r);
                if (mut != 11) emit(H::Op::Release, TC.voidTy(), v->type, {v}); // eski değer
                if (L.sym->lateInit) emit(H::Op::Copy, v->type, v->type, {vv}, v);
                else storeSlot(v, L.ty, vv);
            } else emit(H::Op::Copy, v->type, v->type, {use(r)}, v);
            return;
        }
        case Loc::ObjField: {
            H::Value *o = use(L.base);
            H::Value *old = nullptr;
            if (isRef(L.ty)) {
                auto *g = emit(H::Op::FieldGet, hty(L.ty), hty(L.baseTy), {o});
                g->field = L.field;
                old = g;
            }
            H::Value *rv = use(r);
            auto *s = emit(H::Op::FieldSet, TC.voidTy(), hty(L.baseTy), {o, rv});
            s->field = L.field;
            if (old && mut != 4) {
                Val ov;
                ov.t = L.ty; ov.v = old; ov.own = Own::Owned;
                drop(ov);
            }
            drop(L.base);
            return;
        }
        case Loc::ArrElem: {
            H::Value *a = use(L.base), *i = use(L.idx);
            H::Value *old = nullptr;
            if (isRef(L.ty)) old = emit(H::Op::ArrayGet, hty(L.ty), hty(L.ty), {a, i});
            H::Value *rv = use(r);
            emit(H::Op::ArraySet, TC.voidTy(), hty(L.ty), {a, i, rv});
            if (old && mut != 4) {
                Val ov;
                ov.t = L.ty; ov.v = old; ov.own = Own::Owned;
                drop(ov);
            }
            drop(L.base);
            return;
        }
        case Loc::StructPart: {
            H::Type *st = hty(L.baseTy);
            if (L.parent->k == Loc::Local) {
                auto *s = emit(H::Op::FieldSet, TC.voidTy(), st, {L.parent->sym->var, use(r)});
                s->field = L.field;
                return;
            }
            Val curv = loadLoc(*L.parent);
            H::Var *tmp = tmpVar(st, M.constZero(st));
            emit(H::Op::Copy, st, st, {use(curv)}, tmp);
            auto *s = emit(H::Op::FieldSet, TC.voidTy(), st, {tmp, use(r)});
            s->field = L.field;
            storeLoc(*L.parent, plain(L.baseTy, tmp));
            return;
        }
        }
    }

    // ------------------------------------------------------------ deyimler
    void genBlock(std::vector<Stmt *> &v) {
        openScope();
        for (auto *s : v) genStmt(s);
        closeScope();
    }

    void genStmt(Stmt *s) {
        at = s->pos;
        switch (s->k) {
        case SK::VarDecl: {
            Val v = gen(s->e);
            Sym *sy = s->sym;
            v = convertTo(v, sy->ty);
            if (isRef(sy->ty)) v = asOwned(v);
            at = s->pos;
            H::Var *var = declareLocal(sy);
            if (sy->lateInit) emit(H::Op::Init, TC.voidTy(), var->type, {var, use(v)});
            else if (isRef(sy->ty)) storeSlot(var, sy->ty, use(v));
            else emit(H::Op::Copy, var->type, var->type, {use(v)}, var);
            return;
        }
        case SK::Assign: {
            Expr *l = s->lhs;
            Val r = gen(s->e);
            r = convertTo(r, l->k == EK::Name ? l->sym->ty : l->ty);
            Ty *lt = l->k == EK::Name ? l->sym->ty : l->ty;
            if (isRef(lt)) r = asOwned(r);
            if (l->hasBranch) r = spill(r);
            at = l->pos;
            auto L = genLoc(l);
            at = l->pos;
            storeLoc(*L, r);
            return;
        }
        case SK::ExprStmt: {
            Val v = gen(s->e);
            drop(v);
            return;
        }
        case SK::Block: genBlock(s->body); return;
        case SK::If: {
            H::Block *thenB = newBlock("if.then");
            H::Block *elseB = s->hasElse ? newBlock("if.else") : nullptr;
            H::Block *endB = nullptr;
            auto end = [&] { return endB ? endB : (endB = newBlock("if.end")); };
            genCond(s->e, thenB, elseB ? elseB : end());
            cur = thenB;
            genBlock(s->body);
            if (cur) jump(end());
            if (elseB) {
                cur = elseB;
                genBlock(s->elseBody);
                if (cur) jump(end());
            }
            cur = endB;
            return;
        }
        case SK::While: {
            auto *condB = newBlock("while.cond"), *bodyB = newBlock("while.body"), *endB = newBlock("while.end");
            jump(condB);
            cur = condB;
            genCond(s->e, bodyB, endB);
            cur = bodyB;
            loops.push_back({endB, condB, scopes.size()});
            genBlock(s->body);
            loops.pop_back();
            if (cur) jump(condB);
            cur = endB;
            return;
        }
        case SK::For: {
            openScope();
            if (s->init) genStmt(s->init);
            auto *condB = newBlock("for.cond"), *bodyB = newBlock("for.body"), *stepB = newBlock("for.step"),
                 *endB = newBlock("for.end");
            jump(condB);
            cur = condB;
            if (s->e) genCond(s->e, bodyB, endB);
            else jump(bodyB);
            cur = bodyB;
            loops.push_back({endB, stepB, scopes.size()});
            genBlock(s->body);
            loops.pop_back();
            if (cur) jump(stepB);
            cur = stepB;
            if (s->step) genStmt(s->step);
            jump(condB);
            cur = endB;
            closeScope();
            return;
        }
        case SK::Break: {
            if (mut != 8) releaseFrom(loops.back().depth);
            at = s->pos;
            jump(loops.back().brk);
            return;
        }
        case SK::Continue: {
            if (mut != 8) releaseFrom(loops.back().depth);
            at = s->pos;
            jump(loops.back().cont);
            return;
        }
        case SK::Return: {
            H::Value *rv = nullptr;
            if (s->e) {
                Val v = gen(s->e);
                v = convertTo(v, curRet);
                if (isRef(curRet) && mut != 9) v = asOwned(v); // çağırana +1 sahipli döner
                rv = use(v);
            }
            at = s->pos;
            if (mut != 12) releaseFrom(0);
            at = s->pos;
            emit(H::Op::Ret, TC.voidTy(), nullptr, rv ? std::vector<H::Value *>{rv} : std::vector<H::Value *>{});
            cur = nullptr;
            return;
        }
        }
    }
    Ty *curRet = nullptr;

    // ------------------------------------------------------------ fonksiyonlar
    void genFunc(FuncInfo &f) {
        F = f.hf;
        cur = F->addBlock("entry");
        tmpN = 0; blkN = 0;
        usedNames.clear();
        pool.clear();
        scopes.clear();
        loops.clear();
        curRet = f.ret;
        at = f.pos;
        for (auto *p : f.params) usedNames.insert(p->name);
        genBlock(f.body->body);
        if (cur) {
            at = f.body->endPos;
            if (f.ret->k == K::Void) emit(H::Op::Ret, TC.voidTy(), nullptr, {});
            else emit(H::Op::Unreachable, TC.voidTy(), nullptr, {});
            cur = nullptr;
        }
    }

    // C tarafının çağırdığı @main(): args dizisini kurar, kullanıcı main'ini çağırır, dizi + sızıntı kontrolü
    void genEntry(FuncInfo &um) {
        auto *W = M.addFunction("main", TC.i64(), {});
        W->dbgName = "saqut_entry";
        W->dbgKind = "entry";
        F = W;
        cur = F->addBlock("entry");
        tmpN = 0; blkN = 0;
        usedNames.clear();
        at = um.pos;
        W->loc = {file, (unsigned)at.line, (unsigned)at.col};
        H::Type *strArr = TC.arrayTy(TC.stringTy());
        auto *init = new H::Instruction(H::Op::ArrayNew, strArr);
        init->aux = TC.stringTy();
        init->ops = {ci(0)};
        init->loc = {file, (unsigned)at.line, (unsigned)at.col};
        W->initInsts.emplace_back(init);
        H::Var *args = W->addVar(strArr, "args", nullptr);
        args->initInst = init;
        args->dbgArtificial = true;
        H::Var *i = W->addVar(TC.i64(), "i", ci(0));
        i->dbgArtificial = true;
        auto *cond = newBlock("args.cond"), *body = newBlock("args.body"), *done = newBlock("args.done");
        jump(cond);
        cur = cond;
        auto *n = callFn(rtFn("rt_argc", TC.i64(), {}), {});
        auto *go = emit(H::Op::Lt, TC.boolTy(), TC.i64(), {i, n});
        condbr(go, body, done);
        cur = body;
        auto *a = callFn(rtFn("rt_arg", TC.stringTy(), {TC.i64()}), {i});
        emit(H::Op::ArrayPush, TC.voidTy(), TC.stringTy(), {args, a});
        auto *i1 = emit(H::Op::Add, TC.i64(), TC.i64(), {i, ci(1)});
        emit(H::Op::Copy, TC.i64(), TC.i64(), {i1}, i);
        jump(cond);
        cur = done;
        callFn(um.hf, {args});
        emit(H::Op::Release, TC.voidTy(), strArr, {args});
        emit(H::Op::Ret, TC.voidTy(), nullptr, {ci(0)});
        cur = nullptr;
    }

    void run(const std::string &path) {
        file = M.addFile(path);
        // tipler
        for (auto &t : P.types) {
            t.def = TC.addDef(t.name, t.isClass);
            t.def->dbgName = t.name;
            t.def->dbgKind = t.isClass ? "class" : "struct";
            t.def->textLine = (unsigned)t.pos.line;
            t.def->textCol = (unsigned)t.pos.col;
        }
        for (auto &t : P.types)
            for (auto &f : t.fields) t.def->fields.push_back({f.name, hty(f.ty), ""});
        // fonksiyon imzaları
        for (auto &f : P.funcs) {
            std::vector<H::Type *> ps;
            for (auto *p : f.params) ps.push_back(hty(p->ty));
            f.hf = M.addFunction("u_" + f.name, hty(f.ret), ps);
            f.hf->dbgName = f.name;
            f.hf->dbgKind = "free";
            f.hf->loc = {file, (unsigned)f.pos.line, (unsigned)f.pos.col};
            f.hf->textLine = (unsigned)f.pos.line;
            for (size_t i = 0; i < f.params.size(); ++i) {
                f.hf->params[i]->name = f.params[i]->name;
                f.params[i]->param = f.hf->params[i].get();
            }
        }
        for (auto &f : P.funcs) genFunc(f);
        genEntry(*P.findFunc("main"));
    }
};

} // namespace

std::unique_ptr<H::Module> generate(Program &P, const std::string &path) {
    auto m = std::make_unique<H::Module>(path);
    Gen g(P, *m);
    g.run(path);
    return m;
}

CompileResult compile(const std::string &path, const std::string &source) {
    CompileResult r;
    auto fmt = [&](const CompileError &e) { return path + ":" + std::to_string(e.pos.line) + ":" + std::to_string(e.pos.col) + ": " + e.msg; };
    try {
        auto toks = lex(source);
        Program P;
        parseProgram(toks, P);
        checkProgram(P);
        r.mod = generate(P, path);
        auto errs = H::verify(*r.mod);
        if (!errs.empty()) {
            r.error = path + ": iç hata: üretilen HeavyIR doğrulanamadı: " + errs[0];
            r.mod.reset();
        }
    } catch (const CompileError &e) {
        r.error = fmt(e);
        r.mod.reset();
    }
    return r;
}

} // namespace saqut::fe0

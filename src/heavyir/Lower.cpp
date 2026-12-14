#include "heavyir/Lower.h"

#include "lightir/Builder.h"
#include "runtime/rt.h"

#include <cctype>
#include <cfloat>
#include <cmath>
#include <deque>
#include <unordered_map>
#include <unordered_set>

namespace saqut::hir {

namespace {

namespace L = saqut::lir;

class Lowerer {
public:
    Lowerer(const Module &m, const LowerOptions &o)
        : hm_(m), opts_(o), out_(std::make_unique<L::Module>(m.name)), b_(*out_), lt_(out_->types) {}

    std::unique_ptr<L::Module> run() {
        if (opts_.debug)
            for (auto &f : hm_.files) out_->addFile(f); // dosya indeksleri birebir aynı
        declareRuntime();
        // Tanımlı her obj/struct tipinin tanımlayıcısı (kullanılmasa da) her zaman üretilir
        for (auto &d : hm_.types.defs()) desc(d->type);
        for (auto &f : hm_.functions()) declare(*f);
        for (auto &f : hm_.functions())
            if (!f->isExtern) define(*f);
        // drop fonksiyonları, ihtiyaç duyuldukça kuyruğa girer (iç içe tipler yenilerini doğurabilir)
        while (!dropQueue_.empty()) {
            auto *t = dropQueue_.front();
            dropQueue_.pop_front();
            defineDrop(t);
        }
        if (opts_.debug) emitSaqutDebug();
        return std::move(out_);
    }

private:
    const Module &hm_;
    LowerOptions opts_;
    std::unordered_map<const Type *, L::DIType *> di_;
    std::unordered_map<std::string, L::DIType *> diBasic_;
    std::unordered_map<const TypeDef *, L::DIType *> diDef_;
    L::DIType *diString_ = nullptr;

    // ============================================================ debug tip modeli (sadece debug açıkken)
    L::DIType *diBasic(const std::string &n, unsigned bits, L::DIType::Enc e) {
        auto &t = diBasic_[n];
        if (!t) {
            t = out_->addDIType(L::DIType::Kind::Basic);
            t->name = n;
            t->bits = bits;
            t->enc = e;
        }
        return t;
    }
    L::DIType *diPtr(L::DIType *to, const std::string &name = "") {
        auto *p = out_->addDIType(L::DIType::Kind::Pointer);
        p->target = to;
        p->name = name;
        return p;
    }
    // obj/struct tanımının composite tipi (görünen ad, görünen tür "class" ise class_type)
    L::DIType *diDef(const TypeDef *d) {
        auto it = diDef_.find(d);
        if (it != diDef_.end()) return it->second;
        auto *t = out_->addDIType(L::DIType::Kind::Struct);
        diDef_[d] = t;
        t->name = d->dbgName.empty() ? d->name : d->dbgName;
        t->isClass = d->dbgKind == "class";
        t->layout = d->isObj ? objLayout(d) : ty(d->type);
        unsigned base = 0;
        if (d->isObj) { // ortak başlık: debugger'da yapay üyeler
            t->members.push_back({"__rc", 0, diBasic("i64", 64, L::DIType::Enc::Signed), true});
            t->members.push_back({"__desc", 1, diPtr(nullptr), true});
            base = 2;
        }
        for (size_t i = 0; i < d->fields.size(); ++i) {
            auto &f = d->fields[i];
            t->members.push_back({f.dbgName.empty() ? f.name : f.dbgName, base + (unsigned)i, diOf(f.type), false});
        }
        return t;
    }
    // string: { __rc, __desc, len, bytes[] } — bytes sonu NUL ile biter; debugger metin gösterir
    L::DIType *diStringStruct() {
        if (diString_) return diString_;
        diString_ = out_->addDIType(L::DIType::Kind::Struct);
        diString_->name = "string";
        diString_->layout = strHdr();
        auto *bytes = out_->addDIType(L::DIType::Kind::FlexArray);
        bytes->target = diBasic("char", 8, L::DIType::Enc::Char);
        diString_->members = {{"__rc", 0, diBasic("i64", 64, L::DIType::Enc::Signed), true},
                              {"__desc", 1, diPtr(nullptr), true},
                              {"len", 2, diBasic("i64", 64, L::DIType::Enc::Signed), false},
                              {"bytes", 3, bytes, false}};
        return diString_;
    }
    // HeavyIR tipi -> değişkenin/alanın debug tipi
    L::DIType *diOf(const Type *t) {
        auto it = di_.find(t);
        if (it != di_.end()) return it->second;
        L::DIType *r = nullptr;
        switch (t->kind) {
        case TypeKind::Void: return nullptr;
        case TypeKind::Bool: r = diBasic("bool", 8, L::DIType::Enc::Bool); break;
        case TypeKind::Int: r = diBasic(t->str(), t->bits, t->isSigned ? L::DIType::Enc::Signed : L::DIType::Enc::Unsigned); break;
        case TypeKind::Float: r = diBasic(t->str(), t->bits, L::DIType::Enc::Float); break;
        case TypeKind::Struct: r = diDef(t->def); break;
        case TypeKind::Obj: r = diPtr(diDef(t->def)); break;
        case TypeKind::String: r = diPtr(diStringStruct()); break;
        case TypeKind::Opt: di_[t] = r = diOf(t->elem); return r; // null olabilen pointer: hedefle aynı
        case TypeKind::Fn: r = diPtr(nullptr, t->str()); break;
        case TypeKind::Array: {
            // array<T>: { __rc, __desc, len, cap, data: T* }
            di_[t] = r = diPtr(nullptr);
            auto *a = out_->addDIType(L::DIType::Kind::Struct);
            a->name = t->str();
            a->layout = arrHdr();
            a->members = {{"__rc", 0, diBasic("i64", 64, L::DIType::Enc::Signed), true},
                          {"__desc", 1, diPtr(nullptr), true},
                          {"len", 2, diBasic("i64", 64, L::DIType::Enc::Signed), false},
                          {"cap", 3, diBasic("i64", 64, L::DIType::Enc::Signed), false},
                          {"data", 4, diPtr(diOf(t->elem)), false}};
            r->target = a;
            return r;
        }
        }
        di_[t] = r;
        return r;
    }

    // .saqut_debug v1: DWARF'a sığmayan dile özgü bilgi (docs/heavyir-debug.md)
    //   { [8 x i8] "SQDBG\0\0\0", i32 version = 1, i32 typeCount, i32 fnCount, i32 pad,
    //     typeCount x { ptr dwarfName, ptr langKind, ptr desc, ptr irName },
    //     fnCount   x { ptr dwarfName, ptr langKind, ptr linkageName, ptr ownerDwarfName } }
    void emitSaqutDebug() {
        std::vector<L::Type *> ft{lt_.arrayTy(lt_.i8(), 8), lt_.i32(), lt_.i32(), lt_.i32(), lt_.i32()};
        std::vector<L::Value *> fe{out_->constBytes(std::string("SQDBG\0\0\0", 8)), i32k(1), nullptr, nullptr, i32k(0)};
        unsigned nt = 0, nf = 0, sn = 0;
        auto cstr = [&](const std::string &v) { return out_->addString("saqut_debug.s" + std::to_string(++sn), v, true); };
        auto ptrs = [&](int n) { for (int i = 0; i < n; ++i) ft.push_back(lt_.ptr()); };
        for (auto &d : hm_.types.defs()) {
            ptrs(4);
            fe.push_back(cstr(d->dbgName.empty() ? d->name : d->dbgName));
            fe.push_back(cstr(d->dbgKind));
            fe.push_back(desc(d->type));
            fe.push_back(cstr(d->name));
            ++nt;
        }
        for (auto &f : hm_.functions()) {
            if (f->isExtern || (f->dbgName.empty() && f->dbgKind.empty() && !f->dbgOwner)) continue;
            ptrs(4);
            fe.push_back(cstr(f->dbgName.empty() ? f->name : f->dbgName));
            fe.push_back(cstr(f->dbgKind));
            fe.push_back(cstr(f->name));
            fe.push_back(f->dbgOwner ? (L::Value *)cstr(f->dbgOwner->dbgName.empty() ? f->dbgOwner->name : f->dbgOwner->dbgName)
                                     : (L::Value *)out_->constNull());
            ++nf;
        }
        fe[2] = i32k(nt);
        fe[3] = i32k(nf);
        auto *g = out_->addGlobal("__saqut_debug", lt_.structTy(ft), true);
        g->linkage = L::Linkage::Export;
        g->section = ".saqut_debug";
        g->elems = std::move(fe);
    }
    std::unique_ptr<L::Module> out_;
    L::Builder b_;
    L::TypeContext &lt_;

    std::unordered_map<const Type *, L::Type *> types_;
    std::unordered_map<const TypeDef *, L::Type *> objLayout_;
    L::Type *strHdr_ = nullptr, *arrHdr_ = nullptr;
    std::unordered_map<const Function *, L::Function *> funcs_;
    L::Function *rtNew_, *rtPanic_, *rtConcat_, *rtStrEq_, *rtArrNew_, *rtArrNewZero_, *rtArrGrow_, *rtDead_;
    L::Global *rtDescString_ = nullptr;
    L::Type *descTy_ = nullptr;
    std::unordered_map<const Type *, L::Global *> descs_;
    std::unordered_map<unsigned, L::Global *> fileStr_;
    unsigned strN_ = 0;
    std::unordered_map<const Type *, L::Function *> drops_;
    std::deque<const Type *> dropQueue_;

    // ---- fonksiyon başına bağlam
    struct Ctx {
        L::Function *lf = nullptr;
        std::vector<L::BasicBlock *> order; // sıcak bloklar (metin sırası)
        std::vector<L::BasicBlock *> cold;  // panic blokları (sona)
        size_t pos = 0;                     // order içinde şu anki segment
        std::string base;                   // şu anki HeavyIR bloğunun adı
        unsigned segN = 0, carryN = 0, coldN = 0;
    } c_;
    std::unordered_map<const Value *, L::Value *> vmap_;   // %param, %geçici (bölünmeyen)
    std::unordered_set<const L::Value *> mapped_;           // bir HeavyIR değerine bağlı LightIR değerleri
    std::unordered_map<const Var *, L::Variable *> vars_;
    std::unordered_set<const Instruction *> spilled_;
    std::unordered_map<const Instruction *, const Var *> initOf_; // $değişken başlangıç komutu -> değişken
    std::unordered_map<const Block *, L::BasicBlock *> blocks_;
    SrcLoc loc_;

    // ============================================================ tipler
    L::Type *ty(const Type *t) {
        auto it = types_.find(t);
        if (it != types_.end()) return it->second;
        L::Type *r = nullptr;
        switch (t->kind) {
        case TypeKind::Void: r = lt_.voidTy(); break;
        case TypeKind::Bool: r = lt_.i1(); break;
        case TypeKind::Int: r = lt_.intTy(t->bits); break;
        case TypeKind::Float: r = t->bits == 32 ? lt_.f32() : lt_.f64(); break;
        case TypeKind::Struct: {
            std::vector<L::Type *> fs;
            for (auto &f : t->def->fields) fs.push_back(ty(f.type));
            r = lt_.structTy(fs, t->def->name);
            break;
        }
        default: r = lt_.ptr(); break; // obj, string, array, opt, fn
        }
        types_[t] = r;
        return r;
    }

    // obj bellek düzeni: { i64 rc, ptr drop, alanlar... }  (rt.h)
    L::Type *objLayout(const TypeDef *d) {
        auto it = objLayout_.find(d);
        if (it != objLayout_.end()) return it->second;
        std::vector<L::Type *> fs{lt_.i64(), lt_.ptr()};
        for (auto &f : d->fields) fs.push_back(ty(f.type));
        return objLayout_[d] = lt_.structTy(fs, d->name + ".obj");
    }
    // string: { i64 rc, ptr desc, i64 len } + bytes (rt.h)
    // string: { i64 rc, ptr desc, i64 len, [0 x i8] bytes } — bytes'ın sonunda NUL (len saymaz)
    L::Type *strHdr() {
        return strHdr_ ? strHdr_ : strHdr_ = lt_.structTy({lt_.i64(), lt_.ptr(), lt_.i64(), lt_.arrayTy(lt_.i8(), 0)}, "rt.string");
    }
    L::Type *arrHdr() {
        return arrHdr_ ? arrHdr_ : arrHdr_ = lt_.structTy({lt_.i64(), lt_.ptr(), lt_.i64(), lt_.i64(), lt_.ptr()}, "rt.array");
    }

    // sizeof(T): LightIR sabiti; değerini LLVM DataLayout'u hesaplar
    L::Value *sizeOf(L::Type *t) { return out_->sizeOf(t); }

    std::string mangle(const Type *t) {
        std::string s = t->str(), o;
        for (char ch : s) o += (isalnum((unsigned char)ch) || ch == '_') ? ch : (ch == '<' ? '.' : (ch == '>' ? '_' : '_'));
        return o;
    }

    // ============================================================ bildirimler
    L::Function *ext(const char *n, L::Type *ret, std::vector<L::Type *> ps, uint32_t attrs = 0) {
        auto *f = out_->addFunction(n, ret, ps, L::Linkage::Extern);
        f->attrs = attrs;
        return f;
    }
    void declareRuntime() {
        auto *p = lt_.ptr(), *i64 = lt_.i64(), *i32 = lt_.i32(), *v = lt_.voidTy();
        rtNew_ = ext("rt_new", p, {p, i64});
        rtPanic_ = ext("rt_panic", v, {i32, p, i32, i32}, L::FnAttr::Cold | L::FnAttr::NoReturn);
        rtConcat_ = ext("rt_string_concat", p, {p, p});
        rtStrEq_ = ext("rt_string_eq", i64, {p, p});
        rtArrNew_ = ext("rt_array_new", p, {p, i64});
        rtArrNewZero_ = ext("rt_array_new_zero", p, {p, i64});
        rtArrGrow_ = ext("rt_array_grow", v, {p});
        rtDead_ = ext("rt_release_dead", v, {p});
        rtDescString_ = out_->addGlobal("rt_desc_string", descTy(), true);
        rtDescString_->linkage = L::Linkage::Extern;
    }
    void declare(const Function &f) {
        std::vector<L::Type *> ps;
        for (auto &p : f.params) ps.push_back(ty(p->type));
        auto *lf = out_->addFunction(f.name, ty(f.retType), ps, f.isExtern ? L::Linkage::Extern : L::Linkage::Export);
        for (size_t i = 0; i < f.params.size(); ++i) lf->args[i]->name = f.params[i]->name;
        if (opts_.debug) {
            lf->loc = {f.loc.file, f.loc.line, f.loc.col};
            lf->dbgName = f.dbgName;
            lf->dbgOwner = f.dbgOwner ? diDef(f.dbgOwner) : nullptr;
            lf->dbgSelf = f.dbgSelf;
            lf->dbgRet = diOf(f.retType);
            for (auto &p : f.params) lf->dbgParams.push_back(diOf(p->type));
        }
        funcs_[&f] = lf;
    }

    // ============================================================ segment / kontrol yardımcıları
    void beginFunction(L::Function *lf) {
        c_ = Ctx{};
        c_.lf = lf;
    }
    void endFunction() {
        // blokları sıraya diz: sıcak yol metin sırasıyla, panic blokları sonda
        std::vector<L::BasicBlock *> want = c_.order;
        want.insert(want.end(), c_.cold.begin(), c_.cold.end());
        std::vector<std::unique_ptr<L::BasicBlock>> sorted;
        for (auto *bb : want)
            for (auto &own : c_.lf->blocks)
                if (own.get() == bb) sorted.push_back(std::move(own));
        c_.lf->blocks = std::move(sorted);
    }
    L::BasicBlock *newSeg(const std::string &suffix) {
        auto *bb = c_.lf->addBlock(c_.base + "." + suffix + std::to_string(++c_.segN));
        c_.order.insert(c_.order.begin() + (long)c_.pos + 1, bb);
        return bb;
    }
    void enter(L::BasicBlock *bb) {
        b_.setInsertPoint(bb);
        for (size_t i = 0; i < c_.order.size(); ++i)
            if (c_.order[i] == bb) c_.pos = i;
    }
    void applyLoc() {
        if (opts_.debug && loc_.valid()) b_.setLoc(loc_.file, loc_.line, loc_.col);
        else b_.clearLoc();
    }

    // Bölünmeyi aşacak LightIR değerini bir $değişkene taşı (mem2reg eritir).
    L::Value *carry(L::Value *v) {
        if (v->isConstant() || v->vkind == L::ValueKind::Argument || v->vkind == L::ValueKind::Variable) return v;
        auto *var = b_.var(v->type, "c" + std::to_string(++c_.carryN));
        if (opts_.debug) var->dbgArtificial = true; // derleyici geçicisi: debugger'da görünmez
        b_.copyTo(var, v); // v başka yerde de kullanılabilir: her zaman açık copy
        return var;
    }

    L::Value *fileName(unsigned file) {
        if (!file || file > hm_.files.size()) return b_.null();
        auto &g = fileStr_[file];
        if (!g) g = out_->addString("file." + std::to_string(file), hm_.files[file - 1], true);
        return g;
    }

    // `fail` doğruysa panic: br fail ? panic : devam (!unlikely). Devam bloğuna geçer.
    void check(L::Value *fail, rt::PanicCode code) {
        auto *pb = c_.lf->addBlock("panic." + std::to_string(++c_.coldN));
        c_.cold.push_back(pb);
        auto *cont = newSeg("");
        b_.condBr(fail, pb, cont, L::BranchHint::Unlikely);
        b_.setInsertPoint(pb);
        b_.call(rtPanic_, {b_.intConst(lt_.i32(), code), fileName(loc_.file), b_.intConst(lt_.i32(), (int32_t)loc_.line),
                           b_.intConst(lt_.i32(), (int32_t)loc_.col)});
        b_.unreachable();
        enter(cont);
    }

    // `cond` doğruysa `then` gövdesini çalıştır, sonra devam et (ör. drop çağrısı, büyütme)
    template <typename F> void when(L::Value *cond, const char *tag, F then, L::BranchHint h = L::BranchHint::None) {
        auto *tb = newSeg(tag);
        c_.pos++; // tb şimdi geçerli; devam bloğu ondan sonra
        auto *cont = newSeg("");
        c_.pos--;
        b_.condBr(cond, tb, cont, h);
        enter(tb);
        then();
        b_.br(cont);
        enter(cont);
    }

    // ============================================================ değerler
    L::Value *constant(const Value *v) {
        switch (v->vkind) {
        case ValueKind::ConstInt: return out_->constInt(ty(v->type), static_cast<const ConstInt *>(v)->value);
        case ValueKind::ConstFloat: return out_->constFloat(ty(v->type), static_cast<const ConstFloat *>(v)->value);
        case ValueKind::ConstBool: return out_->constBool(static_cast<const ConstBool *>(v)->value);
        case ValueKind::ConstNull: return out_->constNull();
        case ValueKind::ConstZero: return out_->constZero(ty(v->type));
        case ValueKind::ConstStr: return stringConst(static_cast<const ConstStr *>(v)->text);
        default: return nullptr;
        }
    }

    // Ölümsüz string literal: { rc = -1, desc = rt_desc_string, len, bytes } salt okunur global
    L::Value *stringConst(const std::string &s) {
        auto *t = lt_.structTy({lt_.i64(), lt_.ptr(), lt_.i64(), lt_.arrayTy(lt_.i8(), s.size() + 1)}); // + NUL
        auto *g = out_->addGlobal("str." + std::to_string(++strN_), t, true);
        g->elems = {out_->constInt(lt_.i64(), (L::u128)(__int128)rt::RT_IMMORTAL), rtDescString_,
                    out_->constInt(lt_.i64(), s.size()), out_->constBytes(s + std::string(1, '\0'))};
        return g;
    }

    // ============================================================ tip tanımlayıcıları (rt.h)
    // rt.typedesc = { i32 version, i32 kind, ptr name, i64 size, ptr drop, ptr elem,
    //                 i32 elemCode, i32 fieldCount, ptr fields, i64 elemSize }
    L::Type *descTy() {
        if (!descTy_)
            descTy_ = lt_.structTy({lt_.i32(), lt_.i32(), lt_.ptr(), lt_.i64(), lt_.ptr(), lt_.ptr(), lt_.i32(), lt_.i32(),
                                    lt_.ptr(), lt_.i64()},
                                   "rt.typedesc");
        return descTy_;
    }

    static uint32_t typeCode(const Type *t) {
        switch (t->kind) {
        case TypeKind::Bool: return rt::CODE_BOOL;
        case TypeKind::Int: {
            unsigned k = t->bits == 8 ? 0 : t->bits == 16 ? 1 : t->bits == 32 ? 2 : 3;
            return (t->isSigned ? rt::CODE_I8 : rt::CODE_U8) + k;
        }
        case TypeKind::Float: return t->bits == 32 ? rt::CODE_F32 : rt::CODE_F64;
        case TypeKind::Obj: case TypeKind::String: case TypeKind::Array: return rt::CODE_REF;
        case TypeKind::Opt: return rt::CODE_OPT;
        case TypeKind::Struct: return rt::CODE_STRUCT;
        case TypeKind::Fn: return rt::CODE_FN;
        default: return rt::CODE_VOID;
        }
    }
    static uint32_t fieldFlags(const Type *t) {
        if (t->isRef()) return rt::FIELD_OWNED_REF;
        if (t->isOpt()) return rt::FIELD_OWNED_REF | rt::FIELD_NULLABLE;
        if (t->isStruct() && t->hasRefs()) return rt::FIELD_HAS_REFS;
        return 0;
    }
    // REF/OPT/STRUCT alanlarının hedef tanımlayıcısı; diğerlerinde null
    L::Value *targetDesc(const Type *t) {
        if (t->isRef() || t->isStruct()) return desc(t);
        if (t->isOpt()) return desc(t->elem);
        return out_->constNull();
    }
    L::Value *i32k(uint32_t v) { return out_->constInt(lt_.i32(), v); }
    L::Value *i64k(int64_t v) { return out_->constInt(lt_.i64(), (L::u128)(__int128)v); }

    // Tipin (heap tipi ya da struct) tek tanımlayıcısı. Önce global yaratılır, sonra doldurulur:
    // kendine referans veren tipler (obj Node { next: opt<Node> }) böylece çözülür.
    L::Global *desc(const Type *t) {
        if (t->isString()) return rtDescString_;
        auto it = descs_.find(t);
        if (it != descs_.end()) return it->second;
        std::string m = mangle(t);
        auto *g = out_->addGlobal("desc." + m, descTy(), true);
        g->linkage = L::Linkage::Export; // görünür sembol: debugger / .saqut_debug / testler adıyla bulur
        descs_[t] = g;
        auto *name = out_->addString("desc." + m + ".name", t->str(), true);

        uint32_t kind = t->isObj() ? rt::KIND_OBJ : t->isArray() ? rt::KIND_ARRAY : rt::KIND_STRUCT;
        L::Value *size, *elem = out_->constNull(), *fields = out_->constNull(), *elemSize = i64k(0);
        uint32_t elemCode = rt::CODE_VOID, fieldCount = 0;
        if (t->isArray()) {
            size = sizeOf(arrHdr());
            elem = targetDesc(t->elem);
            elemCode = typeCode(t->elem);
            elemSize = sizeOf(ty(t->elem));
        } else {
            // obj: alanlar başlıktan ({rc, desc}) sonra gelir; struct: doğrudan
            L::Type *lay = t->isObj() ? objLayout(t->def) : ty(t);
            unsigned base = t->isObj() ? 2 : 0;
            size = sizeOf(lay);
            fieldCount = (uint32_t)t->def->fields.size();
            if (fieldCount) {
                // FieldDesc dizisi = { ptr name, i64 offset, ptr type, i32 code, i32 flags } x N
                // (düz struct olarak: bellekte FieldDesc[N] ile aynı yerleşim)
                std::vector<L::Type *> ft;
                std::vector<L::Value *> fe;
                for (unsigned i = 0; i < fieldCount; ++i) {
                    auto &f = t->def->fields[i];
                    ft.insert(ft.end(), {lt_.ptr(), lt_.i64(), lt_.ptr(), lt_.i32(), lt_.i32()});
                    fe.push_back(out_->addString("desc." + m + ".f" + std::to_string(i), f.name, true));
                    fe.push_back(out_->offsetOf(lay, base + i));
                    fe.push_back(targetDesc(f.type));
                    fe.push_back(i32k(typeCode(f.type)));
                    fe.push_back(i32k(fieldFlags(f.type)));
                }
                auto *fg = out_->addGlobal("desc." + m + ".fields", lt_.structTy(ft), true);
                fg->elems = std::move(fe);
                fields = fg;
            }
        }
        L::Value *dropFn = kind == rt::KIND_STRUCT ? (L::Value *)out_->constNull() : dropFnOrNull(t);
        g->elems = {i32k(rt::TYPEDESC_VERSION), i32k(kind), name, size, dropFn, elem, i32k(elemCode), i32k(fieldCount),
                    fields, elemSize};
        return g;
    }

    L::Value *val(const Value *v) {
        if (v->isConstant()) return constant(v);
        if (v->vkind == ValueKind::Var) return vars_.at(static_cast<const Var *>(v));
        return vmap_.at(v);
    }

    // HeavyIR komutunun sonucunu bağla
    // v yeni üretilmiş ve hiçbir yere bağlanmamışsa sonucu doğrudan $değişkene yaz, değilse copy
    void store(L::Variable *var, L::Value *v) {
        if (v->vkind == L::ValueKind::Instruction && !mapped_.count(v)) b_.assign(var, v);
        else b_.copyTo(var, v);
    }
    void define(const Instruction &I, L::Value *v) {
        if (I.dest) { store(vars_.at(I.dest), v); return; }
        if (auto it = initOf_.find(&I); it != initOf_.end()) { store(vars_.at(it->second), v); return; }
        if (spilled_.count(&I)) {
            auto *var = b_.var(v->type, I.name.empty() ? "s" + std::to_string(++c_.carryN) : I.name);
            if (opts_.debug) var->dbgArtificial = true; // %geçici taşıyıcısı: kaynak değişkeni değil
            store(var, v);
            vmap_[&I] = var;
            return;
        }
        if (v->vkind == L::ValueKind::Instruction && v->name.empty() && !I.name.empty()) v->name = I.name;
        vmap_[&I] = v;
        mapped_.insert(v);
    }

    // Bu komutun açılımı bloğu bölebilir mi? (temkinli; yanlış "evet" zararsızdır)
    static bool splits(const Instruction &I) {
        switch (I.op) {
        case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Rem: case Op::Neg:
        case Op::Shl: case Op::Shr:
            return I.aux->isInt();
        case Op::Conv: case Op::StringGet: case Op::ArrayNewZero: case Op::ArrayGet: case Op::ArraySet: case Op::ArrayPush: case Op::OptUnwrap:
        case Op::Retain: case Op::Release:
            return true;
        default: return false;
        }
    }

    // %geçici tanımı ile bir kullanımı arasında bölen komut varsa $değişkene taşınır
    void computeSpills(const Block &bb) {
        std::vector<int> splitBefore(bb.insts.size() + 1, 0); // [0, i) arasındaki bölen sayısı
        for (size_t i = 0; i < bb.insts.size(); ++i) splitBefore[i + 1] = splitBefore[i] + (splits(*bb.insts[i]) ? 1 : 0);
        std::unordered_map<const Instruction *, size_t> idx;
        for (size_t i = 0; i < bb.insts.size(); ++i) idx[bb.insts[i].get()] = i;
        for (size_t j = 0; j < bb.insts.size(); ++j)
            for (auto *op : bb.insts[j]->ops)
                if (op && op->vkind == ValueKind::Inst) {
                    auto *d = static_cast<const Instruction *>(op);
                    auto it = idx.find(d);
                    if (it == idx.end()) continue;
                    // (i, j] aralığında bölen komut: splitBefore[j+1] - splitBefore[i+1]
                    if (splitBefore[j + 1] - splitBefore[it->second + 1] > 0) spilled_.insert(d);
                }
    }

    // ============================================================ RC
    void retain(const Type *t, L::Value *x) {
        switch (t->kind) {
        case TypeKind::Obj: case TypeKind::Array: {
            auto *rc = b_.load(lt_.i64(), x, "rc");
            b_.store(b_.add(rc, b_.i64(1)), x);
            break;
        }
        case TypeKind::String: { // ölümsüz literal (rc < 0, salt okunur bellek) hiç yazılmaz
            x = carry(x);
            auto *rc = b_.load(lt_.i64(), x, "rc");
            when(b_.icmp(L::Pred::SGE, rc, b_.i64(0)), "retain", [&] {
                b_.store(b_.add(b_.load(lt_.i64(), x, "rc"), b_.i64(1)), x);
            });
            break;
        }
        case TypeKind::Opt: {
            x = carry(x);
            when(b_.icmp(L::Pred::NE, x, b_.null()), "retain", [&] { retain(t->elem, x); });
            break;
        }
        case TypeKind::Struct: {
            x = carry(x);
            for (size_t i = 0; i < t->def->fields.size(); ++i)
                if (t->def->fields[i].type->hasRefs()) retain(t->def->fields[i].type, b_.extractValue(x, {(unsigned)i}));
            break;
        }
        default: break;
        }
    }

    void release(const Type *t, L::Value *x) {
        switch (t->kind) {
        case TypeKind::Obj: case TypeKind::Array: case TypeKind::String: {
            x = carry(x);
            auto dec = [&] {
                auto *nrc = b_.sub(b_.load(lt_.i64(), x, "rc"), b_.i64(1));
                b_.store(nrc, x);
                // ölü: obj/array iteratif drop kuyruğuna; string'in alt nesnesi yok, doğrudan serbest
                // ölü: tüm heap türleri aynı yoldan (iteratif drop kuyruğu)
                when(b_.icmp(L::Pred::EQ, nrc, b_.i64(0)), "dead", [&] { b_.call(rtDead_, {x}); });
            };
            if (t->isString()) // ölümsüz literal (rc < 0, salt okunur bellek) hiç yazılmaz
                when(b_.icmp(L::Pred::SGE, b_.load(lt_.i64(), x, "rc"), b_.i64(0)), "release", dec);
            else dec();
            break;
        }
        case TypeKind::Opt: {
            x = carry(x);
            when(b_.icmp(L::Pred::NE, x, b_.null()), "release", [&] { release(t->elem, x); });
            break;
        }
        case TypeKind::Struct: {
            x = carry(x);
            for (size_t i = 0; i < t->def->fields.size(); ++i)
                if (t->def->fields[i].type->hasRefs()) release(t->def->fields[i].type, b_.extractValue(x, {(unsigned)i}));
            break;
        }
        default: break;
        }
    }

    // drop.<Tip>: SADECE sahip olunan alanları/elemanları release eder. Başka drop'u
    // çağırmaz (release'ler rt_release_dead kuyruğuna ekler); nesnenin belleğini runtime verir.
    L::Function *drop(const Type *t) {
        auto it = drops_.find(t);
        if (it != drops_.end()) return it->second;
        auto *f = out_->addFunction("drop." + mangle(t), lt_.voidTy(), {lt_.ptr()}, L::Linkage::Internal);
        f->args[0]->name = "p";
        f->attrs = L::FnAttr::NoInline | L::FnAttr::Cold;
        drops_[t] = f;
        dropQueue_.push_back(t);
        return f;
    }

    void defineDrop(const Type *t) {
        auto *f = drops_.at(t);
        beginFunction(f);
        loc_ = {};
        applyLoc();
        c_.base = "entry";
        auto *entry = f->addBlock("entry");
        c_.order.push_back(entry);
        enter(entry);
        L::Value *p = f->args[0].get();
        if (t->isObj()) {
            auto *lay = objLayout(t->def);
            for (size_t i = 0; i < t->def->fields.size(); ++i) {
                auto *ft = t->def->fields[i].type;
                if (!ft->hasRefs()) continue;
                auto *fp = b_.gep(lay, p, {b_.intConst(lt_.i32(), 0), b_.intConst(lt_.i32(), (int)i + 2)});
                release(ft, b_.load(ty(ft), fp));
            }
        } else if (t->isArray() && t->elem->hasRefs()) { // her elemanı bırak (veri bloğunu runtime verir)
            auto *data = carry(b_.load(lt_.ptr(), arrField(p, ARR_DATA)));
            {
                auto *len = carry(b_.load(lt_.i64(), arrField(p, ARR_LEN)));
                auto *i = b_.var(lt_.i64(), "i", b_.i64(0));
                auto *head = f->addBlock("loop"), *body = f->addBlock("body"), *done = f->addBlock("done");
                c_.order.insert(c_.order.end(), {head, body, done});
                b_.br(head);
                enter(head);
                b_.condBr(b_.icmp(L::Pred::SLT, i, len), body, done);
                enter(body);
                c_.base = "body";
                auto *e = b_.load(ty(t->elem), b_.gep(ty(t->elem), data, {i}));
                release(t->elem, e);
                b_.assign(i, b_.add(i, b_.i64(1)));
                b_.br(head);
                enter(done);
            }
        }
        b_.ret();
        endFunction();
    }

    // ============================================================ fonksiyon gövdesi
    void define(const Function &f) {
        auto *lf = funcs_.at(&f);
        beginFunction(lf);
        vmap_.clear();
        mapped_.clear();
        vars_.clear();
        spilled_.clear();
        blocks_.clear();
        for (size_t i = 0; i < f.params.size(); ++i) vmap_[f.params[i].get()] = lf->args[i].get();
        for (auto &bb : f.blocks) {
            auto *lb = lf->addBlock(bb->name);
            blocks_[bb.get()] = lb;
            c_.order.push_back(lb);
        }
        enter(blocks_[f.blocks[0].get()]);
        // $değişkenler bildirim sırasıyla; başlangıç komutları entry'nin başında çalışır
        initOf_.clear();
        for (auto &v : f.vars) {
            loc_ = v->loc;
            applyLoc();
            if (v->initInst) {
                vars_[v.get()] = b_.var(ty(v->type), v->name);
                initOf_[v->initInst] = v.get();
                inst(*v->initInst);
            } else if (v->uninit) {
                // alloca'ya hiçbir şey yazılmaz; sadece debug modunda lldb çöp göstermesin diye sıfırlanır
                vars_[v.get()] = b_.var(ty(v->type), v->name, opts_.debug ? out_->constZero(ty(v->type)) : nullptr);
            } else vars_[v.get()] = b_.var(ty(v->type), v->name, val(v->init));
            if (opts_.debug) {
                auto *lv = vars_[v.get()];
                lv->dbgType = diOf(v->type);
                lv->dbgName = v->dbgName;
                lv->dbgArtificial = v->dbgArtificial;
            }
        }
        for (auto &bb : f.blocks) {
            computeSpills(*bb);
            c_.base = bb->name;
            c_.segN = 0;
            enter(blocks_[bb.get()]);
            for (auto &I : bb->insts) {
                loc_ = I->loc;
                applyLoc();
                inst(*I);
            }
        }
        b_.clearLoc();
        endFunction();
    }

    L::Pred cmpPred(Op op, const Type *t) {
        if (t->isFloat()) {
            switch (op) {
            case Op::Eq: return L::Pred::OEQ;
            case Op::Lt: return L::Pred::OLT;
            case Op::Le: return L::Pred::OLE;
            case Op::Gt: return L::Pred::OGT;
            default: return L::Pred::OGE;
            }
        }
        bool s = t->isInt() && t->isSigned;
        switch (op) {
        case Op::Eq: return L::Pred::EQ;
        case Op::Ne: return L::Pred::NE;
        case Op::Lt: return s ? L::Pred::SLT : L::Pred::ULT;
        case Op::Le: return s ? L::Pred::SLE : L::Pred::ULE;
        case Op::Gt: return s ? L::Pred::SGT : L::Pred::UGT;
        default: return s ? L::Pred::SGE : L::Pred::UGE;
        }
    }

    // T tipinin tamsayı sınırları (LightIR sabiti olarak, `in` tipinde)
    L::Value *intConstOf(L::Type *in, __int128 v) { return out_->constInt(in, (L::u128)v); }
    static __int128 tMin(const Type *t) { return t->isSigned ? -((__int128)1 << (t->bits - 1)) : 0; }
    static __int128 tMax(const Type *t) { return t->isSigned ? ((__int128)1 << (t->bits - 1)) - 1 : ((__int128)1 << t->bits) - 1; }

    L::Value *conv(const Type *S, const Type *D, L::Value *x) {
        if (S == D) return x;
        if (S->isBool()) return D->isFloat() ? b_.cast(L::Opcode::UIToFP, x, ty(D)) : b_.zext(x, ty(D));
        if (S->isInt() && D->isInt()) {
            x = carry(x);
            L::Type *st = ty(S);
            if (D->bits >= S->bits) {
                // genişleme (veya eşit genişlik): sadece işaretli -> işaretsiz negatif olamaz,
                // eşit genişlikte işaretsiz -> işaretli üst biti dolu olamaz
                if (S->isSigned && !D->isSigned) check(b_.icmp(L::Pred::SLT, x, intConstOf(st, 0)), rt::PANIC_CONV);
                if (!S->isSigned && D->isSigned && D->bits == S->bits) check(b_.icmp(L::Pred::SLT, x, intConstOf(st, 0)), rt::PANIC_CONV);
                if (D->bits == S->bits) return x;
                return S->isSigned ? b_.sext(x, ty(D)) : b_.zext(x, ty(D));
            }
            // daraltma: değer D aralığında olmalı
            __int128 lo = tMin(D), hi = tMax(D);
            if (S->isSigned) {
                check(b_.or_(b_.icmp(L::Pred::SLT, x, intConstOf(st, lo)), b_.icmp(L::Pred::SGT, x, intConstOf(st, hi))),
                      rt::PANIC_CONV);
            } else {
                check(b_.icmp(L::Pred::UGT, x, intConstOf(st, hi)), rt::PANIC_CONV);
            }
            return b_.trunc(x, ty(D));
        }
        if (S->isInt() && D->isFloat()) return b_.cast(S->isSigned ? L::Opcode::SIToFP : L::Opcode::UIToFP, x, ty(D));
        if (S->isFloat() && D->isInt()) {
            // NaN karşılaştırmaları false döner -> panic
            x = carry(x);
            double lo = (double)tMin(D), hiEx = D->isSigned ? std::ldexp(1.0, (int)D->bits - 1) : std::ldexp(1.0, (int)D->bits);
            auto *fl = out_->constFloat(ty(S), lo), *fh = out_->constFloat(ty(S), hiEx);
            auto *ok = b_.and_(b_.fcmp(L::Pred::OGE, x, fl), b_.fcmp(L::Pred::OLT, x, fh));
            check(b_.xor_(ok, b_.i1(true)), rt::PANIC_CONV);
            return b_.cast(D->isSigned ? L::Opcode::FPToSI : L::Opcode::FPToUI, x, ty(D));
        }
        if (S->isFloat() && D->isFloat()) {
            if (D->bits > S->bits) return b_.cast(L::Opcode::FPExt, x, ty(D));
            // f64 -> f32: sonlu değer f32'ye sığmalı (inf/nan olduğu gibi geçer)
            x = carry(x);
            auto *ax = b_.intrinsic(L::Intrin::FAbs, {x});
            auto *big = b_.fcmp(L::Pred::OGT, ax, out_->constFloat(ty(S), (double)FLT_MAX));
            auto *fin = b_.fcmp(L::Pred::ONE, ax, out_->constFloat(ty(S), __builtin_inf()));
            check(b_.and_(big, fin), rt::PANIC_CONV);
            return b_.cast(L::Opcode::FPTrunc, x, ty(D));
        }
        return x;
    }

    L::Value *i32c(int v) { return b_.intConst(lt_.i32(), v); }
    L::Value *fieldPtr(const TypeDef *d, L::Value *p, int field) { return b_.gep(objLayout(d), p, {i32c(0), i32c(field + 2)}); }
    enum ArrSlot { ARR_LEN = 2, ARR_CAP = 3, ARR_DATA = 4 };
    L::Value *arrField(L::Value *a, int k) { return b_.gep(arrHdr(), a, {i32c(0), i32c(k)}); }

    // Tipin drop fonksiyonu adresi; bırakılacak bir şeyi yoksa null (runtime sadece belleği verir)
    L::Value *dropFnOrNull(const Type *t) {
        bool any = false;
        if (t->isObj())
            for (auto &f : t->def->fields) any |= f.type->hasRefs();
        if (t->isArray()) any = t->elem->hasRefs();
        return any ? (L::Value *)out_->funcAddr(drop(t)) : b_.null();
    }

    // dizi erişiminde sınır kontrolü: işaretsiz karşılaştırma negatif indeksi de yakalar
    void boundsCheck(L::Value *a, L::Value *i) {
        auto *len = b_.load(lt_.i64(), arrField(a, ARR_LEN), "len");
        check(b_.icmp(L::Pred::UGE, i, len), rt::PANIC_BOUNDS);
    }
    L::Value *elemPtr(const Type *elem, L::Value *a, L::Value *i) {
        auto *data = b_.load(lt_.ptr(), arrField(a, ARR_DATA), "data");
        return b_.gep(ty(elem), data, {i});
    }

    void inst(const Instruction &I) {
        auto op = [&](size_t k) { return val(I.ops[k]); };
        const Type *T = I.aux;
        switch (I.op) {
        // ---- aritmetik
        case Op::Add: case Op::Sub: case Op::Mul: {
            if (T->isFloat()) {
                L::Opcode fo = I.op == Op::Add ? L::Opcode::FAdd : I.op == Op::Sub ? L::Opcode::FSub : L::Opcode::FMul;
                define(I, fo == L::Opcode::FAdd ? b_.fadd(op(0), op(1)) : fo == L::Opcode::FSub ? b_.fsub(op(0), op(1)) : b_.fmul(op(0), op(1)));
                break;
            }
            static const L::Intrin S[] = {L::Intrin::SAddOv, L::Intrin::SSubOv, L::Intrin::SMulOv};
            static const L::Intrin U[] = {L::Intrin::UAddOv, L::Intrin::USubOv, L::Intrin::UMulOv};
            int k = I.op == Op::Add ? 0 : I.op == Op::Sub ? 1 : 2;
            auto *r = b_.intrinsic(T->isSigned ? S[k] : U[k], {op(0), op(1)});
            auto *v = carry(b_.extractValue(r, {0}));
            check(b_.extractValue(r, {1}), rt::PANIC_OVERFLOW);
            define(I, v);
            break;
        }
        case Op::Div: case Op::Rem: {
            bool div = I.op == Op::Div;
            if (T->isFloat()) { define(I, div ? b_.fdiv(op(0), op(1)) : b_.frem(op(0), op(1))); break; }
            auto *a = carry(op(0)), *d = carry(op(1));
            L::Type *lt = ty(T);
            check(b_.icmp(L::Pred::EQ, d, intConstOf(lt, 0)), rt::PANIC_DIV_ZERO);
            if (T->isSigned)
                check(b_.and_(b_.icmp(L::Pred::EQ, a, intConstOf(lt, tMin(T))), b_.icmp(L::Pred::EQ, d, intConstOf(lt, -1))),
                      rt::PANIC_DIV_ZERO);
            define(I, T->isSigned ? (div ? b_.sdiv(a, d) : b_.srem(a, d)) : (div ? b_.udiv(a, d) : b_.urem(a, d)));
            break;
        }
        case Op::Neg: {
            if (T->isFloat()) { define(I, b_.fneg(op(0))); break; }
            auto *r = b_.intrinsic(L::Intrin::SSubOv, {intConstOf(ty(T), 0), op(0)});
            auto *v = carry(b_.extractValue(r, {0}));
            check(b_.extractValue(r, {1}), rt::PANIC_OVERFLOW);
            define(I, v);
            break;
        }
        case Op::AddWrap: define(I, b_.add(op(0), op(1))); break;
        case Op::SubWrap: define(I, b_.sub(op(0), op(1))); break;
        case Op::MulWrap: define(I, b_.mul(op(0), op(1))); break;
        case Op::And: define(I, b_.and_(op(0), op(1))); break;
        case Op::Or: define(I, b_.or_(op(0), op(1))); break;
        case Op::Xor: define(I, b_.xor_(op(0), op(1))); break;
        case Op::Not: define(I, b_.xor_(op(0), T->isBool() ? b_.i1(true) : intConstOf(ty(T), -1))); break;
        case Op::Shl: case Op::Shr: {
            auto *a = carry(op(0)), *s = carry(op(1));
            check(b_.icmp(L::Pred::UGE, s, intConstOf(ty(T), T->bits)), rt::PANIC_SHIFT);
            define(I, I.op == Op::Shl ? b_.shl(a, s) : (T->isSigned ? b_.ashr(a, s) : b_.lshr(a, s)));
            break;
        }
        // ---- karşılaştırma
        case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge:
            if (T->isFloat() && I.op == Op::Ne) // IEEE: NaN != x her zaman true
                define(I, b_.xor_(b_.fcmp(L::Pred::OEQ, op(0), op(1)), b_.i1(true)));
            else if (T->isFloat()) define(I, b_.fcmp(cmpPred(I.op, T), op(0), op(1)));
            else define(I, b_.icmp(cmpPred(I.op, T), op(0), op(1)));
            break;
        case Op::Conv: define(I, conv(T, I.type, op(0))); break;
        case Op::Copy: define(I, op(0)); break;
        case Op::Select: define(I, b_.select(op(0), op(1), op(2))); break;

        // ---- struct / obj (ASLA çağrı değil: derleme zamanı yerleşimi)
        case Op::StructNew: {
            L::Value *s = out_->constZero(ty(T));
            for (size_t k = 0; k < I.ops.size(); ++k) s = b_.insertValue(s, op(k), {(unsigned)I.fieldOrder[k]});
            define(I, s);
            break;
        }
        case Op::ObjNew: {
            auto *lay = objLayout(T->def);
            auto *p = b_.call(rtNew_, {desc(T), sizeOf(lay)}); // rc = 1 (sahipli), desc yazılı
            for (size_t k = 0; k < I.ops.size(); ++k) b_.store(op(k), fieldPtr(T->def, p, I.fieldOrder[k]));
            define(I, p);
            break;
        }
        case Op::FieldGet:
            if (T->isStruct()) define(I, b_.extractValue(op(0), {(unsigned)I.field}));
            else define(I, b_.load(ty(I.type), fieldPtr(T->def, op(0), I.field)));
            break;
        case Op::FieldSet:
            if (T->isStruct()) {
                auto *v = vars_.at(static_cast<const Var *>(I.ops[0]));
                store(v, b_.insertValue(v, op(1), {(unsigned)I.field}));
            } else b_.store(op(1), fieldPtr(T->def, op(0), I.field));
            break;

        // ---- string
        case Op::StringConst: define(I, stringConst(I.str)); break;
        case Op::StringLen: define(I, b_.load(lt_.i64(), b_.gep(strHdr(), op(0), {i32c(0), i32c(2)}))); break;
        case Op::StringGet: { // bayt okuma, sınır kontrollü (negatif indeks de yakalanır)
            auto *s = carry(op(0)), *i = carry(op(1));
            auto *len = b_.load(lt_.i64(), b_.gep(strHdr(), s, {i32c(0), i32c(2)}), "len");
            check(b_.icmp(L::Pred::UGE, i, len), rt::PANIC_BOUNDS);
            define(I, b_.load(lt_.i8(), b_.gep(strHdr(), s, {i32c(0), i32c(3), i})));
            break;
        }
        case Op::StringConcat: define(I, b_.call(rtConcat_, {op(0), op(1)})); break;
        case Op::StringEq: define(I, b_.icmp(L::Pred::NE, b_.call(rtStrEq_, {op(0), op(1)}), b_.i64(0))); break;

        // ---- array (her erişim sınır kontrollü)
        case Op::ArrayNew:
            define(I, b_.call(rtArrNew_, {desc(const_cast<TypeContext &>(hm_.types).arrayTy(const_cast<Type *>(T))), op(0)}));
            break;
        case Op::ArrayNewZero: {
            // n < 0 ve n * sizeof(T) taşması konumlu panic; sıfırlama runtime'da (calloc), döngüyle değil
            auto *n = carry(op(0));
            check(b_.icmp(L::Pred::SLT, n, b_.i64(0)), rt::PANIC_CAPACITY);
            auto *r = b_.intrinsic(L::Intrin::UMulOv, {n, sizeOf(ty(T))});
            check(b_.extractValue(r, {1}), rt::PANIC_CAPACITY);
            define(I, b_.call(rtArrNewZero_, {desc(const_cast<TypeContext &>(hm_.types).arrayTy(const_cast<Type *>(T))), n}));
            break;
        }
        case Op::ArrayLen: define(I, b_.load(lt_.i64(), arrField(op(0), ARR_LEN))); break;
        case Op::ArrayGet: {
            auto *a = carry(op(0)), *i = carry(op(1));
            boundsCheck(a, i);
            define(I, b_.load(ty(T), elemPtr(T, a, i)));
            break;
        }
        case Op::ArraySet: {
            auto *a = carry(op(0)), *i = carry(op(1)), *v = carry(op(2));
            boundsCheck(a, i);
            b_.store(v, elemPtr(T, a, i));
            break;
        }
        case Op::ArrayPush: {
            auto *a = carry(op(0)), *v = carry(op(1));
            auto *len = b_.load(lt_.i64(), arrField(a, ARR_LEN), "len");
            auto *cap = b_.load(lt_.i64(), arrField(a, ARR_CAP), "cap");
            when(b_.icmp(L::Pred::EQ, len, cap), "grow", [&] { b_.call(rtArrGrow_, {a}); }, L::BranchHint::Unlikely);
            auto *n = b_.load(lt_.i64(), arrField(a, ARR_LEN), "len");
            b_.store(v, elemPtr(T, a, n));
            b_.store(b_.add(n, b_.i64(1)), arrField(a, ARR_LEN));
            break;
        }

        // ---- opt (null sadece burada)
        case Op::OptNone: define(I, b_.null()); break;
        case Op::OptSome: define(I, op(0)); break;
        case Op::OptIs: define(I, b_.icmp(L::Pred::NE, op(0), b_.null())); break;
        case Op::OptUnwrap: {
            auto *x = carry(op(0));
            check(b_.icmp(L::Pred::EQ, x, b_.null()), rt::PANIC_UNWRAP);
            define(I, x);
            break;
        }

        // ---- RC
        case Op::Retain: retain(T, op(0)); break;
        case Op::Release: release(T, op(0)); break;
        case Op::Init: store(vars_.at(static_cast<Var *>(I.ops[0])), op(1)); break;

        // ---- fonksiyonlar
        case Op::FnRef: define(I, out_->funcAddr(funcs_.at(I.callee))); break;
        case Op::Call: case Op::CallIndirect: {
            std::vector<L::Value *> args;
            size_t from = I.op == Op::Call ? 0 : 1;
            for (size_t k = from; k < I.ops.size(); ++k) args.push_back(op(k));
            L::Value *r;
            if (I.op == Op::Call) r = b_.call(funcs_.at(I.callee), args);
            else {
                std::vector<L::Type *> ps;
                for (auto *p : I.ops[0]->type->params) ps.push_back(ty(p));
                r = b_.callIndirect(lt_.funcTy(ty(I.type), ps), op(0), args);
            }
            if (!I.type->isVoid() && (I.dest || !I.name.empty() || initOf_.count(&I))) define(I, r);
            break;
        }
        // ---- terminator
        case Op::Ret:
            if (I.ops.empty()) b_.ret();
            else b_.ret(op(0));
            break;
        case Op::Br: b_.br(blocks_.at(I.blocks[0])); break;
        case Op::CondBr: b_.condBr(op(0), blocks_.at(I.blocks[0]), blocks_.at(I.blocks[1])); break;
        case Op::Unreachable: b_.unreachable(); break;
        }
    }
};

} // namespace

std::unique_ptr<lir::Module> lower(const Module &m, const LowerOptions &o) { return Lowerer(m, o).run(); }

} // namespace saqut::hir

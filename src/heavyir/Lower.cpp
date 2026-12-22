#include "heavyir/Lower.h"

#include "compiler/CompilerMutation.h"
#include "heavyir/CycleAnalysis.h"
#include "runtime/Experiment.h"

#include "lightir/Builder.h"
#include "runtime/config.h"
#include "runtime/cycles.h"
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
        : hm_(m), opts_(o), cycles_(m), out_(std::make_unique<L::Module>(m.name)), b_(*out_),
          lt_(out_->types) {}

    std::unique_ptr<L::Module> run() {
        if (opts_.debug)
            for (auto &f : hm_.files)
                out_->addFile(f); // file indices are exactly the same
        declareRuntime();
        // module-level variables: one zero-initialized static each; the prefix keeps them apart
        // from functions with the same name
        // (B4) the globals of an isolate live in a block of its own: one struct, a field per
        // global, so the offsets are compile-time constants; the runtime allocates the block when
        // @main starts
        std::vector<L::Type *> globalTypes;
        for (auto &g : hm_.globals()) {
            globalIndex_[g.get()] =
                compiler::compilerMutation() == 178
                    ? 0
                    : (unsigned)globalTypes.size(); // mutation 178: one offset for all globals
            globalTypes.push_back(ty(g->type));
        }
        if (!globalTypes.empty())
            globalsTy_ = lt_.structTy(globalTypes, "isolate.globals");
        // functions first: a descriptor's function tables hold their addresses
        for (auto &f : hm_.functions())
            declare(*f);
        // The descriptor of every defined obj/struct type is always produced (even if unused)
        for (auto &d : hm_.types.defs())
            desc(d->type);
        for (auto &f : hm_.functions())
            if (!f->isExtern)
                define(*f);
        // drop functions are queued as they are needed (nested types may produce new ones)
        while (!dropQueue_.empty()) {
            auto *t = dropQueue_.front();
            dropQueue_.pop_front();
            defineDrop(t);
        }
        if (opts_.debug)
            emitSaqutDebug();
        return std::move(out_);
    }

  private:
    const Module &hm_;
    LowerOptions opts_;
    CycleAnalysis cycles_;
    std::unordered_map<const Type *, bool> candidateCache_;
    std::unordered_map<const Type *, L::DIType *> di_;
    std::unordered_map<std::string, L::DIType *> diBasic_;
    std::unordered_map<const TypeDef *, L::DIType *> diDef_;
    L::DIType *diString_ = nullptr;

    // ============================================================ debug type model (only when
    // debug is on)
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
    // composite type of an obj/struct definition (visible name; class_type if the visible kind is
    // "class")
    L::DIType *diDef(const TypeDef *d) {
        auto it = diDef_.find(d);
        if (it != diDef_.end())
            return it->second;
        auto *t = out_->addDIType(L::DIType::Kind::Struct);
        diDef_[d] = t;
        t->name = d->dbgName.empty() ? d->name : d->dbgName;
        t->isClass = d->dbgKind == "class";
        t->layout = d->isObj ? objLayout(d) : ty(d->type);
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
    L::DIType *diStringStruct() {
        if (diString_)
            return diString_;
        diString_ = out_->addDIType(L::DIType::Kind::Struct);
        diString_->name = "string";
        diString_->layout = strHdr();
        auto *bytes = out_->addDIType(L::DIType::Kind::FlexArray);
        bytes->target = diBasic("char", 8, L::DIType::Enc::Char);
        diString_->members = {{"__rc", 0, diBasic("i64", 64, L::DIType::Enc::Signed), true},
                              {"__desc", 1, diPtr(nullptr), true},
                              {"len", 2, diBasic("i64", 64, L::DIType::Enc::Signed), false},
                              {"letters", 3, diBasic("i64", 64, L::DIType::Enc::Signed), false},
                              {"bytes", 4, bytes, false}};
        return diString_;
    }
    // HeavyIR type -> debug type of the variable/field
    L::DIType *diOf(const Type *t) {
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
            break;              // the object's own desc names its type
        case TypeKind::Bound: { // { fn, env }: two addresses
            r = out_->addDIType(L::DIType::Kind::Struct);
            r->name = t->str();
            r->layout = ty(t);
            r->members = {{"fn", 0, diPtr(nullptr), false}, {"env", 1, diPtr(nullptr), false}};
            break;
        }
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

    // .saqut_debug v1: language-specific information that does not fit in DWARF
    // (docs/heavyir-debug.md)
    //   { [8 x i8] "SQDBG\0\0\0", i32 version = 1, i32 typeCount, i32 fnCount, i32 pad,
    //     typeCount x { ptr dwarfName, ptr langKind, ptr desc, ptr irName },
    //     fnCount   x { ptr dwarfName, ptr langKind, ptr linkageName, ptr ownerDwarfName } }
    void emitSaqutDebug() {
        std::vector<L::Type *> ft{lt_.arrayTy(lt_.i8(), 8), lt_.i32(), lt_.i32(), lt_.i32(),
                                  lt_.i32()};
        std::vector<L::Value *> fe{out_->constBytes(std::string("SQDBG\0\0\0", 8)), i32k(1),
                                   nullptr, nullptr, i32k(0)};
        unsigned nt = 0, nf = 0, sn = 0;
        auto cstr = [&](const std::string &v) {
            return out_->addString("saqut_debug.s" + std::to_string(++sn), v, true);
        };
        auto ptrs = [&](int n) {
            for (int i = 0; i < n; ++i)
                ft.push_back(lt_.ptr());
        };
        for (auto &d : hm_.types.defs()) {
            ptrs(4);
            fe.push_back(cstr(d->dbgName.empty() ? d->name : d->dbgName));
            fe.push_back(cstr(d->dbgKind));
            fe.push_back(desc(d->type));
            fe.push_back(cstr(d->name));
            ++nt;
        }
        for (auto &f : hm_.functions()) {
            if (f->isExtern || (f->dbgName.empty() && f->dbgKind.empty() && !f->dbgOwner))
                continue;
            ptrs(4);
            fe.push_back(cstr(f->dbgName.empty() ? f->name : f->dbgName));
            fe.push_back(cstr(f->dbgKind));
            fe.push_back(cstr(f->name));
            fe.push_back(f->dbgOwner
                             ? (L::Value *)cstr(f->dbgOwner->dbgName.empty() ? f->dbgOwner->name
                                                                             : f->dbgOwner->dbgName)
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
    L::Function *rtNew_, *rtPanic_, *rtConcat_, *rtStrEq_, *rtArrNew_, *rtArrNewZero_,
        *rtArrNewUninit_, *rtArrReserve_, *memchr_, *rtArrGrow_, *rtDead_, *rtHandleDestroy_,
        *rtFrozenRetain_{}, *rtFrozenRelease_{}, *rtCandidate_, *rtWeakNew_, *rtWeakGet_,
        *rtExpRetain_ = nullptr, *rtExpRelease_ = nullptr;
    L::Global *rtDescString_ = nullptr;
    const Var *stampVar_ = nullptr; // the stamp of the release being lowered
    L::Type *descTy_ = nullptr;
    std::unordered_map<const Type *, L::Global *> descs_;
    std::unordered_map<unsigned, L::Global *> fileStr_;
    unsigned strN_ = 0;
    std::unordered_map<const Type *, L::Function *> drops_;
    std::deque<const Type *> dropQueue_;

    // ---- per-function context
    struct Ctx {
        L::Function *lf = nullptr;
        std::vector<L::BasicBlock *> order; // hot blocks (text order)
        std::vector<L::BasicBlock *> cold;  // panic blocks (at the end)
        size_t pos = 0;                     // the current segment within order
        std::string base;                   // name of the current HeavyIR block
        unsigned segN = 0, carryN = 0, coldN = 0;
    } c_;
    std::unordered_map<const Value *, L::Value *> vmap_; // %param, %temporary (not split)
    std::unordered_set<const L::Value *> mapped_;        // LightIR values bound to a HeavyIR value
    std::unordered_map<const Var *, L::Variable *> vars_;
    // $variables whose address is taken (var_ref): they live in a frame slot; the LightIR $variable
    // holds the slot's address and every read/write goes through load/store
    std::unordered_map<const Var *, L::Variable *> slots_;
    std::unordered_map<const FnTable *, L::Global *> shapes_;
    std::unordered_map<const GlobalVariable *, unsigned>
        globalIndex_; // field of the isolate globals struct
    L::Type *globalsTy_ = nullptr;
    L::Function *rtGlobalsInit_ = nullptr;
    L::Function *rtYieldPreempted_ = nullptr;
    L::Value *globalsBlock_ = nullptr; // the isolate globals block of the function being lowered
    L::Value *threadMemory_ = nullptr; // the running thread's memory record, read at function entry
    L::Function *rtTableFunctions_ = nullptr;
    std::unordered_set<const Instruction *> spilled_;
    std::unordered_map<const Instruction *, const Var *>
        initOf_; // $variable initial instruction -> variable
    std::unordered_map<const Block *, L::BasicBlock *> blocks_;
    SrcLoc loc_;

    // ============================================================ types
    L::Type *ty(const Type *t) {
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
    L::Type *objLayout(const TypeDef *d) {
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
    L::Type *strHdr() {
        return strHdr_ ? strHdr_
                       : strHdr_ = lt_.structTy(
                             {lt_.i64(), lt_.ptr(), lt_.i64(), lt_.i64(), lt_.arrayTy(lt_.i8(), 0)},
                             "rt.string");
    }
    L::Type *arrHdr() {
        return arrHdr_ ? arrHdr_
                       : arrHdr_ = lt_.structTy(
                             {lt_.i64(), lt_.ptr(), lt_.i64(), lt_.i64(), lt_.ptr()}, "rt.array");
    }

    // sizeof(T): a LightIR constant; its value is computed by LLVM's DataLayout
    L::Value *sizeOf(L::Type *t) { return out_->sizeOf(t); }

    // The address of a global in the running isolate's block: sp & ~(stack alignment) is the thread
    // record, whose second word is the isolate, whose first word is the globals block
    // (runtime/isolate.h). The block pointer is read once per function, at its entry (a green
    // thread never changes isolate), so the optimizer sees an ordinary invariant pointer and keeps
    // a hot global in a register. The running thread's record, at the aligned base of its stack
    // (runtime/isolate.h).
    L::Value *threadRecord() {
        auto *sp = b_.intrinsic(L::Intrin::StackPointer, {});
        return b_.intToPtr(
            b_.and_(b_.ptrToInt(sp), b_.i64(~(int64_t)(rt::config::kStackAlignBytes - 1))));
    }
    // The running thread's memory record: fixed for a thread's life, so one load per function is
    // enough (an unused one is removed by the optimizer).
    L::Value *threadMemory() {
        return b_.load(lt_.ptr(), b_.gep(lt_.i8(), threadRecord(), {b_.i64(40)}), "memory",
                       L::Ordering::NotAtomic, L::MemoryClass::IsolateRecord);
    }
    // The collector's epoch of that memory (K-109, ADR-9/1): its first word.
    L::Value *epoch() { return b_.load(lt_.i64(), threadMemory_, "epoch"); }
    L::Value *globalsBlock() {
        auto *isolate = b_.load(lt_.ptr(), b_.gep(lt_.i8(), threadRecord(), {b_.i64(8)}), "isolate",
                                L::Ordering::NotAtomic, L::MemoryClass::IsolateRecord);
        return b_.load(lt_.ptr(), isolate, "globals", L::Ordering::NotAtomic,
                       L::MemoryClass::IsolateRecord);
    }
    L::Value *globalAddress(const GlobalVariable *g) {
        return b_.gep(globalsTy_, globalsBlock_, {b_.i64(0), b_.i32((int32_t)globalIndex_.at(g))});
    }
    bool usesGlobals(const Function &f) const {
        for (auto &bb : f.blocks)
            for (auto &I : bb->insts)
                if (I->op == Op::GlobalLoad || I->op == Op::GlobalStore)
                    return true;
        for (auto &v : f.vars)
            if (v->initInst &&
                (v->initInst->op == Op::GlobalLoad || v->initInst->op == Op::GlobalStore))
                return true;
        return false;
    }

    std::string mangle(const Type *t) {
        std::string s = t->str(), o;
        for (char ch : s)
            o += (isalnum((unsigned char)ch) || ch == '_')
                     ? ch
                     : (ch == '<' ? '.' : (ch == '>' ? '_' : '_'));
        return o;
    }

    // ============================================================ declarations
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
        rtArrNewUninit_ = ext("rt_array_new_uninit", p, {p, i64});
        rtArrReserve_ = ext("rt_array_reserve", v, {p, i64});
        memchr_ = ext("memchr", p, {p, i32, i64});
        rtArrGrow_ = ext("rt_array_grow", v, {p});
        rtTableFunctions_ = ext("rt_table_functions", p, {p, p});
        rtDead_ = ext("rt_release_dead", v, {p});
        rtHandleDestroy_ = ext("rt_handle_destroy", v, {p});
        if (!hm_.shareable
                 .empty()) { // no `share`: the module lowers as if frozen values did not exist
            rtFrozenRetain_ = ext("rt_frozen_retain", v, {p});
            rtFrozenRelease_ = ext("rt_frozen_release", v, {p});
        }
        rtCandidate_ = ext("rt_cc_candidate", v, {p});
        rtGlobalsInit_ = ext("rt_isolate_globals", v, {i64});
        rtYieldPreempted_ = ext("rt_yield_preempted", v,
                                {}); // no attributes: the optimizer assumes it touches anything
        rtWeakNew_ = ext("rt_weak_new", p, {p});
        rtWeakGet_ = ext("rt_weak_get", p, {p});
        if (experiment::countRc()) { // T-0 experiment: counters called from every real counter
                                     // write
            rtExpRetain_ = ext("rt_exp_retain", v, {});
            rtExpRelease_ = ext("rt_exp_release", v, {});
        }
        rtDescString_ = out_->addGlobal("rt_desc_string", descTy(), true);
        rtDescString_->linkage = L::Linkage::Extern;
    }
    void declare(const Function &f) {
        std::vector<L::Type *> ps;
        for (auto &p : f.params)
            ps.push_back(ty(p->type));
        auto *lf = out_->addFunction(f.name, ty(f.retType), ps,
                                     f.isExtern ? L::Linkage::Extern : L::Linkage::Export);
        for (size_t i = 0; i < f.params.size(); ++i)
            lf->args[i]->name = f.params[i]->name;
        if (f.alwaysInline)
            lf->attrs |= L::FnAttr::AlwaysInline;
        if (opts_.debug) {
            lf->loc = {f.loc.file, f.loc.line, f.loc.col};
            lf->dbgName = f.dbgName;
            lf->dbgOwner = f.dbgOwner ? diDef(f.dbgOwner) : nullptr;
            lf->dbgSelf = f.dbgSelf;
            lf->dbgRet = diOf(f.retType);
            for (auto &p : f.params)
                lf->dbgParams.push_back(diOf(p->type));
        }
        funcs_[&f] = lf;
    }

    // ============================================================ segment / control helpers
    void beginFunction(L::Function *lf) {
        c_ = Ctx{};
        c_.lf = lf;
    }
    void endFunction() {
        // order the blocks: the hot path in text order, panic blocks at the end
        std::vector<L::BasicBlock *> want = c_.order;
        want.insert(want.end(), c_.cold.begin(), c_.cold.end());
        std::vector<std::unique_ptr<L::BasicBlock>> sorted;
        for (auto *bb : want)
            for (auto &own : c_.lf->blocks)
                if (own.get() == bb)
                    sorted.push_back(std::move(own));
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
            if (c_.order[i] == bb)
                c_.pos = i;
    }
    void applyLoc() {
        if (opts_.debug && loc_.valid())
            b_.setLoc(loc_.file, loc_.line, loc_.col);
        else
            b_.clearLoc();
    }

    // Move a LightIR value that must survive a split into a $variable (mem2reg removes it).
    L::Value *carry(L::Value *v) {
        if (v->isConstant() || v->vkind == L::ValueKind::Argument ||
            v->vkind == L::ValueKind::Variable)
            return v;
        auto *var = b_.var(v->type, "c" + std::to_string(++c_.carryN));
        if (opts_.debug)
            var->dbgArtificial = true; // compiler temporary: invisible in the debugger
        b_.copyTo(var, v);             // v may be used elsewhere too: always an explicit copy
        return var;
    }

    L::Value *fileName(unsigned file) {
        if (!file || file > hm_.files.size())
            return b_.null();
        auto &g = fileStr_[file];
        if (!g)
            g = out_->addString("file." + std::to_string(file), hm_.files[file - 1], true);
        return g;
    }

    // If `fail` is true, panic: br fail ? panic : continue (!unlikely). Moves on to the
    // continuation block.
    void check(L::Value *fail, rt::PanicCode code) {
        auto *pb = c_.lf->addBlock("panic." + std::to_string(++c_.coldN));
        c_.cold.push_back(pb);
        auto *cont = newSeg("");
        b_.condBr(fail, pb, cont, L::BranchHint::Unlikely);
        b_.setInsertPoint(pb);
        b_.call(rtPanic_, {b_.intConst(lt_.i32(), code), fileName(loc_.file),
                           b_.intConst(lt_.i32(), (int32_t)loc_.line),
                           b_.intConst(lt_.i32(), (int32_t)loc_.col)});
        b_.unreachable();
        enter(cont);
    }

    // If `cond` is true run the `then` body, then continue (e.g. a drop call, growth)
    template <typename F>
    void when(L::Value *cond, const char *tag, F then, L::BranchHint h = L::BranchHint::None) {
        auto *tb = newSeg(tag);
        c_.pos++; // tb is current now; the continuation block comes after it
        auto *cont = newSeg("");
        c_.pos--;
        b_.condBr(cond, tb, cont, h);
        enter(tb);
        then();
        b_.br(cont);
        enter(cont);
    }

    // ============================================================ values
    L::Value *constant(const Value *v) {
        switch (v->vkind) {
        case ValueKind::ConstInt:
            return out_->constInt(ty(v->type), static_cast<const ConstInt *>(v)->value);
        case ValueKind::ConstFloat:
            return out_->constFloat(ty(v->type), static_cast<const ConstFloat *>(v)->value);
        case ValueKind::ConstBool:
            return out_->constBool(static_cast<const ConstBool *>(v)->value);
        case ValueKind::ConstNull:
            return out_->constNull();
        case ValueKind::ConstZero:
            return out_->constZero(ty(v->type));
        case ValueKind::ConstStr:
            return stringConst(static_cast<const ConstStr *>(v)->text);
        default:
            return nullptr;
        }
    }

    // The letters of a text: every byte that is not a continuation byte (10xxxxxx) starts one; the
    // same definition as the std `letterCount`, also for invalid UTF-8.
    static int64_t letterCountOf(const std::string &s) {
        int64_t count = 0;
        for (unsigned char c : s)
            if ((c & 0xC0) != 0x80)
                ++count;
        return count;
    }

    // Immortal string literal: { rc = -1, desc = rt_desc_string, len, letters, bytes } a read-only
    // global
    L::Value *stringConst(const std::string &s) {
        auto *t = lt_.structTy(
            {lt_.i64(), lt_.ptr(), lt_.i64(), lt_.i64(),
             lt_.arrayTy(lt_.i8(), s.size() + rt::kStringTailBytes)}); // + NUL and 3 more zeros
        auto *g = out_->addGlobal("str." + std::to_string(++strN_), t, true);
        g->elems = {out_->constInt(lt_.i64(), (L::u128)(__int128)rt::RT_IMMORTAL), rtDescString_,
                    out_->constInt(lt_.i64(), s.size()),
                    out_->constInt(lt_.i64(), letterCountOf(s)),
                    out_->constBytes(s + std::string(rt::kStringTailBytes, '\0'))};
        return g;
    }

    // ============================================================ type descriptors (rt.h)
    // rt.typedesc = { i32 version, i32 kind, ptr name, i64 size, ptr drop, ptr elem,
    //                 i32 elemCode, i32 fieldCount, ptr fields, i64 elemSize }
    L::Type *descTy() {
        if (!descTy_)
            descTy_ = lt_.structTy({lt_.i32(), lt_.i32(), lt_.ptr(), lt_.i64(), lt_.ptr(),
                                    lt_.ptr(), lt_.i32(), lt_.i32(), lt_.ptr(), lt_.i64(),
                                    lt_.i32(), lt_.i32(), lt_.ptr()},
                                   "rt.typedesc");
        return descTy_;
    }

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
    // target descriptor of REF/OPT/STRUCT fields; null for the others
    L::Value *targetDesc(const Type *t) {
        if (t->isAnyObj() || (t->isOpt() && t->elem->isAnyObj()))
            return out_->constNull(); // only the object knows
        if (t->isRef() || t->isStruct())
            return desc(t);
        if (t->isOpt())
            return desc(t->elem);
        return out_->constNull();
    }
    L::Value *i32k(uint32_t v) { return out_->constInt(lt_.i32(), v); }
    L::Value *i64k(int64_t v) { return out_->constInt(lt_.i64(), (L::u128)(__int128)v); }

    // The single descriptor of a type (a heap type or a struct). The global is created first, then
    // filled: this is how self-referencing types (obj Node { next: opt<Node> }) are resolved.
    L::Global *desc(const Type *t) {
        if (t->isString())
            return rtDescString_;
        auto it = descs_.find(t);
        if (it != descs_.end())
            return it->second;
        std::string m = mangle(t);
        auto *g = out_->addGlobal("desc." + m, descTy(), true);
        g->linkage = L::Linkage::Export; // a visible symbol: the debugger / .saqut_debug / tests
                                         // find it by name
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
            // obj: fields come after the header ({rc, desc}); struct: directly
            L::Type *lay = t->isObj() ? objLayout(t->def) : ty(t);
            unsigned base = t->isObj() ? 2 : 0;
            size = sizeOf(lay);
            fieldCount = (uint32_t)t->def->fields.size();
            if (fieldCount) {
                // FieldDesc array = { ptr name, i64 offset, ptr type, i32 code, i32 flags } x N
                // (as a plain struct: the same layout in memory as FieldDesc[N])
                std::vector<L::Type *> ft;
                std::vector<L::Value *> fe;
                for (unsigned i = 0; i < fieldCount; ++i) {
                    auto &f = t->def->fields[i];
                    ft.insert(ft.end(), {lt_.ptr(), lt_.i64(), lt_.ptr(), lt_.i32(), lt_.i32()});
                    fe.push_back(
                        out_->addString("desc." + m + ".f" + std::to_string(i), f.name, true));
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
        L::Value *dropFn =
            kind == rt::KIND_STRUCT ? (L::Value *)out_->constNull() : dropFnOrNull(t);
        L::Value *tables = out_->constNull();
        uint32_t tableCount = t->isObj() ? (uint32_t)t->def->tables.size() : 0;
        if (tableCount)
            tables = functionTables(*t->def, m);
        g->elems = {i32k(rt::TYPEDESC_VERSION),
                    i32k(kind),
                    name,
                    size,
                    dropFn,
                    elem,
                    i32k(elemCode),
                    i32k(fieldCount),
                    fields,
                    elemSize,
                    i32k(tableCount),
                    i32k((cycles_.mayCycle(t) ? rt::TYPEDESC_MAY_CYCLE : 0) |
                         (t->isObj() && t->def->atomicRc ? rt::TYPEDESC_HANDLE : 0)),
                    tables};
        return g;
    }

    // TableDesc[N] = { ptr shape, ptr functions } x N; functions = ptr[slots] (rt.h)
    L::Global *functionTables(const TypeDef &d, const std::string &m) {
        std::vector<L::Type *> tt;
        std::vector<L::Value *> te;
        for (size_t i = 0; i < d.tables.size(); ++i) {
            auto &impl = d.tables[i];
            std::vector<L::Type *> ft;
            std::vector<L::Value *> fe;
            for (auto *f : impl.functions) {
                ft.push_back(lt_.ptr());
                fe.push_back(out_->funcAddr(funcs_.at(f)));
            }
            auto *fg =
                out_->addGlobal("desc." + m + ".t" + std::to_string(i), lt_.structTy(ft), true);
            fg->elems = std::move(fe);
            tt.insert(tt.end(), {lt_.ptr(), lt_.ptr()});
            te.push_back(tableShape(impl.table));
            te.push_back(fg);
        }
        auto *g = out_->addGlobal("desc." + m + ".tables", lt_.structTy(tt), true);
        g->elems = std::move(te);
        return g;
    }
    // The identity of a table shape: a read-only global holding its name; only its address matters
    L::Global *tableShape(const FnTable *t) {
        auto &g = shapes_[t];
        if (!g)
            g = out_->addString("fntable." + t->name, t->name, true);
        return g;
    }

    L::Value *val(const Value *v) {
        if (v->isConstant())
            return constant(v);
        if (v->vkind == ValueKind::Var) {
            auto *var = static_cast<const Var *>(v);
            if (auto it = slots_.find(var); it != slots_.end())
                return b_.load(ty(var->type), it->second);
            return vars_.at(var);
        }
        return vmap_.at(v);
    }
    // Writing a $variable: straight into it, or through its slot when its address is taken
    void writeVar(const Var *var, L::Value *v) {
        if (auto it = slots_.find(var); it != slots_.end()) {
            b_.store(v, it->second);
            return;
        }
        store(vars_.at(var), v);
    }

    // Bind the result of a HeavyIR instruction
    // If v was just produced and is bound nowhere, write the result straight into the $variable,
    // otherwise copy
    void store(L::Variable *var, L::Value *v) {
        if (v->vkind == L::ValueKind::Instruction && !mapped_.count(v))
            b_.assign(var, v);
        else
            b_.copyTo(var, v);
    }
    void define(const Instruction &I, L::Value *v) {
        if (I.dest) {
            writeVar(I.dest, v);
            return;
        }
        if (auto it = initOf_.find(&I); it != initOf_.end()) {
            writeVar(it->second, v);
            return;
        }
        if (spilled_.count(&I)) {
            auto *var =
                b_.var(v->type, I.name.empty() ? "s" + std::to_string(++c_.carryN) : I.name);
            if (opts_.debug)
                var->dbgArtificial = true; // a %temporary carrier: not a source variable
            store(var, v);
            vmap_[&I] = var;
            return;
        }
        if (v->vkind == L::ValueKind::Instruction && v->name.empty() && !I.name.empty())
            v->name = I.name;
        vmap_[&I] = v;
        mapped_.insert(v);
    }

    // `+`, `-`, `*` and unary `-` are checked only under `--debug` (K-80).
    bool checksOverflow() const {
        if (compiler::compilerMutation() == 241) // mutation 241: a release build checks too
            return true;
        return opts_.debug &&
               compiler::compilerMutation() != 242; // mutation 242: `--debug` does not check
    }

    // Can the expansion of this instruction split the block? (conservative; a wrong "yes" is
    // harmless)
    bool splits(const Instruction &I) const {
        switch (I.op) {
        case Op::Add:
        case Op::Sub:
        case Op::Mul:
        case Op::Neg: // the overflow check exists only under `--debug` (K-80)
            return checksOverflow() && I.aux->isInt();
        case Op::Div:
        case Op::Rem:
        case Op::Shl:
        case Op::Shr:
            return I.aux->isInt();
        case Op::Conv:
        case Op::StringGet:
        case Op::ArrayNewZero:
        case Op::ArrayNewUninit:
        case Op::ArrayPop:
        case Op::StringNew: // the length checks split the block
        case Op::StringNewUninit:
        case Op::ArrayGet:
        case Op::ArraySet:
        case Op::ArrayPush: // the grow branch splits the block; array_push_reserved does not
        case Op::OptUnwrap:
        case Op::Retain:
        case Op::Release:
            return true;
        default:
            return false;
        }
    }

    // If a splitting instruction lies between the definition of a %temporary and a use, it is moved
    // into a $variable
    void computeSpills(const Block &bb) {
        std::vector<int> splitBefore(bb.insts.size() + 1, 0); // number of splitters in [0, i)
        for (size_t i = 0; i < bb.insts.size(); ++i)
            splitBefore[i + 1] = splitBefore[i] + (splits(*bb.insts[i]) ? 1 : 0);
        std::unordered_map<const Instruction *, size_t> idx;
        for (size_t i = 0; i < bb.insts.size(); ++i)
            idx[bb.insts[i].get()] = i;
        for (size_t j = 0; j < bb.insts.size(); ++j)
            for (auto *op : bb.insts[j]->ops)
                if (op && op->vkind == ValueKind::Inst) {
                    auto *d = static_cast<const Instruction *>(op);
                    auto it = idx.find(d);
                    if (it == idx.end())
                        continue;
                    // a splitting instruction in the range (i, j]: splitBefore[j+1] -
                    // splitBefore[i+1]
                    if (splitBefore[j + 1] - splitBefore[it->second + 1] > 0)
                        spilled_.insert(d);
                }
    }

    // ============================================================ RC
    void retain(const Type *t, L::Value *x) {
        if (experiment::noRc())
            return; // T-0 NORC mode: no counter operations at all
        switch (t->kind) {
        case TypeKind::Obj:
            if (t->def->atomicRc) { // a handle: several threads count it
                b_.atomicRMW(L::RMWOp::Add, x, b_.i64(1), L::Ordering::Relaxed);
                break;
            }
            [[fallthrough]];
        case TypeKind::Array:
        case TypeKind::AnyObj: {
            if (hm_.isShareable(t)) { // a frozen value is counted by its group (rc < 0)
                x = carry(x);
                auto *word = carry(b_.load(lt_.i64(), x, "rc"));
                when(b_.icmp(L::Pred::SLT, word, b_.i64(0)), "frozen",
                     [&] { b_.call(rtFrozenRetain_, {x}); });
                when(b_.icmp(L::Pred::SGE, word, b_.i64(0)), "retain", [&] {
                    b_.store(b_.add(word, b_.i64(1)), x);
                    if (rtExpRetain_)
                        b_.call(rtExpRetain_, {});
                });
                break;
            }
            auto *rc = b_.load(lt_.i64(), x, "rc");
            auto *grown = b_.add(rc, b_.i64(1));
            b_.store(grown, x);
            if (rtExpRetain_)
                b_.call(rtExpRetain_, {});
            break;
        }
        case TypeKind::String: { // an immortal literal (rc < 0, read-only memory) is never written
            x = carry(x);
            auto *rc = b_.load(lt_.i64(), x, "rc");
            when(b_.icmp(L::Pred::SGE, rc, b_.i64(0)), "retain", [&] {
                auto *grown = b_.add(b_.load(lt_.i64(), x, "rc"), b_.i64(1));
                b_.store(grown, x);
                if (rtExpRetain_)
                    b_.call(rtExpRetain_, {});
            });
            if (!hm_.shareable.empty()) // a string of a frozen graph
                whenFrozenString(x, rtFrozenRetain_);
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
                if (t->def->fields[i].type->hasRefs())
                    retain(t->def->fields[i].type, b_.extractValue(x, {(unsigned)i}));
            break;
        }
        default:
            break;
        }
    }

    // A handle is counted by several threads; only the last release calls the runtime (ADR-9/6).
    void releaseHandle(L::Value *x) {
        x = carry(x);
        auto *before = b_.atomicRMW(L::RMWOp::Sub, x, b_.i64(1), L::Ordering::AcqRel);
        when(
            b_.icmp(L::Pred::EQ, before, b_.i64(1)), "destroy",
            [&] { b_.call(rtHandleDestroy_, {x}); }, L::BranchHint::Unlikely);
    }

    // The operations of `atomic<T>` are LLVM atomics on the word behind the handle's header
    // (runtime/atomic.cpp), as wide as T: `rt_atomic_load32`, `rt_atomic_add_u32`, ... False: the
    // call is not one of them.
    bool atomicOperation(const Instruction &I) {
        std::string_view name = I.str;
        if (name.substr(0, 10) != "rt_atomic_" || name == "rt_atomic_new")
            return false;
        name.remove_prefix(10);
        bool narrow = name.substr(name.size() - 2) == "32";
        L::Type *width = narrow ? lt_.i32() : lt_.i64();
        auto operand = [&](size_t k) {
            auto *slot = val(I.ops[k]);
            return narrow ? carry(b_.trunc(slot, width)) : carry(slot);
        };
        auto *handle = b_.intToPtr(val(I.ops[0]));
        auto *word = carry(b_.gep(lt_.i8(), handle, {b_.i64(rt::kAtomicValueOffset)}));
        L::Value *result = nullptr;
        if (name.substr(0, 4) == "load") {
            result = b_.load(width, word, "", L::Ordering::SeqCst);
            if (narrow)
                result = b_.zext(result, lt_.i64());
        } else if (name.substr(0, 5) == "store") {
            b_.store(operand(1), word, L::Ordering::SeqCst);
        } else if (name.substr(0, 3) == "cas") {
            auto *expected = operand(1), *desired = operand(2);
            result = b_.extractValue(b_.cmpXchg(word, expected, desired), {1});
        } else {
            bool adds = name.substr(0, 3) == "add";
            bool isSigned = name[4] == 'i';
            auto *amount = operand(1);
            if (opts_.debug)
                checkedUpdate(word, amount, adds, isSigned);
            else
                b_.atomicRMW(adds ? L::RMWOp::Add : L::RMWOp::Sub, word, amount);
        }
        if (result && (I.dest || !I.name.empty() || initOf_.count(&I)))
            define(I, result);
        return true;
    }

    // `add` / `sub` under `--debug`: an overflow panics and leaves the value as it was.
    void checkedUpdate(L::Value *word, L::Value *amount, bool adds, bool isSigned) {
        auto *current = b_.var(amount->type, "a" + std::to_string(++c_.carryN));
        current->dbgArtificial = true;
        b_.copyTo(current, b_.load(amount->type, word, "", L::Ordering::SeqCst));
        auto *loop = newSeg("atomic");
        b_.br(loop);
        enter(loop);
        L::Intrin operation = isSigned ? (adds ? L::Intrin::SAddOv : L::Intrin::SSubOv)
                                       : (adds ? L::Intrin::UAddOv : L::Intrin::USubOv);
        auto *sum = carry(b_.intrinsic(operation, {current, amount}));
        check(b_.extractValue(sum, {1}), rt::PANIC_OVERFLOW);
        auto *swap = carry(b_.cmpXchg(word, current, b_.extractValue(sum, {0})));
        b_.copyTo(current, b_.extractValue(swap, {0}));
        auto *done = newSeg("");
        b_.condBr(b_.extractValue(swap, {1}), done, loop);
        enter(done);
    }

    void whenFrozenString(L::Value *x, L::Function *call) {
        auto *word = b_.load(lt_.i64(), x, "rc");
        when(b_.and_(b_.icmp(L::Pred::SLT, word, b_.i64(0)),
                     b_.icmp(L::Pred::NE, word, b_.i64(rt::RT_IMMORTAL))),
             "frozen", [&] { b_.call(call, {x}); });
    }

    bool needsCandidate(const Type *t) {
        auto it = candidateCache_.find(t);
        if (compiler::compilerMutation() == 149 ||
            rt::cyclesDisabled()) // mutation 149 / --cycles=none-exp
            return false;
        if (it == candidateCache_.end())
            it = candidateCache_.emplace(t, cycles_.needsCandidate(t)).first;
        return it->second;
    }

    void release(const Type *t, L::Value *x) {
        if (experiment::noRc())
            return; // T-0 NORC mode: nothing is released
        switch (t->kind) {
        case TypeKind::Obj:
            if (t->def->atomicRc) {
                if (compiler::compilerMutation() != 212) // mutation 212: a handle is never let go
                    releaseHandle(x);
                break;
            }
            [[fallthrough]];
        case TypeKind::Array:
        case TypeKind::String:
        case TypeKind::AnyObj: {
            x = carry(x);
            auto dec = [&] {
                auto *nrc = b_.sub(b_.load(lt_.i64(), x, "rc"), b_.i64(1));
                b_.store(nrc, x);
                if (rtExpRelease_)
                    b_.call(rtExpRelease_, {});
                // dead: obj/array go to the iterative drop queue; a string has no sub-objects,
                // freed directly dead: all heap kinds take the same path (the iterative drop queue)
                // only the count bits decide death: the flag bits (ADR-5) may be set on a live
                // count of 0
                auto *count = b_.and_(nrc, b_.i64(rt::RC_COUNT_MASK));
                if (compiler::compilerMutation() ==
                    148) // mutation 148: death is tested on the whole word (flag bits count)
                    count = nrc;
                L::Value *candidate = nullptr;
                if (needsCandidate(t)) {
                    // a live object of a type that may cycle: remember it as a possible cycle root
                    // (ADR-5)
                    auto *buffered = b_.and_(nrc, b_.i64(rt::RC_BUFFERED));
                    candidate = b_.and_(b_.icmp(L::Pred::NE, count, b_.i64(0)),
                                        b_.icmp(L::Pred::EQ, buffered, b_.i64(0)));
                    if (stampVar_) // a temporary borrow undone in the same epoch is no candidate
                                   // (K-109)
                        candidate =
                            compiler::compilerMutation() ==
                                    163 // mutation 163: the epoch is not compared
                                ? b_.icmp(L::Pred::NE, count, count)
                                : b_.and_(candidate, b_.icmp(L::Pred::NE, epoch(), val(stampVar_)));
                    candidate = carry(candidate); // used after the dead branch splits the block
                }
                when(b_.icmp(L::Pred::EQ, count, b_.i64(0)), "dead",
                     [&] { b_.call(rtDead_, {x}); });
                if (candidate)
                    when(candidate, "candidate", [&] { b_.call(rtCandidate_, {x}); });
            };
            if (t->isString()) { // an immortal literal (rc < 0, read-only memory) is never written
                auto *word = carry(b_.load(lt_.i64(), x, "rc"));
                when(b_.icmp(L::Pred::SGE, word, b_.i64(0)), "release", dec);
                if (!hm_.shareable.empty()) // a string of a frozen graph
                    when(b_.and_(b_.icmp(L::Pred::SLT, word, b_.i64(0)),
                                 b_.icmp(L::Pred::NE, word, b_.i64(rt::RT_IMMORTAL))),
                         "frozen", [&] { b_.call(rtFrozenRelease_, {x}); });
            } else if (hm_.isShareable(t)) {
                auto *word = carry(b_.load(lt_.i64(), x, "rc"));
                when(b_.icmp(L::Pred::SGE, word, b_.i64(0)), "release", dec);
                when(b_.icmp(L::Pred::SLT, word, b_.i64(0)), "frozen",
                     [&] { b_.call(rtFrozenRelease_, {x}); });
            } else {
                dec();
            }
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
                if (t->def->fields[i].type->hasRefs())
                    release(t->def->fields[i].type, b_.extractValue(x, {(unsigned)i}));
            break;
        }
        default:
            break;
        }
    }

    // drop.<Type>: releases ONLY the owned fields/elements. It does not call another drop
    // (releases append to the rt_release_dead queue); the runtime frees the object's memory.
    L::Function *drop(const Type *t) {
        auto it = drops_.find(t);
        if (it != drops_.end())
            return it->second;
        auto *f =
            out_->addFunction("drop." + mangle(t), lt_.voidTy(), {lt_.ptr()}, L::Linkage::Internal);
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
                if (!ft->hasRefs())
                    continue;
                auto *fp =
                    b_.gep(lay, p, {b_.intConst(lt_.i32(), 0), b_.intConst(lt_.i32(), (int)i + 2)});
                release(ft, b_.load(ty(ft), fp));
            }
        } else if (t->isArray() &&
                   t->elem->hasRefs()) { // release every element (the runtime frees the data block)
            auto *data = carry(arrayHeaderLoad(lt_.ptr(), p, ARR_DATA));
            {
                auto *len = carry(arrayHeaderLoad(lt_.i64(), p, ARR_LEN));
                auto *i = b_.var(lt_.i64(), "i", b_.i64(0));
                auto *head = f->addBlock("loop"), *body = f->addBlock("body"),
                     *done = f->addBlock("done");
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

    // ============================================================ function body
    void define(const Function &f) {
        auto *lf = funcs_.at(&f);
        beginFunction(lf);
        vmap_.clear();
        mapped_.clear();
        vars_.clear();
        slots_.clear();
        spilled_.clear();
        blocks_.clear();
        for (size_t i = 0; i < f.params.size(); ++i)
            vmap_[f.params[i].get()] = lf->args[i].get();
        for (auto &bb : f.blocks) {
            auto *lb = lf->addBlock(bb->name);
            blocks_[bb.get()] = lb;
            c_.order.push_back(lb);
        }
        enter(blocks_[f.blocks[0].get()]);
        if (globalsTy_ && f.name == "main")
            b_.call(rtGlobalsInit_,
                    {sizeOf(globalsTy_)}); // the isolate's globals block, zeroed, once
        if (globalsTy_ && usesGlobals(f))
            globalsBlock_ = carry(globalsBlock());
        threadMemory_ = carry(threadMemory());
        // $variables in declaration order; the initial instructions run at the start of entry
        initOf_.clear();
        std::unordered_set<const Value *> addressed;
        for (auto &bb : f.blocks)
            for (auto &I : bb->insts)
                if (I->op == Op::VarRef)
                    addressed.insert(I->ops[0]);
        for (auto &v : f.vars) {
            loc_ = v->loc;
            applyLoc();
            if (addressed.count(v.get())) { // the verifier rejects var_ref on an uninit $variable
                declareSlot(*v);
                continue;
            }
            if (v->initInst) {
                vars_[v.get()] = b_.var(ty(v->type), v->name);
                initOf_[v->initInst] = v.get();
                inst(*v->initInst);
            } else if (v->uninit) {
                // nothing is written to the alloca; it is zeroed only in debug mode so that lldb
                // shows no garbage
                vars_[v.get()] = b_.var(ty(v->type), v->name,
                                        opts_.debug ? out_->constZero(ty(v->type)) : nullptr);
            } else
                vars_[v.get()] = b_.var(ty(v->type), v->name, val(v->init));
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

    // An address-taken $variable: a frame slot (an alloca, hoisted to the entry block), its address
    // kept in a LightIR $variable, the initial value stored into the slot
    void declareSlot(const Var &v) {
        auto *slot = b_.alloca_(ty(v.type), v.name + ".slot");
        auto *address = b_.var(lt_.ptr(), v.name + ".addr");
        if (opts_.debug)
            address->dbgArtificial = true;
        b_.copyTo(address, slot);
        slots_[&v] = address;
        if (opts_.debug && !v.dbgArtificial)
            b_.dbgDeclare(slot, v.dbgName.empty() ? v.name : v.dbgName, ty(v.type));
        if (v.initInst) {
            initOf_[v.initInst] = &v;
            inst(*v.initInst);
        } else
            b_.store(val(v.init), slot);
    }

    L::Pred cmpPred(Op op, const Type *t) {
        if (t->isFloat()) {
            switch (op) {
            case Op::Eq:
                return L::Pred::OEQ;
            case Op::Lt:
                return L::Pred::OLT;
            case Op::Le:
                return L::Pred::OLE;
            case Op::Gt:
                return L::Pred::OGT;
            default:
                return L::Pred::OGE;
            }
        }
        bool s = t->isInt() && t->isSigned;
        switch (op) {
        case Op::Eq:
            return L::Pred::EQ;
        case Op::Ne:
            return L::Pred::NE;
        case Op::Lt:
            return s ? L::Pred::SLT : L::Pred::ULT;
        case Op::Le:
            return s ? L::Pred::SLE : L::Pred::ULE;
        case Op::Gt:
            return s ? L::Pred::SGT : L::Pred::UGT;
        default:
            return s ? L::Pred::SGE : L::Pred::UGE;
        }
    }

    // integer bounds of type T (as a LightIR constant, of type `in`)
    L::Value *intConstOf(L::Type *in, __int128 v) { return out_->constInt(in, (L::u128)v); }
    static __int128 tMin(const Type *t) {
        return t->isSigned ? -((__int128)1 << (t->bits - 1)) : 0;
    }
    static __int128 tMax(const Type *t) {
        return t->isSigned ? ((__int128)1 << (t->bits - 1)) - 1 : ((__int128)1 << t->bits) - 1;
    }

    // Unchecked integer conversion: trunc when narrowing, sext/zext by the source's signedness when
    // widening, the same bits at equal width. Never panics.
    L::Value *convWrap(const Type *S, const Type *D, L::Value *x) {
        if (D->bits == S->bits)
            return x;
        if (D->bits < S->bits)
            return b_.trunc(x, ty(D));
        return S->isSigned ? b_.sext(x, ty(D)) : b_.zext(x, ty(D));
    }

    L::Value *conv(const Type *S, const Type *D, L::Value *x) {
        if (S == D)
            return x;
        if (S->isBool())
            return D->isFloat() ? b_.cast(L::Opcode::UIToFP, x, ty(D)) : b_.zext(x, ty(D));
        if (S->isInt() && D->isInt()) {
            x = carry(x);
            L::Type *st = ty(S);
            if (D->bits >= S->bits) {
                // widening (or equal width): only signed -> unsigned can be negative,
                // at equal width unsigned -> signed cannot have its top bit set
                if (S->isSigned && !D->isSigned)
                    check(b_.icmp(L::Pred::SLT, x, intConstOf(st, 0)), rt::PANIC_CONV);
                if (!S->isSigned && D->isSigned && D->bits == S->bits)
                    check(b_.icmp(L::Pred::SLT, x, intConstOf(st, 0)), rt::PANIC_CONV);
                if (D->bits == S->bits)
                    return x;
                return S->isSigned ? b_.sext(x, ty(D)) : b_.zext(x, ty(D));
            }
            // narrowing: the value must be in range D
            __int128 lo = tMin(D), hi = tMax(D);
            if (S->isSigned) {
                check(b_.or_(b_.icmp(L::Pred::SLT, x, intConstOf(st, lo)),
                             b_.icmp(L::Pred::SGT, x, intConstOf(st, hi))),
                      rt::PANIC_CONV);
            } else {
                check(b_.icmp(L::Pred::UGT, x, intConstOf(st, hi)), rt::PANIC_CONV);
            }
            return b_.trunc(x, ty(D));
        }
        if (S->isInt() && D->isFloat())
            return b_.cast(S->isSigned ? L::Opcode::SIToFP : L::Opcode::UIToFP, x, ty(D));
        if (S->isFloat() && D->isInt()) {
            // NaN comparisons return false -> panic
            x = carry(x);
            double lo = (double)tMin(D), hiEx = D->isSigned ? std::ldexp(1.0, (int)D->bits - 1)
                                                            : std::ldexp(1.0, (int)D->bits);
            auto *fl = out_->constFloat(ty(S), lo), *fh = out_->constFloat(ty(S), hiEx);
            auto *ok = b_.and_(b_.fcmp(L::Pred::OGE, x, fl), b_.fcmp(L::Pred::OLT, x, fh));
            check(b_.xor_(ok, b_.i1(true)), rt::PANIC_CONV);
            return b_.cast(D->isSigned ? L::Opcode::FPToSI : L::Opcode::FPToUI, x, ty(D));
        }
        if (S->isFloat() && D->isFloat()) {
            if (D->bits > S->bits)
                return b_.cast(L::Opcode::FPExt, x, ty(D));
            // f64 -> f32: a finite value must fit in f32 (inf/nan pass through as they are)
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
    L::Value *i64c(int64_t v) { return b_.intConst(lt_.i64(), v); }
    L::Value *fieldPtr(const TypeDef *d, L::Value *p, int field) {
        return b_.gep(objLayout(d), p, {i32c(0), i32c(field + 2)});
    }
    enum ArrSlot { ARR_LEN = 2, ARR_CAP = 3, ARR_DATA = 4 };
    L::Value *arrField(L::Value *a, int k) { return b_.gep(arrHdr(), a, {i32c(0), i32c(k)}); }
    // A load of an array header field (len, cap, data): its own alias class, so the backend knows
    // a store to an element cannot change the header and keeps `data` out of loops.
    L::Value *arrayHeaderLoad(L::Type *type, L::Value *a, int field, const char *name = "") {
        return b_.load(type, arrField(a, field), name, L::Ordering::NotAtomic,
                       L::MemoryClass::ArrayHeader);
    }

    // Address of the type's drop function; null if there is nothing to release (the runtime only
    // frees the memory)
    L::Value *dropFnOrNull(const Type *t) {
        bool any = false;
        if (t->isObj())
            for (auto &f : t->def->fields)
                any |= f.type->hasRefs();
        if (t->isArray())
            any = t->elem->hasRefs();
        return any ? (L::Value *)out_->funcAddr(drop(t)) : b_.null();
    }

    // bounds check on array access: an unsigned comparison also catches a negative index
    void boundsCheck(L::Value *a, L::Value *i) {
        auto *len = arrayHeaderLoad(lt_.i64(), a, ARR_LEN, "len");
        check(b_.icmp(L::Pred::UGE, i, len), rt::PANIC_BOUNDS);
    }
    L::Value *elemPtr(const Type *elem, L::Value *a, L::Value *i) {
        auto *data = arrayHeaderLoad(lt_.ptr(), a, ARR_DATA, "data");
        return b_.gep(ty(elem), data, {i});
    }

    void inst(const Instruction &I) {
        auto op = [&](size_t k) { return val(I.ops[k]); };
        const Type *T = I.aux;
        switch (I.op) {
        // ---- arithmetic
        case Op::Add:
        case Op::Sub:
        case Op::Mul: {
            if (T->isFloat()) {
                L::Opcode fo = I.op == Op::Add   ? L::Opcode::FAdd
                               : I.op == Op::Sub ? L::Opcode::FSub
                                                 : L::Opcode::FMul;
                define(I, fo == L::Opcode::FAdd   ? b_.fadd(op(0), op(1))
                          : fo == L::Opcode::FSub ? b_.fsub(op(0), op(1))
                                                  : b_.fmul(op(0), op(1)));
                break;
            }
            if (!checksOverflow()) { // K-80: a release build wraps (no nsw/nuw, so defined)
                define(I, I.op == Op::Add   ? b_.add(op(0), op(1))
                          : I.op == Op::Sub ? b_.sub(op(0), op(1))
                                            : b_.mul(op(0), op(1)));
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
        case Op::Div:
        case Op::Rem: {
            bool div = I.op == Op::Div;
            if (T->isFloat()) {
                define(I, div ? b_.fdiv(op(0), op(1)) : b_.frem(op(0), op(1)));
                break;
            }
            auto *a = carry(op(0)), *d = carry(op(1));
            L::Type *lt = ty(T);
            check(b_.icmp(L::Pred::EQ, d, intConstOf(lt, 0)), rt::PANIC_DIV_ZERO);
            if (T->isSigned)
                check(b_.and_(b_.icmp(L::Pred::EQ, a, intConstOf(lt, tMin(T))),
                              b_.icmp(L::Pred::EQ, d, intConstOf(lt, -1))),
                      rt::PANIC_DIV_ZERO);
            define(I, T->isSigned ? (div ? b_.sdiv(a, d) : b_.srem(a, d))
                                  : (div ? b_.udiv(a, d) : b_.urem(a, d)));
            break;
        }
        case Op::Neg: {
            if (T->isFloat()) {
                define(I, b_.fneg(op(0)));
                break;
            }
            if (!checksOverflow()) { // K-80: -MIN is MIN
                define(I, b_.sub(intConstOf(ty(T), 0), op(0)));
                break;
            }
            auto *r = b_.intrinsic(L::Intrin::SSubOv, {intConstOf(ty(T), 0), op(0)});
            auto *v = carry(b_.extractValue(r, {0}));
            check(b_.extractValue(r, {1}), rt::PANIC_OVERFLOW);
            define(I, v);
            break;
        }
        case Op::AddWrap:
            define(I, b_.add(op(0), op(1)));
            break;
        case Op::SubWrap:
            define(I, b_.sub(op(0), op(1)));
            break;
        case Op::MulWrap:
            define(I, b_.mul(op(0), op(1)));
            break;
        case Op::And:
            define(I, b_.and_(op(0), op(1)));
            break;
        case Op::Or:
            define(I, b_.or_(op(0), op(1)));
            break;
        case Op::Xor:
            define(I, b_.xor_(op(0), op(1)));
            break;
        case Op::Not:
            define(I, b_.xor_(op(0), T->isBool() ? b_.i1(true) : intConstOf(ty(T), -1)));
            break;
        case Op::Shl:
        case Op::Shr: {
            auto *a = carry(op(0)), *s = carry(op(1));
            check(b_.icmp(L::Pred::UGE, s, intConstOf(ty(T), T->bits)), rt::PANIC_SHIFT);
            define(I,
                   I.op == Op::Shl ? b_.shl(a, s) : (T->isSigned ? b_.ashr(a, s) : b_.lshr(a, s)));
            break;
        }
        // ---- comparison
        case Op::Eq:
        case Op::Ne:
        case Op::Lt:
        case Op::Le:
        case Op::Gt:
        case Op::Ge:
            if (T->isFloat() && I.op == Op::Ne) // IEEE: NaN != x her zaman true
                define(I, b_.xor_(b_.fcmp(L::Pred::OEQ, op(0), op(1)), b_.i1(true)));
            else if (T->isFloat())
                define(I, b_.fcmp(cmpPred(I.op, T), op(0), op(1)));
            else
                define(I, b_.icmp(cmpPred(I.op, T), op(0), op(1)));
            break;
        case Op::Conv:
            define(I, conv(T, I.type, op(0)));
            break;
        case Op::ConvWrap:
            define(I, convWrap(T, I.type, op(0)));
            break;
        case Op::Copy:
            define(I, op(0));
            break;
        case Op::Select:
            define(I, b_.select(op(0), op(1), op(2)));
            break;

        // ---- struct / obj (NEVER a call: compile-time layout)
        case Op::StructNew: {
            L::Value *s = out_->constZero(ty(T));
            for (size_t k = 0; k < I.ops.size(); ++k)
                s = b_.insertValue(s, op(k), {(unsigned)I.fieldOrder[k]});
            define(I, s);
            break;
        }
        case Op::ObjNew: {
            auto *lay = objLayout(T->def);
            auto *p = b_.call(rtNew_, {desc(T), sizeOf(lay)}); // rc = 1 (owned), desc written
            for (size_t k = 0; k < I.ops.size(); ++k)
                b_.store(op(k), fieldPtr(T->def, p, I.fieldOrder[k]));
            define(I, p);
            break;
        }
        case Op::FieldGet:
            if (T->isStruct())
                define(I, b_.extractValue(op(0), {(unsigned)I.field}));
            else
                define(I, b_.load(ty(I.type), fieldPtr(T->def, op(0), I.field)));
            break;
        case Op::FieldSet:
            if (T->isStruct()) {
                auto *var = static_cast<const Var *>(I.ops[0]);
                writeVar(var, b_.insertValue(val(var), op(1), {(unsigned)I.field}));
            } else
                b_.store(op(1), fieldPtr(T->def, op(0), I.field));
            break;

        // ---- module-level variable (no check, no RC: the frontend orders and releases)
        case Op::GlobalLoad:
            define(I, b_.load(ty(I.type), globalAddress(I.global), "", L::Ordering::NotAtomic,
                              L::MemoryClass::IsolateGlobal));
            break;
        case Op::GlobalStore:
            b_.store(op(0), globalAddress(I.global), L::Ordering::NotAtomic,
                     L::MemoryClass::IsolateGlobal);
            break;

        // ---- string
        case Op::StringConst:
            define(I, stringConst(I.str));
            break;
        case Op::StringLen:
            define(I, b_.load(lt_.i64(), b_.gep(strHdr(), op(0), {i32c(0), i32c(2)})));
            break;
        case Op::BytesFind: { // one memchr over [from, length); the offset of the hit, or -1
            auto *object = carry(op(0)), *byteValue = op(1), *from = carry(op(2));
            bool isString = I.ops[0]->type->isString();
            auto *length = isString
                               ? b_.load(lt_.i64(), b_.gep(strHdr(), object, {i32c(0), i32c(2)}))
                               : arrayHeaderLoad(lt_.i64(), object, ARR_LEN);
            auto *base = isString ? b_.gep(strHdr(), object, {i32c(0), i32c(4), b_.i64(0)})
                                  : arrayHeaderLoad(lt_.ptr(), object, ARR_DATA);
            auto *inside =
                b_.icmp(L::Pred::ULT, from, length); // a negative `from` is huge: outside
            auto *count = b_.select(inside, b_.sub(length, from), b_.i64(0));
            auto *start = b_.gep(lt_.i8(), base, {b_.select(inside, from, b_.i64(0))});
            auto *hit = b_.call(memchr_, {start, b_.zext(byteValue, lt_.i32()), count});
            auto *found = b_.icmp(L::Pred::NE, hit, b_.null());
            auto *offset = b_.sub(b_.ptrToInt(hit), b_.ptrToInt(base));
            define(I, b_.select(found,
                                compiler::compilerMutation() == 146 ? b_.add(offset, b_.i64(1))
                                                                    : offset,
                                b_.i64(-1))); // mutation 146: the offset is one too large
            break;
        }
        case Op::StringLetters:
            define(I, b_.load(lt_.i64(), b_.gep(strHdr(), op(0), {i32c(0), i32c(3)})));
            break;
        case Op::StringSetLetters:
            b_.store(compiler::compilerMutation() == 139 ? b_.sub(op(1), b_.i64(1))
                                                         : op(1), // mutation 139
                     b_.gep(strHdr(), op(0), {i32c(0), i32c(3)}));
            break;
        case Op::StringGet: { // byte read, bounds checked (a negative index is caught too)
            auto *s = carry(op(0)), *i = carry(op(1));
            auto *len = b_.load(lt_.i64(), b_.gep(strHdr(), s, {i32c(0), i32c(2)}), "len");
            check(b_.icmp(L::Pred::UGE, i, len), rt::PANIC_BOUNDS);
            define(I, b_.load(lt_.i8(), b_.gep(strHdr(), s, {i32c(0), i32c(4), i})));
            break;
        }
        case Op::StringGetUnchecked: { // byte read, no bounds check (the frontend proves the index)
            auto *s = carry(op(0)), *i = carry(op(1));
            define(I, b_.load(lt_.i8(), b_.gep(strHdr(), s, {i32c(0), i32c(4), i})));
            break;
        }
        case Op::StringNewUninit: // like string_new, but only the tail is zeroed, not the n bytes
        case Op::StringNew: { // header + n + the zero tail; the n bytes and the tail start zeroed
            auto *n = carry(op(0));
            check(b_.icmp(L::Pred::SLT, n, b_.i64(0)), rt::PANIC_CAPACITY);
            check(b_.icmp(L::Pred::UGT, n, b_.i64(INT64_C(0x3fffffffffffffff))),
                  rt::PANIC_CAPACITY);
            auto *total = b_.add(n, b_.i64((int64_t)sizeof(int64_t) * 4 + rt::kStringTailBytes));
            auto *s = carry(b_.call(rtNew_, {rtDescString_, total}));
            b_.store(n, b_.gep(strHdr(), s, {i32c(0), i32c(2)}));
            b_.store(b_.i64(-1),
                     b_.gep(strHdr(), s, {i32c(0), i32c(3)})); // letter count: not known yet
            bool zeroBody = I.op == Op::StringNew;
            auto *bytes = b_.gep(strHdr(), s, {i32c(0), i32c(4), zeroBody ? b_.i64(0) : n});
            b_.intrinsic(L::Intrin::Memset, {bytes, b_.intConst(lt_.i8(), 0),
                                             zeroBody ? b_.add(n, b_.i64(rt::kStringTailBytes))
                                                      : b_.i64(rt::kStringTailBytes)});
            define(I, s);
            break;
        }
        case Op::StringSetUnchecked: { // only on a string that string_new just made
            auto *s = carry(op(0)), *i = carry(op(1));
            b_.store(op(2), b_.gep(strHdr(), s, {i32c(0), i32c(4), i}));
            break;
        }
        case Op::BytesCopy: { // one memcpy: LLVM sees a real copy, not a loop it must prove
            auto *to = carry(op(0)), *toStart = carry(op(1)), *from = carry(op(2));
            auto *start = carry(op(3)), *n = carry(op(4));
            auto pointer = [&](const Value *holder, L::Value *object, L::Value *offset) {
                if (holder->type->isString())
                    return b_.gep(strHdr(), object, {i32c(0), i32c(4), offset});
                return b_.gep(lt_.i8(), arrayHeaderLoad(lt_.ptr(), object, ARR_DATA), {offset});
            };
            b_.intrinsic(
                L::Intrin::Memcpy,
                {pointer(I.ops[0], to, compiler::compilerMutation() == 137 ? b_.i64(0) : toStart),
                 pointer(I.ops[2], from, start), n});
            break;
        }
        case Op::StringConcat:
            define(I, b_.call(rtConcat_, {op(0), op(1)}));
            break;
        case Op::StringEq:
            define(I, b_.icmp(L::Pred::NE, b_.call(rtStrEq_, {op(0), op(1)}), b_.i64(0)));
            break;

        // ---- array (every access is bounds checked)
        case Op::ArrayNew:
            define(I, b_.call(rtArrNew_, {desc(const_cast<TypeContext &>(hm_.types).arrayTy(
                                              const_cast<Type *>(T))),
                                          op(0)}));
            break;
        case Op::ArrayNewZero: {
            // n < 0 and n * sizeof(T) overflow give a located panic; zeroing happens in the runtime
            // (calloc), not in a loop
            auto *n = carry(op(0));
            check(b_.icmp(L::Pred::SLT, n, b_.i64(0)), rt::PANIC_CAPACITY);
            auto *r = b_.intrinsic(L::Intrin::UMulOv, {n, sizeOf(ty(T))});
            check(b_.extractValue(r, {1}), rt::PANIC_CAPACITY);
            define(I, b_.call(rtArrNewZero_, {desc(const_cast<TypeContext &>(hm_.types).arrayTy(
                                                  const_cast<Type *>(T))),
                                              n}));
            break;
        }
        case Op::ArrayNewUninit: { // the same checks; the runtime uses malloc, nothing is zeroed
            auto *n = carry(op(0));
            check(b_.icmp(L::Pred::SLT, n, b_.i64(0)), rt::PANIC_CAPACITY);
            auto *r = b_.intrinsic(L::Intrin::UMulOv, {n, sizeOf(ty(T))});
            check(b_.extractValue(r, {1}), rt::PANIC_CAPACITY);
            define(I, b_.call(rtArrNewUninit_, {desc(const_cast<TypeContext &>(hm_.types).arrayTy(
                                                    const_cast<Type *>(T))),
                                                n}));
            break;
        }
        case Op::ArrayLen:
            define(I, arrayHeaderLoad(lt_.i64(), op(0), ARR_LEN));
            break;
        case Op::ArrayGet: {
            auto *a = carry(op(0)), *i = carry(op(1));
            boundsCheck(a, i);
            define(I, b_.load(ty(T), elemPtr(T, a, i), "", L::Ordering::NotAtomic,
                              L::MemoryClass::ArrayElement));
            break;
        }
        case Op::ArrayGetUnchecked: {
            auto *a = carry(op(0)), *i = carry(op(1));
            define(I, b_.load(ty(T), elemPtr(T, a, i), "", L::Ordering::NotAtomic,
                              L::MemoryClass::ArrayElement));
            break;
        }
        case Op::ArraySet: {
            auto *a = carry(op(0)), *i = carry(op(1)), *v = carry(op(2));
            boundsCheck(a, i);
            b_.store(v, elemPtr(T, a, i), L::Ordering::NotAtomic, L::MemoryClass::ArrayElement);
            break;
        }
        case Op::ArraySetUnchecked: {
            auto *a = carry(op(0)), *i = carry(op(1)), *v = carry(op(2));
            b_.store(v, elemPtr(T, a, i), L::Ordering::NotAtomic, L::MemoryClass::ArrayElement);
            break;
        }
        case Op::ArrayFill: { // a plain store into a slot beyond the length: no header access at
                              // all
            auto *a = carry(op(0)), *i = carry(op(1)), *v = carry(op(2));
            b_.store(v, elemPtr(T, a, i), L::Ordering::NotAtomic, L::MemoryClass::ArrayElement);
            break;
        }
        case Op::ArraySetLen: // the one header write of a filled array
            b_.store(compiler::compilerMutation() == 147 ? b_.i64(0) : op(1),
                     arrField(carry(op(0)), ARR_LEN), L::Ordering::NotAtomic,
                     L::MemoryClass::ArrayHeader); // mutation 147: length stays 0
            break;
        case Op::ArrayReserve:
            b_.call(rtArrReserve_, {carry(op(0)), op(1)});
            break;
        case Op::ArrayPop: { // release the last element, then len--; empty: bounds panic
            auto *a = carry(op(0));
            auto *len = carry(arrayHeaderLoad(lt_.i64(), a, ARR_LEN, "len"));
            check(b_.icmp(L::Pred::EQ, len, b_.i64(0)), rt::PANIC_BOUNDS);
            auto *last = carry(b_.sub(len, b_.i64(1)));
            if (T->hasRefs() && compiler::compilerMutation() != 131) // mutation 131: no release
                release(T, b_.load(ty(T), elemPtr(T, a, last)));
            b_.store(last, arrField(a, ARR_LEN), L::Ordering::NotAtomic,
                     L::MemoryClass::ArrayHeader);
            break;
        }
        case Op::ArrayPush:
        case Op::ArrayPushReserved: {
            auto *a = carry(op(0)), *v = carry(op(1));
            if (I.op == Op::ArrayPush) {
                auto *len = arrayHeaderLoad(lt_.i64(), a, ARR_LEN, "len");
                auto *cap = arrayHeaderLoad(lt_.i64(), a, ARR_CAP, "cap");
                when(
                    b_.icmp(L::Pred::EQ, len, cap), "grow", [&] { b_.call(rtArrGrow_, {a}); },
                    L::BranchHint::Unlikely);
            }
            auto *n = arrayHeaderLoad(lt_.i64(), a, ARR_LEN, "len");
            b_.store(v, elemPtr(T, a, n), L::Ordering::NotAtomic, L::MemoryClass::ArrayElement);
            if (!(I.op == Op::ArrayPushReserved &&
                  compiler::compilerMutation() == 141)) // mutation 141
                b_.store(b_.add(n, b_.i64(1)), arrField(a, ARR_LEN), L::Ordering::NotAtomic,
                         L::MemoryClass::ArrayHeader);
            break;
        }

        // ---- opt (null only here)
        case Op::OptNone:
            define(I, b_.null());
            break;
        case Op::OptSome:
            define(I, op(0));
            break;
        case Op::OptIs:
            define(I, b_.icmp(L::Pred::NE, op(0), b_.null()));
            break;
        case Op::OptUnwrap: {
            auto *x = carry(op(0));
            check(b_.icmp(L::Pred::EQ, x, b_.null()), rt::PANIC_UNWRAP);
            define(I, x);
            break;
        }

        // ---- RC
        case Op::Retain:
            retain(T, op(0));
            if (I.ops.size() == 2)
                writeVar(static_cast<const Var *>(I.ops[1]), epoch());
            break;
        case Op::Release:
            stampVar_ = I.ops.size() == 2 ? static_cast<const Var *>(I.ops[1]) : nullptr;
            release(T, op(0));
            stampVar_ = nullptr;
            break;
        case Op::Init:
            writeVar(static_cast<Var *>(I.ops[0]), op(1));
            break;

        // ---- functions
        case Op::FnRef:
            define(I, out_->funcAddr(funcs_.at(I.callee)));
            break;
        case Op::Safepoint: {
            if (rt::preemptDisabled()) // --preempt=off: nothing is emitted
                break;
            c_.lf->attrs |= L::FnAttr::InlineHint; // a poll makes a small function bigger: let the
                                                   // inliner see through it
            // K-103, ADR-8: a volatile load of the flag in the thread record, a cold call that the
            // optimizer must treat as reading and writing everything, so fields read before it are
            // loaded again after it. Atomic (relaxed): the sysmon thread stores it meanwhile.
            auto *flagAddress = b_.gep(lt_.i8(), threadRecord(), {b_.i64(16)});
            auto *flag = b_.load(lt_.i8(), flagAddress, "preempt");
            flag->isVolatile = true;
            flag->ordering = L::Ordering::Relaxed;
            when(
                b_.icmp(L::Pred::NE, flag, b_.intConst(lt_.i8(), 0)), "preempt",
                [&] { b_.call(rtYieldPreempted_, {}); }, L::BranchHint::Unlikely);
            break;
        }
        case Op::CallRuntime: {
            if (atomicOperation(I))
                break;
            std::vector<L::Value *> args;
            std::vector<L::Type *> parameters;
            for (size_t k = 0; k < I.ops.size(); ++k) {
                args.push_back(op(k));
                parameters.push_back(ty(I.ops[k]->type));
            }
            L::Function *callee = out_->getFunction(I.str);
            if (!callee) {
                callee = out_->addFunction(I.str, ty(I.type), parameters, L::Linkage::Extern);
            }
            L::Value *r = b_.call(callee, args);
            if (!I.type->isVoid() && (I.dest || !I.name.empty() || initOf_.count(&I)))
                define(I, r);
            break;
        }
        case Op::Call:
        case Op::CallIndirect: {
            std::vector<L::Value *> args;
            size_t from = I.op == Op::Call ? 0 : 1;
            for (size_t k = from; k < I.ops.size(); ++k)
                args.push_back(op(k));
            L::Value *r;
            if (I.op == Op::Call)
                r = b_.call(funcs_.at(I.callee), args);
            else {
                std::vector<L::Type *> ps;
                for (auto *p : I.ops[0]->type->params)
                    ps.push_back(ty(p));
                r = b_.callIndirect(lt_.funcTy(ty(I.type), ps), op(0), args);
            }
            if (!I.type->isVoid() && (I.dest || !I.name.empty() || initOf_.count(&I)))
                define(I, r);
            break;
        }
        // ---- stack references (the verifier keeps them inside their frame)
        case Op::VarRef:
            define(I, slots_.at(static_cast<const Var *>(I.ops[0])));
            break;
        case Op::RefLoad:
            define(I, b_.load(ty(T), op(0)));
            break;
        case Op::RefStore:
            b_.store(op(1), op(0));
            break;
        case Op::Bind: {
            // the environment goes into a frame slot of its own; the result is { fn, &slot }
            auto *slot = b_.alloca_(ty(T->params[0]->elem), "env");
            b_.store(op(1), slot);
            L::Value *bound = b_.insertValue(out_->constZero(ty(I.type)), op(0), {0});
            define(I, b_.insertValue(bound, slot, {1}));
            break;
        }
        case Op::CallBound: {
            auto *bound = op(0);
            const Type *B = I.ops[0]->type;
            std::vector<L::Type *> ps{lt_.ptr()};
            for (auto *p : B->params)
                ps.push_back(ty(p));
            std::vector<L::Value *> args{b_.extractValue(bound, {1})};
            for (size_t k = 1; k < I.ops.size(); ++k)
                args.push_back(op(k));
            L::Value *r =
                b_.callIndirect(lt_.funcTy(ty(I.type), ps), b_.extractValue(bound, {0}), args);
            if (!I.type->isVoid() && (I.dest || !I.name.empty() || initOf_.count(&I)))
                define(I, r);
            break;
        }
        // ---- layout prefixes and function tables (the same pointer; the table is in the desc)
        case Op::ObjView:
        case Op::AnyObjFrom:
            define(I, op(0));
            break;
        case Op::RefBits:
            define(I, b_.ptrToInt(op(0)));
            break;
        case Op::BitsRef:
            define(I, b_.intToPtr(op(0)));
            break;
        case Op::WeakNew:
            define(I, b_.call(rtWeakNew_, {op(0)}));
            break;
        case Op::WeakGet:
            define(I, b_.call(rtWeakGet_, {op(0)}));
            break;
        case Op::CallTable: {
            auto *self = op(0);
            L::Value *functions;
            const Type *S = I.ops[0]->type;
            if (S->isObj()) { // a fixed position: a prefix's tables come first in every extension
                auto *desc =
                    b_.load(lt_.ptr(), b_.gep(objLayout(S->def), self, {i32c(0), i32c(1)}), "desc");
                auto *tables =
                    b_.load(lt_.ptr(), b_.gep(descTy(), desc, {i32c(0), i32c(12)}), "tables");
                auto *entry = b_.gep(lt_.structTy({lt_.ptr(), lt_.ptr()}), tables,
                                     {i64c(S->def->tableIndex(I.table)), i32c(1)});
                functions = b_.load(lt_.ptr(), entry, "functions");
            } else
                functions = b_.call(rtTableFunctions_, {self, tableShape(I.table)});
            auto *fn = b_.load(lt_.ptr(), b_.gep(lt_.ptr(), functions, {i64c(I.field)}), "fn");
            const Type *slot = I.table->slots[I.field].type;
            std::vector<L::Type *> ps{lt_.ptr()};
            for (auto *p : slot->params)
                ps.push_back(ty(p));
            std::vector<L::Value *> args{self};
            for (size_t k = 1; k < I.ops.size(); ++k)
                args.push_back(op(k));
            L::Value *r = b_.callIndirect(lt_.funcTy(ty(I.type), ps), fn, args);
            if (!I.type->isVoid() && (I.dest || !I.name.empty() || initOf_.count(&I)))
                define(I, r);
            break;
        }
        // ---- terminator
        case Op::Ret:
            if (I.ops.empty())
                b_.ret();
            else
                b_.ret(op(0));
            break;
        case Op::Br:
            b_.br(blocks_.at(I.blocks[0]));
            break;
        case Op::CondBr:
            b_.condBr(op(0), blocks_.at(I.blocks[0]), blocks_.at(I.blocks[1]));
            break;
        case Op::Unreachable:
            b_.unreachable();
            break;
        }
    }
};

} // namespace

std::unique_ptr<lir::Module> lower(const Module &m, const LowerOptions &o) {
    return Lowerer(m, o).run();
}

} // namespace saqut::hir

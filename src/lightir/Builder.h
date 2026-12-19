// LightIR Builder: the API used by the HeavyIR -> LightIR lowering (and by the tests).
// Deliberately kept similar to LLVM's IRBuilder.
#pragma once

#include "lightir/IR.h"

namespace saqut::lir {

class Builder {
public:
    explicit Builder(Module &m) : m_(m), t_(m.types) {}

    void setInsertPoint(BasicBlock *bb) { bb_ = bb; }
    BasicBlock *insertBlock() const { return bb_; }
    Module &module() { return m_; }
    TypeContext &types() { return t_; }

    // Attach a source location to all following instructions (DWARF). file: Module::addFile() index, 0 = no location.
    void setLoc(unsigned file, unsigned line, unsigned col = 0) { loc_ = {file, line, col}; }
    void clearLoc() { loc_ = {}; }

    // ---- $variables
    // Declared at the start of the function; becomes an alloca in the entry block in LLVM.
    Variable *var(Type *t, std::string name, Value *init = nullptr) {
        auto *v = bb_->parent->addVar(t, std::move(name), init);
        v->loc = loc_;
        return v;
    }
    // $v = x. If x is an instruction just produced in this block, its result is written straight to $v
    // (`$i = add i64 $i, 1`), otherwise `$v = copy T x` is produced.
    void assign(Variable *v, Value *x) {
        if (x->vkind == ValueKind::Instruction && !bb_->insts.empty() && bb_->insts.back().get() == x &&
            !static_cast<Instruction *>(x)->dest) {
            auto *I = static_cast<Instruction *>(x);
            I->dest = v;
            I->name.clear();
            return;
        }
        copyTo(v, x);
    }
    // Always produces `$v = copy T x` (choose this if x is also used elsewhere)
    void copyTo(Variable *v, Value *x) {
        auto *I = make(Opcode::Copy, x->type, "");
        I->ops = {x};
        I->dest = v;
    }

    // ---- constants
    Value *i1(bool b) { return m_.constBool(b); }
    Value *i8(int8_t v) { return m_.constInt(t_.i8(), (u128)(i128)v); }
    Value *i32(int32_t v) { return m_.constInt(t_.i32(), (u128)(i128)v); }
    Value *i64(int64_t v) { return m_.constInt(t_.i64(), (u128)(i128)v); }
    Value *intConst(Type *t, int64_t v) { return m_.constInt(t, (u128)(i128)v); }
    Value *f64(double v) { return m_.constFloat(t_.f64(), v); }
    Value *f32(float v) { return m_.constFloat(t_.f32(), v); }
    Value *dec(const std::string &lit) { return m_.constDec(lit); }
    Value *null() { return m_.constNull(); }
    Value *zero(Type *t) { return m_.constZero(t); }
    Value *funcAddr(Function *f) { return m_.funcAddr(f); }

    // ---- integer
    Value *add(Value *a, Value *b, std::string n = "") { return bin(Opcode::Add, a, b, n); }
    Value *sub(Value *a, Value *b, std::string n = "") { return bin(Opcode::Sub, a, b, n); }
    Value *mul(Value *a, Value *b, std::string n = "") { return bin(Opcode::Mul, a, b, n); }
    Value *sdiv(Value *a, Value *b, std::string n = "") { return bin(Opcode::SDiv, a, b, n); }
    Value *udiv(Value *a, Value *b, std::string n = "") { return bin(Opcode::UDiv, a, b, n); }
    Value *srem(Value *a, Value *b, std::string n = "") { return bin(Opcode::SRem, a, b, n); }
    Value *urem(Value *a, Value *b, std::string n = "") { return bin(Opcode::URem, a, b, n); }
    Value *and_(Value *a, Value *b, std::string n = "") { return bin(Opcode::And, a, b, n); }
    Value *or_(Value *a, Value *b, std::string n = "") { return bin(Opcode::Or, a, b, n); }
    Value *xor_(Value *a, Value *b, std::string n = "") { return bin(Opcode::Xor, a, b, n); }
    Value *shl(Value *a, Value *b, std::string n = "") { return bin(Opcode::Shl, a, b, n); }
    Value *lshr(Value *a, Value *b, std::string n = "") { return bin(Opcode::LShr, a, b, n); }
    Value *ashr(Value *a, Value *b, std::string n = "") { return bin(Opcode::AShr, a, b, n); }

    // ---- float
    Value *fadd(Value *a, Value *b, std::string n = "") { return bin(Opcode::FAdd, a, b, n); }
    Value *fsub(Value *a, Value *b, std::string n = "") { return bin(Opcode::FSub, a, b, n); }
    Value *fmul(Value *a, Value *b, std::string n = "") { return bin(Opcode::FMul, a, b, n); }
    Value *fdiv(Value *a, Value *b, std::string n = "") { return bin(Opcode::FDiv, a, b, n); }
    Value *frem(Value *a, Value *b, std::string n = "") { return bin(Opcode::FRem, a, b, n); }
    Value *fneg(Value *a, std::string n = "") { return un(Opcode::FNeg, a, n); }

    // ---- decimal
    Value *dadd(Value *a, Value *b, std::string n = "") { return bin(Opcode::DAdd, a, b, n); }
    Value *dsub(Value *a, Value *b, std::string n = "") { return bin(Opcode::DSub, a, b, n); }
    Value *dmul(Value *a, Value *b, std::string n = "") { return bin(Opcode::DMul, a, b, n); }
    Value *ddiv(Value *a, Value *b, std::string n = "") { return bin(Opcode::DDiv, a, b, n); }
    Value *dneg(Value *a, std::string n = "") { return un(Opcode::DNeg, a, n); }

    // ---- comparison
    Value *icmp(Pred p, Value *a, Value *b, std::string n = "") {
        auto *I = make(Opcode::ICmp, t_.i1(), n);
        I->pred = p;
        I->ops = {a, b};
        return I;
    }
    Value *fcmp(Pred p, Value *a, Value *b, std::string n = "") {
        auto *I = make(Opcode::FCmp, t_.i1(), n);
        I->pred = p;
        I->ops = {a, b};
        return I;
    }

    // ---- conversion
    Value *cast(Opcode op, Value *v, Type *to, std::string n = "") {
        auto *I = make(op, to, n);
        I->ops = {v};
        return I;
    }
    Value *trunc(Value *v, Type *to, std::string n = "") { return cast(Opcode::Trunc, v, to, n); }
    Value *zext(Value *v, Type *to, std::string n = "") { return cast(Opcode::ZExt, v, to, n); }
    Value *sext(Value *v, Type *to, std::string n = "") { return cast(Opcode::SExt, v, to, n); }
    Value *sitofp(Value *v, Type *to, std::string n = "") { return cast(Opcode::SIToFP, v, to, n); }
    Value *fptosi(Value *v, Type *to, std::string n = "") { return cast(Opcode::FPToSI, v, to, n); }
    Value *ptrToInt(Value *v, std::string n = "") { return cast(Opcode::PtrToInt, v, t_.i64(), n); }
    Value *intToPtr(Value *v, std::string n = "") { return cast(Opcode::IntToPtr, v, t_.ptr(), n); }
    Value *bitcast(Value *v, Type *to, std::string n = "") { return cast(Opcode::Bitcast, v, to, n); }
    Value *intToDec(Value *v, std::string n = "") { return cast(Opcode::IntToDec, v, t_.dec(), n); }
    Value *decToInt(Value *v, Type *to, std::string n = "") { return cast(Opcode::DecToInt, v, to, n); }

    // ---- memory
    Value *alloca_(Type *t, std::string n = "") {
        auto *I = make(Opcode::Alloca, t_.ptr(), n);
        I->auxType = t;
        return I;
    }
    Instruction *load(Type *t, Value *ptr, std::string n = "", Ordering o = Ordering::NotAtomic,
                      MemoryClass memoryClass = MemoryClass::Any) {
        auto *I = make(Opcode::Load, t, n);
        I->ops = {ptr};
        I->ordering = o;
        I->memoryClass = memoryClass;
        return I;
    }
    Instruction *store(Value *v, Value *ptr, Ordering o = Ordering::NotAtomic,
                       MemoryClass memoryClass = MemoryClass::Any) {
        auto *I = make(Opcode::Store, t_.voidTy(), "");
        I->ops = {v, ptr};
        I->ordering = o;
        I->memoryClass = memoryClass;
        return I;
    }
    // LLVM getelementptr: srcElem is the source element type, idx is the index list
    Value *gep(Type *srcElem, Value *base, std::vector<Value *> idx, std::string n = "", bool inBounds = true) {
        auto *I = make(Opcode::GEP, t_.ptr(), n);
        I->auxType = srcElem;
        I->inBounds = inBounds;
        I->ops.push_back(base);
        for (auto *v : idx) I->ops.push_back(v);
        return I;
    }

    // ---- atomic
    Value *atomicRMW(RMWOp op, Value *ptr, Value *v, Ordering o = Ordering::SeqCst, std::string n = "") {
        auto *I = make(Opcode::AtomicRMW, v->type, n);
        I->rmw = op;
        I->ops = {ptr, v};
        I->ordering = o;
        return I;
    }
    // returns { T old, i1 succeeded }
    Value *cmpXchg(Value *ptr, Value *expected, Value *desired, Ordering o = Ordering::SeqCst, std::string n = "") {
        auto *I = make(Opcode::CmpXchg, t_.structTy({expected->type, t_.i1()}), n);
        I->ops = {ptr, expected, desired};
        I->ordering = o;
        return I;
    }
    void fence(Ordering o = Ordering::SeqCst) { make(Opcode::Fence, t_.voidTy(), "")->ordering = o; }

    // ---- aggregate SSA
    Value *extractValue(Value *agg, std::vector<unsigned> idx, std::string n = "") {
        Type *t = agg->type;
        for (auto i : idx) t = t->isStruct() ? t->fields[i] : t->elem;
        auto *I = make(Opcode::ExtractValue, t, n);
        I->ops = {agg};
        I->indices = std::move(idx);
        return I;
    }
    Value *insertValue(Value *agg, Value *v, std::vector<unsigned> idx, std::string n = "") {
        auto *I = make(Opcode::InsertValue, agg->type, n);
        I->ops = {agg, v};
        I->indices = std::move(idx);
        return I;
    }

    // ---- calls
    Instruction *call(Function *f, std::vector<Value *> args, std::string n = "") {
        auto *I = make(Opcode::Call, f->retType, n);
        I->callee = f;
        I->ops = std::move(args);
        return I;
    }
    Instruction *callIndirect(Type *fnTy, Value *fnPtr, std::vector<Value *> args, std::string n = "") {
        auto *I = make(Opcode::CallIndirect, fnTy->elem, n);
        I->auxType = fnTy;
        I->ops.push_back(fnPtr);
        for (auto *a : args) I->ops.push_back(a);
        return I;
    }
    Value *intrinsic(Intrin i, std::vector<Value *> args, std::string n = "") {
        auto *I = make(Opcode::Intrinsic, intrinResultType(t_, i, args), n);
        I->intrin = i;
        I->ops = std::move(args);
        return I;
    }
    Value *inlineAsm(Type *ret, std::string text, std::string constraints, std::vector<Value *> args,
                     bool sideEffect = true, std::string n = "") {
        auto *I = make(Opcode::InlineAsm, ret, n);
        I->asmText = std::move(text);
        I->asmConstraints = std::move(constraints);
        I->asmSideEffect = sideEffect;
        I->ops = std::move(args);
        return I;
    }
    // Linux syscall: number + at most 6 arguments (all i64). Returns i64 (-errno if negative).
    Value *syscall(Value *nr, std::vector<Value *> args, std::string n = "") {
        auto *I = make(Opcode::Syscall, t_.i64(), n);
        I->ops.push_back(nr);
        for (auto *a : args) I->ops.push_back(a);
        return I;
    }

    // ---- shadow stack
    void gcRootStore(unsigned slot, Value *v) {
        auto *I = make(Opcode::GcRootStore, t_.voidTy(), "");
        I->slot = slot;
        I->ops = {v};
    }
    Value *gcRootLoad(unsigned slot, std::string n = "") {
        auto *I = make(Opcode::GcRootLoad, t_.ptr(), n);
        I->slot = slot;
        return I;
    }

    // ---- debug: bind an alloca to its source variable
    void dbgDeclare(Value *alloca, std::string varName, Type *varType) {
        auto *I = make(Opcode::DbgDeclare, t_.voidTy(), "");
        I->name = std::move(varName);
        I->auxType = varType;
        I->ops = {alloca};
    }

    // ---- other
    Value *select(Value *c, Value *a, Value *b, std::string n = "") {
        auto *I = make(Opcode::Select, a->type, n);
        I->ops = {c, a, b};
        return I;
    }

    // ---- terminator
    void ret(Value *v = nullptr) {
        auto *I = make(Opcode::Ret, t_.voidTy(), "");
        if (v) I->ops = {v};
    }
    void br(BasicBlock *to) {
        auto *I = make(Opcode::Br, t_.voidTy(), "");
        I->blocks = {to};
    }
    void condBr(Value *c, BasicBlock *t, BasicBlock *f, BranchHint h = BranchHint::None) {
        auto *I = make(Opcode::CondBr, t_.voidTy(), "");
        I->ops = {c};
        I->blocks = {t, f};
        I->hint = h;
    }
    Instruction *switch_(Value *cond, BasicBlock *defaultBB) {
        auto *I = make(Opcode::Switch, t_.voidTy(), "");
        I->ops = {cond};
        I->blocks = {defaultBB};
        return I;
    }
    void unreachable() { make(Opcode::Unreachable, t_.voidTy(), ""); }

private:
    Module &m_;
    TypeContext &t_;
    BasicBlock *bb_ = nullptr;
    SrcLoc loc_;

    Instruction *make(Opcode op, Type *t, std::string n) {
        auto I = std::make_unique<Instruction>(op, t);
        I->name = std::move(n);
        I->parent = bb_;
        I->loc = loc_;
        bb_->insts.push_back(std::move(I));
        return bb_->insts.back().get();
    }
    Value *bin(Opcode op, Value *a, Value *b, std::string &n) {
        auto *I = make(op, a->type, std::move(n));
        I->ops = {a, b};
        return I;
    }
    Value *un(Opcode op, Value *a, std::string &n) {
        auto *I = make(op, a->type, std::move(n));
        I->ops = {a};
        return I;
    }
};

} // namespace saqut::lir

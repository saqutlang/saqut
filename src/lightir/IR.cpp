#include "lightir/IR.h"

#include <algorithm>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>

namespace saqut::lir {

// ---------------------------------------------------------------- Type

std::string Type::str() const {
    switch (kind) {
    case TypeKind::Void: return "void";
    case TypeKind::Int: return "i" + std::to_string(bits);
    case TypeKind::Float: return bits == 32 ? "f32" : "f64";
    case TypeKind::Ptr: return "ptr";
    case TypeKind::Dec: return "dec";
    case TypeKind::Array: return "[" + std::to_string(count) + " x " + elem->str() + "]";
    case TypeKind::Struct: {
        if (!name.empty()) return name;
        std::string s = "{ ";
        for (size_t i = 0; i < fields.size(); ++i) s += (i ? ", " : "") + fields[i]->str();
        return s + " }";
    }
    case TypeKind::Func: {
        std::string s = elem->str() + " (";
        for (size_t i = 0; i < fields.size(); ++i) s += (i ? ", " : "") + fields[i]->str();
        return s + ")";
    }
    }
    return "?";
}

TypeContext::TypeContext() : ints_(129, nullptr) {
    void_ = make(std::make_unique<Type>(TypeKind::Void));
    f32_ = make(std::make_unique<Type>(TypeKind::Float, 32));
    f64_ = make(std::make_unique<Type>(TypeKind::Float, 64));
    ptr_ = make(std::make_unique<Type>(TypeKind::Ptr, 64));
    dec_ = make(std::make_unique<Type>(TypeKind::Dec, 128));
}

Type *TypeContext::make(std::unique_ptr<Type> t) {
    owned_.push_back(std::move(t));
    return owned_.back().get();
}

Type *TypeContext::intTy(unsigned bits) {
    if (bits == 0 || bits > 128) return nullptr;
    if (!ints_[bits]) ints_[bits] = make(std::make_unique<Type>(TypeKind::Int, bits));
    return ints_[bits];
}

Type *TypeContext::structTy(std::vector<Type *> fields, std::string name) {
    if (name.empty()) // literal struct'lar yapısal olarak uniqued
        for (auto &t : owned_)
            if (t->kind == TypeKind::Struct && t->name.empty() && t->fields == fields) return t.get();
    auto t = std::make_unique<Type>(TypeKind::Struct);
    t->fields = std::move(fields);
    t->name = std::move(name);
    return make(std::move(t));
}

std::vector<Type *> TypeContext::namedStructs() const {
    std::vector<Type *> r;
    for (auto &t : owned_)
        if (t->kind == TypeKind::Struct && !t->name.empty()) r.push_back(t.get());
    return r;
}

Type *TypeContext::arrayTy(Type *elem, uint64_t count) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::Array && t->elem == elem && t->count == count) return t.get();
    auto t = std::make_unique<Type>(TypeKind::Array);
    t->elem = elem;
    t->count = count;
    return make(std::move(t));
}

Type *TypeContext::funcTy(Type *ret, std::vector<Type *> params) {
    for (auto &t : owned_)
        if (t->kind == TypeKind::Func && t->elem == ret && t->fields == params) return t.get();
    auto t = std::make_unique<Type>(TypeKind::Func);
    t->elem = ret;
    t->fields = std::move(params);
    return make(std::move(t));
}

// ---------------------------------------------------------------- Function / Block

Function::Function(Module *m, std::string n, Type *ret, const std::vector<Type *> &params)
    : name(std::move(n)), retType(ret), paramAttrs(params.size()), parent(m) {
    for (unsigned i = 0; i < params.size(); ++i)
        args.push_back(std::make_unique<Argument>(params[i], this, i));
}

BasicBlock *Function::addBlock(std::string n) {
    blocks.push_back(std::make_unique<BasicBlock>(std::move(n), this));
    return blocks.back().get();
}

Variable *Function::addVar(Type *t, std::string n, Value *init) {
    vars.push_back(std::make_unique<Variable>(t, this, std::move(n)));
    vars.back()->init = init;
    return vars.back().get();
}

Variable *Function::getVar(const std::string &n) const {
    for (auto &v : vars)
        if (v->name == n) return v.get();
    return nullptr;
}

Type *Function::funcType() const {
    std::vector<Type *> ps;
    for (auto &a : args) ps.push_back(a->type);
    return parent->types.funcTy(retType, ps);
}

std::vector<BasicBlock *> BasicBlock::successors() const {
    if (auto *t = terminator()) return t->blocks;
    return {};
}

// ---------------------------------------------------------------- Module

Function *Module::addFunction(std::string n, Type *ret, const std::vector<Type *> &params, Linkage l) {
    funcs_.push_back(std::make_unique<Function>(this, std::move(n), ret, params));
    funcs_.back()->linkage = l;
    return funcs_.back().get();
}

DIType *Module::addDIType(DIType::Kind k) {
    ditypes_.push_back(std::make_unique<DIType>(k));
    ditypes_.back()->id = (unsigned)ditypes_.size() - 1;
    return ditypes_.back().get();
}

unsigned Module::addFile(const std::string &path) {
    for (size_t i = 0; i < files.size(); ++i)
        if (files[i] == path) return (unsigned)i + 1;
    files.push_back(path);
    return (unsigned)files.size();
}

Function *Module::getFunction(const std::string &n) const {
    for (auto &f : funcs_)
        if (f->name == n) return f.get();
    return nullptr;
}

Global *Module::addGlobal(std::string n, Type *valueType, bool isConstant) {
    globals_.push_back(std::make_unique<Global>(types.ptr(), valueType, std::move(n)));
    globals_.back()->isConstant = isConstant;
    return globals_.back().get();
}

Global *Module::addString(std::string n, const std::string &bytes, bool nulTerminate) {
    auto *g = addGlobal(std::move(n), types.arrayTy(types.i8(), bytes.size() + (nulTerminate ? 1 : 0)), true);
    g->bytes.assign(bytes.begin(), bytes.end());
    if (nulTerminate) g->bytes.push_back(0);
    return g;
}

ConstInt *Module::constInt(Type *t, u128 v) {
    if (t->bits < 128) v &= (((u128)1) << t->bits) - 1;
    consts_.push_back(std::make_unique<ConstInt>(t, v));
    return static_cast<ConstInt *>(consts_.back().get());
}

ConstFloat *Module::constFloat(Type *t, double v) {
    consts_.push_back(std::make_unique<ConstFloat>(t, v));
    return static_cast<ConstFloat *>(consts_.back().get());
}

ConstDec *Module::constDecRaw(i128 raw) {
    consts_.push_back(std::make_unique<ConstDec>(types.dec(), raw));
    return static_cast<ConstDec *>(consts_.back().get());
}

ConstDec *Module::constDec(const std::string &literal) {
    i128 raw = 0;
    parseDecimal(literal, raw); // frontend literal'i zaten doğrulamış olmalı
    return constDecRaw(raw);
}

ConstZero *Module::constZero(Type *t) {
    consts_.push_back(std::make_unique<ConstZero>(t));
    return static_cast<ConstZero *>(consts_.back().get());
}

ConstBytes *Module::constBytes(const std::string &b) {
    consts_.push_back(std::make_unique<ConstBytes>(types.arrayTy(types.i8(), b.size()), b));
    return static_cast<ConstBytes *>(consts_.back().get());
}
ConstSizeOf *Module::sizeOf(Type *t) {
    consts_.push_back(std::make_unique<ConstSizeOf>(types.i64(), t));
    return static_cast<ConstSizeOf *>(consts_.back().get());
}
ConstOffsetOf *Module::offsetOf(Type *t, unsigned f) {
    consts_.push_back(std::make_unique<ConstOffsetOf>(types.i64(), t, f));
    return static_cast<ConstOffsetOf *>(consts_.back().get());
}

ConstFunc *Module::funcAddr(Function *f) {
    consts_.push_back(std::make_unique<ConstFunc>(types.ptr(), f));
    return static_cast<ConstFunc *>(consts_.back().get());
}

// ---------------------------------------------------------------- Intrinsic tipleri

Type *intrinResultType(TypeContext &t, Intrin i, const std::vector<Value *> &ops) {
    switch (i) {
    case Intrin::Memcpy: case Intrin::Memmove: case Intrin::Memset:
    case Intrin::Trap: case Intrin::DebugTrap: case Intrin::Assume: case Intrin::Prefetch:
        return t.voidTy();
    case Intrin::SAddOv: case Intrin::UAddOv: case Intrin::SSubOv:
    case Intrin::USubOv: case Intrin::SMulOv: case Intrin::UMulOv:
        return t.structTy({ops[0]->type, t.i1()});
    case Intrin::ReadCycleCounter: return t.i64();
    default: return ops[0]->type;
    }
}

// ---------------------------------------------------------------- Decimal yardımcıları

bool parseDecimal(const std::string &s, i128 &out) {
    size_t i = 0;
    bool neg = false;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) neg = s[i++] == '-';
    i128 ip = 0, fp = 0;
    unsigned fd = 0;
    bool any = false, dot = false;
    for (; i < s.size(); ++i) {
        char c = s[i];
        if (c == '_') continue;
        if (c == '.' && !dot) { dot = true; continue; }
        if (c < '0' || c > '9') return false;
        any = true;
        if (!dot) ip = ip * 10 + (c - '0');
        else if (fd < DEC_SCALE) { fp = fp * 10 + (c - '0'); ++fd; }
        // DEC_SCALE'den fazla kesir hanesi kesilir
    }
    if (!any) return false;
    while (fd < DEC_SCALE) { fp *= 10; ++fd; }
    out = ip * (i128)DEC_ONE + fp;
    if (neg) out = -out;
    return true;
}

std::string formatI128(i128 v) {
    if (v == 0) return "0";
    bool neg = v < 0;
    u128 u = neg ? (u128)(-(v + 1)) + 1 : (u128)v;
    std::string s;
    while (u) { s += char('0' + (int)(u % 10)); u /= 10; }
    if (neg) s += '-';
    std::reverse(s.begin(), s.end());
    return s;
}

std::string formatDecimal(i128 raw) {
    bool neg = raw < 0;
    u128 u = neg ? (u128)(-(raw + 1)) + 1 : (u128)raw;
    u128 ip = u / (u128)DEC_ONE, fp = u % (u128)DEC_ONE;
    std::string s = (neg ? "-" : "") + formatI128((i128)ip);
    if (fp) {
        std::string f = formatI128((i128)fp);
        f = std::string(DEC_SCALE - f.size(), '0') + f;
        while (!f.empty() && f.back() == '0') f.pop_back();
        s += "." + f;
    }
    return s;
}

// ---------------------------------------------------------------- İsimler

const char *opcodeName(Opcode op) {
    static const char *names[] = {
        "add", "sub", "mul", "sdiv", "udiv", "srem", "urem", "and", "or", "xor", "shl", "lshr", "ashr",
        "fadd", "fsub", "fmul", "fdiv", "frem", "fneg",
        "dadd", "dsub", "dmul", "ddiv", "dneg",
        "icmp", "fcmp",
        "trunc", "zext", "sext", "fptrunc", "fpext", "fptosi", "fptoui", "sitofp", "uitofp",
        "ptrtoint", "inttoptr", "bitcast", "inttodec", "dectoint",
        "alloca", "load", "store", "gep",
        "atomicrmw", "cmpxchg", "fence",
        "extractvalue", "insertvalue",
        "call", "call_indirect", "intrinsic", "asm", "syscall",
        "gcroot.store", "gcroot.load",
        "dbg.declare",
        "copy",
        "select",
        "ret", "br", "condbr", "switch", "unreachable",
    };
    static_assert(sizeof(names) / sizeof(names[0]) == (size_t)Opcode::Unreachable + 1);
    return names[(unsigned)op];
}

const char *predName(Pred p) {
    static const char *names[] = {"",    "eq",  "ne",  "slt", "sle", "sgt", "sge", "ult", "ule", "ugt",
                                  "uge", "oeq", "one", "olt", "ole", "ogt", "oge", "uno", "ord"};
    return names[(unsigned)p];
}

const char *orderingName(Ordering o) {
    static const char *names[] = {"", "relaxed", "acquire", "release", "acq_rel", "seq_cst"};
    return names[(unsigned)o];
}

const char *rmwName(RMWOp o) {
    static const char *names[] = {"xchg", "add", "sub", "and", "or", "xor", "max", "min", "umax", "umin"};
    return names[(unsigned)o];
}

const char *intrinName(Intrin i) {
    static const char *names[] = {
        "memcpy", "memmove", "memset",
        "sqrt", "fabs", "floor", "ceil", "round", "ftrunc", "fma", "fmin", "fmax",
        "abs", "smin", "smax", "umin", "umax", "ctpop", "ctlz", "cttz", "bswap",
        "sadd.ov", "uadd.ov", "ssub.ov", "usub.ov", "smul.ov", "umul.ov",
        "trap", "debugtrap", "expect", "assume", "prefetch", "readcyclecounter",
    };
    static_assert(sizeof(names) / sizeof(names[0]) == (size_t)Intrin::ReadCycleCounter + 1);
    return names[(unsigned)i];
}

// ---------------------------------------------------------------- Verifier

namespace {

class Verifier {
public:
    explicit Verifier(const Module &m) : m_(m) {}

    std::vector<std::string> run() {
        for (auto &f : m_.functions())
            if (!f->isDeclaration()) fn(*f);
        return std::move(errs_);
    }

private:
    const Module &m_;
    std::vector<std::string> errs_;
    const Function *f_ = nullptr;

    void err(const BasicBlock *bb, const Instruction *I, const std::string &msg) {
        if (I && I->textLine) errs_.push_back(std::to_string(I->textLine) + ":" + std::to_string(I->textCol) + ": " + msg);
        else if (!I && bb && bb->textLine)
            errs_.push_back(std::to_string(bb->textLine) + ":" + std::to_string(bb->textCol) + ": " + msg);
        else errs_.push_back("@" + f_->name + (bb ? "/" + bb->name : "") + ": " + msg);
    }
    void errVar(const Variable *v, const std::string &msg) {
        if (v->textLine) errs_.push_back(std::to_string(v->textLine) + ":" + std::to_string(v->textCol) + ": " + msg);
        else errs_.push_back("@" + f_->name + ": $" + v->name + ": " + msg);
    }

    void fn(const Function &f) {
        f_ = &f;
        if (f.gcSlots && (f.gcCtxArg < 0 || f.gcCtxArg >= (int)f.args.size() || !f.args[f.gcCtxArg]->type->isPtr()))
            err(nullptr, nullptr, "gc fonksiyonu geçerli bir ptr ctx parametresi istiyor");
        for (auto &v : f.vars) {
            if (v->type->isVoid()) errVar(v.get(), "$" + v->name + " void olamaz");
            if (v->init) {
                if (v->init->vkind == ValueKind::Instruction || v->init->vkind == ValueKind::Variable)
                    errVar(v.get(), "$" + v->name + " başlangıç değeri sabit, parametre veya global olmalı");
                else if (v->init->type != v->type)
                    errVar(v.get(), "$" + v->name + " tipi " + v->type->str() + ", başlangıç değeri " + v->init->type->str());
            }
        }
        std::unordered_map<const Instruction *, size_t> pos; // blok içi sıra
        for (auto &bb : f.blocks)
            for (size_t i = 0; i < bb->insts.size(); ++i) pos[bb->insts[i].get()] = i;

        for (auto &bb : f.blocks) {
            bool anyTerm = false;
            for (auto &I : bb->insts) anyTerm |= I->isTerminator();
            if (!anyTerm) err(bb.get(), nullptr, "blok '" + bb->name + "' bir terminator (ret/br/switch/unreachable) ile bitmiyor");
            for (size_t i = 0; i < bb->insts.size(); ++i) {
                auto &I = *bb->insts[i];
                if (I.isTerminator() && i + 1 != bb->insts.size()) {
                    auto &next = *bb->insts[i + 1];
                    err(bb.get(), &next, "ulaşılamaz komut: blok '" + bb->name + "' daha önce bir terminator ile bitti");
                }
                inst(*bb, I, i, pos);
            }
        }
    }

    void inst(const BasicBlock &bb, const Instruction &I, size_t idx,
              const std::unordered_map<const Instruction *, size_t> &pos) {
        std::string on = opcodeName(I.op);
        auto E = [&](const std::string &m) { err(&bb, &I, m); };

        // operandlar: var mı, kapsam kuralları
        for (auto *v : I.ops) {
            if (!v) { E(on + ": eksik operand"); return; }
            if (v->vkind == ValueKind::Instruction) {
                auto *d = static_cast<const Instruction *>(v);
                if (d->parent != &bb)
                    E("%" + d->name + " blok '" + (d->parent ? d->parent->name : "?") + "' içinde tanımlı; blok '" + bb.name +
                      "' içinde kullanılamaz (bloklar arası değerler $değişken ile taşınır)");
                else if (pos.at(d) >= idx) E("%" + d->name + " tanımlanmadan önce kullanılıyor");
                if (d->dest) E("%" + d->name + " bir $değişkene yazıldı, değer olarak kullanılamaz");
            } else if (v->vkind == ValueKind::Variable) {
                if (static_cast<const Variable *>(v)->parent != f_) E("$" + v->name + " bu fonksiyona ait değil");
            } else if (v->vkind == ValueKind::Argument) {
                if (static_cast<const Argument *>(v)->parent != f_) E("%" + v->name + " bu fonksiyonun parametresi değil");
            }
        }
        if (I.dest) {
            if (I.dest->parent != f_) E("$" + I.dest->name + " bu fonksiyona ait değil");
            else if (I.type->isVoid()) E(on + " değer üretmiyor, $" + I.dest->name + " değişkenine atanamaz");
            else if (I.dest->type != I.type)
                E("$" + I.dest->name + " tipi " + I.dest->type->str() + ", atanan değer " + I.type->str());
        }
        auto same = [&](size_t a, const Type *t, const char *what) {
            if (a < I.ops.size() && I.ops[a]->type != t)
                E(on + ": " + what + " tipi " + I.ops[a]->type->str() + ", beklenen " + t->str());
        };

        if (I.op <= Opcode::DNeg) { // aritmetik
            for (size_t k = 0; k < I.ops.size(); ++k) same(k, I.type, "operand");
            bool ok = I.op <= Opcode::AShr ? I.type->isInt()
                    : I.op <= Opcode::FNeg ? I.type->isFloat()
                                           : I.type->isDec();
            if (!ok) E(on + ": " + I.type->str() + " tipiyle kullanılamaz");
            return;
        }
        auto &tc = const_cast<TypeContext &>(m_.types);
        switch (I.op) {
        case Opcode::ICmp:
        case Opcode::FCmp:
            if (I.ops.size() == 2 && I.ops[0]->type != I.ops[1]->type)
                E(std::string(predName(I.pred)) + ": operand tipleri farklı (" + I.ops[0]->type->str() + ", " +
                  I.ops[1]->type->str() + ")");
            break;
        case Opcode::Ret:
            if (f_->retType->isVoid() ? !I.ops.empty() : (I.ops.size() != 1))
                E("ret: fonksiyon " + f_->retType->str() + " döndürüyor");
            else same(0, f_->retType, "dönüş değeri");
            break;
        case Opcode::Call:
            if (I.ops.size() != I.callee->args.size())
                E("@" + I.callee->name + " " + std::to_string(I.callee->args.size()) + " argüman bekliyor, " +
                  std::to_string(I.ops.size()) + " verildi");
            else
                for (size_t a = 0; a < I.ops.size(); ++a) same(a, I.callee->args[a]->type, "argüman");
            if (I.type != I.callee->retType) E("@" + I.callee->name + " dönüş tipi " + I.callee->retType->str());
            break;
        case Opcode::CallIndirect:
            if (!I.auxType || I.auxType->kind != TypeKind::Func) E("dolaylı çağrının fonksiyon tipi yok");
            else if (I.ops.size() - 1 != I.auxType->fields.size()) E("dolaylı çağrı argüman sayısı yanlış");
            else {
                same(0, tc.ptr(), "fonksiyon pointer'ı");
                for (size_t a = 1; a < I.ops.size(); ++a) same(a, I.auxType->fields[a - 1], "argüman");
            }
            break;
        case Opcode::CondBr: same(0, tc.i1(), "koşul"); break;
        case Opcode::Switch:
            for (size_t c = 1; c < I.ops.size(); ++c) {
                if (I.ops[c]->vkind != ValueKind::ConstInt) E("switch case değeri sabit tamsayı olmalı");
                same(c, I.ops[0]->type, "case");
            }
            break;
        case Opcode::Load: same(0, tc.ptr(), "adres"); break;
        case Opcode::Store: same(1, tc.ptr(), "adres"); break;
        case Opcode::GEP: same(0, tc.ptr(), "taban"); break;
        case Opcode::AtomicRMW:
            same(0, tc.ptr(), "adres");
            same(1, I.type, "değer");
            if (I.ordering == Ordering::NotAtomic) E("atomicrmw: bellek sıralaması gerekli");
            break;
        case Opcode::CmpXchg:
            same(0, tc.ptr(), "adres");
            if (I.ops.size() == 3 && I.ops[1]->type != I.ops[2]->type) E("cmpxchg: beklenen/yeni değer tipleri farklı");
            if (I.ordering == Ordering::NotAtomic) E("cmpxchg: bellek sıralaması gerekli");
            break;
        case Opcode::Select:
            same(0, tc.i1(), "koşul");
            same(1, I.type, "değer");
            same(2, I.type, "değer");
            break;
        case Opcode::Copy: same(0, I.type, "değer"); if (!I.dest) E("copy sonucu bir $değişkene yazılmalı"); break;
        case Opcode::GcRootStore:
        case Opcode::GcRootLoad:
            if (I.slot >= f_->gcSlots) E(on + ": slot " + std::to_string(I.slot) + ", fonksiyonda gc(" + std::to_string(f_->gcSlots) + ")");
            break;
        case Opcode::Syscall:
            if (I.ops.empty() || I.ops.size() > 7) E("syscall: 1 numara + en fazla 6 argüman");
            break;
        default: break;
        }
    }
};

} // namespace

std::vector<std::string> verify(const Module &m) { return Verifier(m).run(); }

} // namespace saqut::lir

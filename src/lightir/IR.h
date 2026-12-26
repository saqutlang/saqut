// LightIR: the saqut light IR. Text format extension: .lir
//
//   Kod -> AST -> HeavyIR -> LightIR -> LLVM IR -> native
//
// LightIR is a subset of LLVM IR without SSA and phi, independent of the LLVM version.
// Every instruction has an exact LLVM counterpart. LLVM builds the SSA (mem2reg/SROA),
// just like Clang does.
//
// Value model:
//  - $name : a mutable local variable declared with its type at the start of the function
//            (an alloca in the entry block in LLVM; read = load, assign = store)
//  - %name : a temporary value; single-assignment and usable ONLY in the block where it is defined
//  - %param: function parameters are immutable and usable in every block
//  - Every value carried between blocks goes through a $variable. There is no phi.
//
// Design principles:
//  - There are NO high-level ops such as field_get / new_array; those are HeavyIR's job.
//  - Everything LLVM offers directly (arithmetic, cmp, cast, memory, atomic,
//    intrinsic, inline asm, attribute, DWARF) has an exact counterpart here.
//  - Tedious but mechanical work in LLVM becomes a single op/flag here:
//      * `dec` type       -> inline i128/i256 arithmetic (no runtime call)
//      * `syscall`        -> inline asm per target architecture (no libc)
//      * shadow stack     -> prologue/epilogue added automatically
//      * debug locations  -> DWARF through DIBuilder
//  - The backend trusts the frontend; the verifier is only a light check for debugging.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace saqut::lir {

using i128 = __int128;
using u128 = unsigned __int128;

// ---------------------------------------------------------------- Types

enum class TypeKind : uint8_t { Void, Int, Float, Ptr, Dec, Struct, Array, Func };

// `dec`: fixed-point decimal scaled by 10^DEC_SCALE inside an i128.
//   range ~ ±1.7e20, 18 fractional digits. Addition/subtraction is a single i128 operation.
inline constexpr unsigned DEC_SCALE = 18;
inline constexpr int64_t DEC_ONE = 1'000'000'000'000'000'000LL; // 10^18

class Type {
public:
    TypeKind kind;
    unsigned bits = 0;           // Int: 1..128, Float: 32/64
    std::vector<Type *> fields;  // struct fields / Func parameters
    Type *elem = nullptr;        // Array element / Func return type
    uint64_t count = 0;          // Array
    std::string name;            // Struct (if empty: structural/literal struct)

    explicit Type(TypeKind k, unsigned b = 0) : kind(k), bits(b) {}

    bool isVoid() const { return kind == TypeKind::Void; }
    bool isInt() const { return kind == TypeKind::Int; }
    bool isInt(unsigned b) const { return kind == TypeKind::Int && bits == b; }
    bool isFloat() const { return kind == TypeKind::Float; }
    bool isPtr() const { return kind == TypeKind::Ptr; }
    bool isDec() const { return kind == TypeKind::Dec; }
    bool isStruct() const { return kind == TypeKind::Struct; }
    bool isAggregate() const { return kind == TypeKind::Struct || kind == TypeKind::Array; }
    std::string str() const;
};

// Types are uniqued: the same type is always the same pointer (except named structs, which are nominal).
class TypeContext {
public:
    TypeContext();
    Type *voidTy() { return void_; }
    Type *i1() { return intTy(1); }
    Type *i8() { return intTy(8); }
    Type *i16() { return intTy(16); }
    Type *i32() { return intTy(32); }
    Type *i64() { return intTy(64); }
    Type *i128() { return intTy(128); }
    Type *intTy(unsigned bits);
    Type *f32() { return f32_; }
    Type *f64() { return f64_; }
    Type *ptr() { return ptr_; }
    Type *dec() { return dec_; }
    Type *structTy(std::vector<Type *> fields, std::string name = "");
    Type *arrayTy(Type *elem, uint64_t count);
    Type *funcTy(Type *ret, std::vector<Type *> params);
    // Named structs (in definition order); for the printer's `type %Name = {...}` lines
    std::vector<Type *> namedStructs() const;

private:
    std::vector<std::unique_ptr<Type>> owned_;
    std::vector<Type *> ints_; // index = bits
    Type *void_, *f32_, *f64_, *ptr_, *dec_;
    Type *make(std::unique_ptr<Type> t);
};

// ---------------------------------------------------------------- Values

class BasicBlock;
class Function;
class Module;

enum class ValueKind : uint8_t {
    ConstInt, ConstFloat, ConstDec, ConstZero, ConstFunc, ConstBytes, ConstSizeOf, ConstOffsetOf, Global, // constants
    Argument, Variable, Instruction,
};

class Value {
public:
    const ValueKind vkind;
    Type *type;
    std::string name; // if empty the printer assigns a number

    Value(ValueKind k, Type *t) : vkind(k), type(t) {}
    virtual ~Value() = default;
    bool isConstant() const { return vkind <= ValueKind::Global; }
};

class ConstInt : public Value {
public:
    u128 value; // bit pattern; width is type->bits
    ConstInt(Type *t, u128 v) : Value(ValueKind::ConstInt, t), value(v) {}
};

class ConstFloat : public Value {
public:
    double value;
    ConstFloat(Type *t, double v) : Value(ValueKind::ConstFloat, t), value(v) {}
};

class ConstDec : public Value {
public:
    i128 raw; // real value * 10^18
    ConstDec(Type *t, i128 r) : Value(ValueKind::ConstDec, t), raw(r) {}
};

// Zero value for each type: null for ptr, zeroinitializer for struct/array.
class ConstZero : public Value {
public:
    explicit ConstZero(Type *t) : Value(ValueKind::ConstZero, t) {}
};

// Address of a function (ptr). For function tables, callbacks and vtables.
class ConstFunc : public Value {
public:
    Function *func;
    ConstFunc(Type *ptrTy, Function *f) : Value(ValueKind::ConstFunc, ptrTy), func(f) {}
};

// Byte-array constant ([N x i8]); only in global initializers (e.g. a string body)
class ConstBytes : public Value {
public:
    std::string bytes;
    ConstBytes(Type *t, std::string b) : Value(ValueKind::ConstBytes, t), bytes(std::move(b)) {}
};

// sizeof(T) / offsetof(T, field): an i64 constant; its value is computed by LLVM's DataLayout
class ConstSizeOf : public Value {
public:
    Type *of;
    ConstSizeOf(Type *i64, Type *t) : Value(ValueKind::ConstSizeOf, i64), of(t) {}
};
class ConstOffsetOf : public Value {
public:
    Type *of;
    unsigned field;
    ConstOffsetOf(Type *i64, Type *t, unsigned f) : Value(ValueKind::ConstOffsetOf, i64), of(t), field(f) {}
};

enum class Linkage : uint8_t { Export, Internal, Extern };

// ---------------------------------------------------------------- Debug types (DWARF)
// A language-independent, flat model: the upper layer (HeavyIR) converts its own types into this,
// and the backend carries them into DWARF without understanding them. In text:  !N = ditype ...
struct DIType;
struct DIMember {
    std::string name;
    unsigned field;     // field index in `layout` (the offset is computed by DataLayout)
    DIType *type;
    bool artificial = false;
};
struct DIType {
    enum class Kind : uint8_t { Basic, Struct, Pointer, FlexArray } kind;
    enum class Enc : uint8_t { Signed, Unsigned, Float, Bool, Char } enc = Enc::Signed;
    std::string name;
    unsigned bits = 0;           // Basic
    bool isClass = false;        // Struct: whether it is DW_TAG_class_type
    Type *layout = nullptr;      // Struct: memory layout (a LightIR struct type)
    std::vector<DIMember> members;
    DIType *target = nullptr;    // Pointer target / FlexArray element
    unsigned id = 0;             // the !N in the text
    explicit DIType(Kind k) : kind(k) {}
};

// Global variable / constant data. Represents its address (ptr) as the value.
class Global : public Value {
public:
    Type *valueType;             // the type in memory
    std::vector<uint8_t> bytes;  // raw initial data (valueType = [N x i8])
    std::vector<Value *> elems;  // element-by-element initial value (array/struct constants)
    Value *init = nullptr;       // a single scalar initial value
    bool isConstant = false;     // read-only (.rodata)
    std::string section;         // custom section (e.g. ".saqut_debug"); empty = default
    Linkage linkage = Linkage::Internal;
    unsigned align = 0;

    Global(Type *ptrTy, Type *vt, std::string n) : Value(ValueKind::Global, ptrTy), valueType(vt) { name = std::move(n); }
};

class Argument : public Value {
public:
    Function *parent;
    unsigned index;
    Argument(Type *t, Function *f, unsigned i) : Value(ValueKind::Argument, t), parent(f), index(i) {}
};

// Source location: 1-based index into the Module::files table + line + column (0 = none)
struct SrcLoc {
    unsigned file = 0, line = 0, col = 0;
    bool valid() const { return file && line; }
};

// $variable: when used as an operand, the value at that point is read (load).
class Variable : public Value {
public:
    Function *parent;
    Value *init = nullptr; // optional initial value (constant, parameter or global)
    DIType *dbgType = nullptr;  // debug type (null = from the LightIR type)
    std::string dbgName;        // source name (empty = IR name)
    bool dbgArtificial = false; // not visible in the debugger
    SrcLoc loc;
    unsigned textLine = 0, textCol = 0; // its place in the .lir (for error messages)
    Variable(Type *t, Function *f, std::string n) : Value(ValueKind::Variable, t), parent(f) { name = std::move(n); }
};

// ---------------------------------------------------------------- Instructions

enum class Opcode : uint8_t {
    // integer
    Add, Sub, Mul, SDiv, UDiv, SRem, URem, And, Or, Xor, Shl, LShr, AShr,
    // floating point
    FAdd, FSub, FMul, FDiv, FRem, FNeg,
    // decimal (expanded inline, no runtime call)
    DAdd, DSub, DMul, DDiv, DNeg,
    // comparison (signed predicates of ICmp are used for dec)
    ICmp, FCmp,
    // conversion
    Trunc, ZExt, SExt, FPTrunc, FPExt, FPToSI, FPToUI, SIToFP, UIToFP,
    PtrToInt, IntToPtr, Bitcast, IntToDec, DecToInt,
    // memory (Load/Store can be atomic via `ordering`)
    Alloca, Load, Store, GEP,
    // atomic
    AtomicRMW, CmpXchg, Fence,
    // aggregate SSA
    ExtractValue, InsertValue,
    // calls
    Call, CallIndirect, Intrinsic, InlineAsm, Syscall,
    // shadow stack (GC roots)
    GcRootStore, GcRootLoad,
    // debug
    DbgDeclare,
    // copy a value into a $variable: $x = copy T v
    Copy,
    // other
    Select,
    // terminators (all must come last: isTerminator relies on this)
    Ret, Br, CondBr, Switch, Unreachable,
};

enum class Pred : uint8_t {
    None,
    EQ, NE, SLT, SLE, SGT, SGE, ULT, ULE, UGT, UGE,     // ICmp
    OEQ, ONE, OLT, OLE, OGT, OGE, UNO, ORD,             // FCmp
};

// C++11 memory model
enum class Ordering : uint8_t { NotAtomic, Relaxed, Acquire, Release, AcqRel, SeqCst };

// Which memory a Load/Store touches, for alias analysis (the backend emits TBAA tags). Two classes
// never overlap: the header fields of an array (len, cap, data) and the elements of its data block.
// `Any` (the default) may alias everything. A wrong class is undefined behavior.
// IsolateRecord: the thread record, the isolate and its globals pointer (written before the code runs, never
// again); IsolateGlobal: the module-level variables in the isolate's block (B4). Four classes, all disjoint.
enum class MemoryClass : uint8_t { Any, ArrayHeader, ArrayElement, IsolateRecord, IsolateGlobal };

enum class RMWOp : uint8_t { Xchg, Add, Sub, And, Or, Xor, Max, Min, UMax, UMin };

enum class Intrin : uint8_t {
    // memory (void)
    Memcpy, Memmove, Memset,
    // float
    Sqrt, FAbs, Floor, Ceil, Round, FTrunc, Fma, FMin, FMax,
    // integer
    Abs, SMin, SMax, UMin, UMax, Ctpop, Ctlz, Cttz, Bswap,
    // overflow-checked: returns { T, i1 }
    SAddOv, UAddOv, SSubOv, USubOv, SMulOv, UMulOv,
    // decimal product / quotient (dec, dec): { dec, i1 }, the bit says that it does not fit.
    // The divisor of ddiv.ov must not be zero (like sdiv).
    DMulOv, DDivOv,
    // control / hints
    Trap, DebugTrap, Expect, Assume, Prefetch, ReadCycleCounter,
    // the current stack pointer (ptr); the runtime finds the running green thread by masking it (K-103)
    StackPointer,
};

enum class BranchHint : uint8_t { None, Likely, Unlikely };

const char *opcodeName(Opcode op);
const char *predName(Pred p);
const char *orderingName(Ordering o);
const char *rmwName(RMWOp o);
const char *intrinName(Intrin i);

class Instruction : public Value {
public:
    Opcode op;
    Pred pred = Pred::None;
    std::vector<Value *> ops;          // operands
    std::vector<BasicBlock *> blocks;  // Br/CondBr/Switch targets
    Type *auxType = nullptr;           // Alloca/Load/GEP source type, CallIndirect function type, DbgDeclare variable type
    Function *callee = nullptr;        // Call
    bool inBounds = true;              // GEP
    bool tail = false;                 // Call/CallIndirect: tail call ipucu
    bool isVolatile = false;           // Load/Store
    Ordering ordering = Ordering::NotAtomic; // Load/Store/AtomicRMW/CmpXchg/Fence
    MemoryClass memoryClass = MemoryClass::Any; // Load/Store: alias class (TBAA)
    RMWOp rmw = RMWOp::Add;            // AtomicRMW
    Intrin intrin = Intrin::Trap;      // Intrinsic
    BranchHint hint = BranchHint::None;// CondBr
    std::vector<unsigned> indices;     // ExtractValue/InsertValue
    unsigned slot = 0;                 // GcRootStore/GcRootLoad
    std::string asmText, asmConstraints; // InlineAsm
    bool asmSideEffect = true;
    Variable *dest = nullptr;          // if the result is written to a $variable (then it is not a %value)
    SrcLoc loc;                        // source location (DWARF)
    std::string note;                  // Load/Store/AtomicRMW/Call: kept as metadata `saqut.note`
    unsigned textLine = 0, textCol = 0;// its place in the .lir (for error messages)
    BasicBlock *parent = nullptr;

    Instruction(Opcode o, Type *t) : Value(ValueKind::Instruction, t), op(o) {}
    bool isTerminator() const { return op >= Opcode::Ret; }

    // Switch: ops[0] condition, ops[1..] case values; blocks[0] default, blocks[1..] case targets
    void addCase(Value *v, BasicBlock *bb) { ops.push_back(v); blocks.push_back(bb); }
};

class BasicBlock {
public:
    std::string name;
    Function *parent;
    std::vector<std::unique_ptr<Instruction>> insts;

    unsigned textLine = 0, textCol = 0; // the label's place in the .lir (for error messages)

    BasicBlock(std::string n, Function *f) : name(std::move(n)), parent(f) {}
    Instruction *terminator() const {
        return (!insts.empty() && insts.back()->isTerminator()) ? insts.back().get() : nullptr;
    }
    std::vector<BasicBlock *> successors() const;
};

// Function attributes (bit flags)
namespace FnAttr {
enum : uint32_t {
    NoInline     = 1u << 0,
    AlwaysInline = 1u << 1,
    Cold         = 1u << 2,
    Hot          = 1u << 3,
    NoReturn     = 1u << 4,
    ReadNone     = 1u << 5,  // never touches memory (a pure function)
    ReadOnly     = 1u << 6,  // only reads
    MinSize      = 1u << 7,
    InlineHint   = 1u << 8,  // the inliner may be more generous
    Returns      = 1u << 9,  // every call returns: no unwinding, no endless loop
};
}

// Parameter attributes: the frontend's ownership information (iso/frozen) goes to LLVM here
// as noalias/readonly; the key to vectorization.
struct ParamAttrs {
    bool noAlias = false;
    bool nonNull = false;
    bool readOnly = false;
    bool noCapture = false;
    uint64_t dereferenceable = 0;
    unsigned align = 0;
};

enum class CallConv : uint8_t { C, Fast };

class Function {
public:
    std::string name;
    Type *retType;
    std::vector<std::unique_ptr<Argument>> args;
    // debug (DWARF): visible name (empty = IR name; the IR name stays as the linkage name), owner type,
    // self parameter (artificial object pointer), return/parameter debug types (null = from the LightIR type)
    std::string dbgName;
    DIType *dbgOwner = nullptr;
    int dbgSelf = -1;
    DIType *dbgRet = nullptr;
    std::vector<DIType *> dbgParams;
    std::vector<std::unique_ptr<BasicBlock>> blocks; // blocks[0] = entry
    std::vector<std::unique_ptr<Variable>> vars;     // $variables (in declaration order)
    Linkage linkage = Linkage::Export;
    CallConv cc = CallConv::C;
    uint32_t attrs = 0;
    std::vector<ParamAttrs> paramAttrs;
    SrcLoc loc;          // debug: definition location
    unsigned textLine = 0;

    // Shadow stack: if gcSlots > 0 an automatic GC frame is added to the function.
    // gcCtxArg: index of the task context (ctx) parameter. The first field of ctx
    // (offset 0) is a `ptr` holding the top of the chain.
    unsigned gcSlots = 0;
    int gcCtxArg = -1;

    Module *parent;

    Function(Module *m, std::string n, Type *ret, const std::vector<Type *> &params);
    Argument *arg(unsigned i) { return args[i].get(); }
    BasicBlock *addBlock(std::string name);
    Variable *addVar(Type *t, std::string name, Value *init = nullptr);
    Variable *getVar(const std::string &name) const;
    bool isDeclaration() const { return blocks.empty(); }
    Type *funcType() const;
};

// Shadow stack frame layout (the runtime/GC reads this layout):
//   struct GcFrame { GcFrame *prev; i64 count; ptr roots[count]; }
//   struct TaskCtx { GcFrame *top; ... }
struct GcFrameLayout {
    void *prev;
    int64_t count;
    void *roots[];
};

class Module {
public:
    std::string name;
    TypeContext types;

    // Source file table (1-based: files[0] = #1). DWARF is produced if it is non-empty.
    std::vector<std::string> files;
    unsigned addFile(const std::string &path); // returns the existing index if present
    // `bench --profile` (K-146): frame pointers are kept, and decimal arithmetic is marked so a
    // sample in it can be told from the code around it. `lineTablesOnly`: no types, no variables.
    bool profile = false;
    bool lineTablesOnly = false;
    // `ir --why`: the line information must not change the code (no frame pointers, no unwind
    // tables, which a debugger or a profiler would need).
    bool linesForRemarks = false;

    explicit Module(std::string n) : name(std::move(n)) {}

    Function *addFunction(std::string name, Type *ret, const std::vector<Type *> &params,
                          Linkage l = Linkage::Export);
    Function *getFunction(const std::string &name) const;
    const std::vector<std::unique_ptr<Function>> &functions() const { return funcs_; }

    Global *addGlobal(std::string name, Type *valueType, bool isConstant = false);
    DIType *addDIType(DIType::Kind k);
    const std::vector<std::unique_ptr<DIType>> &diTypes() const { return ditypes_; }
    Global *addString(std::string name, const std::string &bytes, bool nulTerminate = false);
    const std::vector<std::unique_ptr<Global>> &globals() const { return globals_; }

    // constants
    ConstInt *constInt(Type *t, u128 v);
    ConstInt *constBool(bool b) { return constInt(types.i1(), b ? 1 : 0); }
    ConstFloat *constFloat(Type *t, double v);
    ConstDec *constDecRaw(i128 raw);
    ConstDec *constDec(const std::string &literal); // "123.45", "-0.5"
    ConstZero *constZero(Type *t);
    ConstZero *constNull() { return constZero(types.ptr()); }
    ConstFunc *funcAddr(Function *f);
    ConstBytes *constBytes(const std::string &bytes);
    ConstSizeOf *sizeOf(Type *t);
    ConstOffsetOf *offsetOf(Type *structTy, unsigned field);

private:
    std::vector<std::unique_ptr<Function>> funcs_;
    std::vector<std::unique_ptr<Global>> globals_;
    std::vector<std::unique_ptr<DIType>> ditypes_;
    std::vector<std::unique_ptr<Value>> consts_;
};

// ---------------------------------------------------------------- Helpers

// "12.5" -> 12500000000000000000 ; false if invalid
bool parseDecimal(const std::string &s, i128 &out);
std::string formatDecimal(i128 raw);
std::string formatI128(i128 v);

// Intrinsic result type (a {T, i1} struct for the overflow-checked ones)
Type *intrinResultType(TypeContext &t, Intrin i, const std::vector<Value *> &ops);

// Text output (.lir)
std::string print(const Module &m);

// Verification; returns the error messages (empty = valid).
// If the instruction came from a .lir, the message starts with "line:column: ...", otherwise "@function/block: ...".
std::vector<std::string> verify(const Module &m);

} // namespace saqut::lir

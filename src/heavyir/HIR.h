// HeavyIR: saqut's high-level IR. Text extension: .hir
//
//   Frontend (OOP, sugar) -> HeavyIR -> LightIR -> LLVM
//
// Philosophy: the language is as strict as Java/C++. No compromise on memory, speed or safety;
// nothing is implicit, every cost is visible in the IR.
//
// Core model (same as LightIR):
//  - CFG: named blocks, explicit terminators. No SSA, no phi.
//  - $variable: declared at the start of the function with its type and a MANDATORY initial value;
//    or `= uninit` (only reference types / structs with reference fields) + a late `init T $x, v`.
//  - %temporary: only in its own block; %param: immutable, in every block.
//  - Types are written explicitly on every instruction; the parser does no inference, the verifier
//  finds the errors.
//
// Ownership (RC) contract: retain/release are always explicit instructions:
//  - obj_new, array_new, string_new, string_concat and call return values come back OWNED (+1).
//  - Function parameters are BORROWED (the caller keeps ownership), except those marked `owned`: the
//    caller hands over a +1 and the callee moves or releases it on every path.
//  - field_get, array_get, array_get_unchecked, opt_unwrap give a BORROWED reference (no retain).
//  - The fields of obj_new/struct_new and the values of field_set, array_set, array_push, opt_some
//    are MOVED: the count does not change, ownership passes to the target. Releasing the old value
//    (before field_set/array_set) is the frontend's job.
//  - copy never retains; if a struct copy is needed, use `retain Struct %s`.
#pragma once

#include "heavyir/HIRTypes.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace saqut::hir {

// ---------------------------------------------------------------- Values

enum class ValueKind : uint8_t {
    ConstInt,
    ConstFloat,
    ConstBool,
    ConstNull,
    ConstZero,
    ConstDec,
    ConstStr, // constants
    Param,
    Var,
    Inst,
};

class Function;
class Block;
class Instruction;

class Value {
  public:
    const ValueKind vkind;
    Type *type;
    std::string name;
    Value(ValueKind k, Type *t) : vkind(k), type(t) {}
    virtual ~Value() = default;
    bool isConstant() const { return vkind <= ValueKind::ConstStr; }
};

class ConstInt : public Value {
  public:
    u128 value; // bit pattern
    ConstInt(Type *t, u128 v) : Value(ValueKind::ConstInt, t), value(v) {}
};
class ConstFloat : public Value {
  public:
    double value;
    ConstFloat(Type *t, double v) : Value(ValueKind::ConstFloat, t), value(v) {}
};
// a `dec` constant: the value times 10^18
class ConstDec : public Value {
  public:
    __int128 raw;
    ConstDec(Type *t, __int128 r) : Value(ValueKind::ConstDec, t), raw(r) {}
};
class ConstBool : public Value {
  public:
    bool value;
    ConstBool(Type *t, bool v) : Value(ValueKind::ConstBool, t), value(v) {}
};
// `null`: valid only with an opt<T> type (the verifier checks)
class ConstNull : public Value {
  public:
    explicit ConstNull(Type *t) : Value(ValueKind::ConstNull, t) {}
};
// `zeroinit`: valid only with zeroable() types
class ConstZero : public Value {
  public:
    explicit ConstZero(Type *t) : Value(ValueKind::ConstZero, t) {}
};
// "..." string literal: only as a $variable initializer; static and immortal
class ConstStr : public Value {
  public:
    std::string text;
    ConstStr(Type *t, std::string s) : Value(ValueKind::ConstStr, t), text(std::move(s)) {}
};

class Param : public Value {
  public:
    Function *parent;
    unsigned index;
    // `owned` (docs/heavyir-ownership.md "Owned parameters"): the caller hands over a +1; the callee
    // must move it or release it on every path. Text: `func ... @f(owned opt<T> %p)`.
    bool owned = false;
    Param(Type *t, Function *f, unsigned i) : Value(ValueKind::Param, t), parent(f), index(i) {}
};

class Var : public Value {
  public:
    Function *parent;
    // The initial value is mandatory; one of the two:
    //  - init: a constant, a %param or a string literal
    //  - initInst: an instruction returning an owned (+1) result (obj_new, array_new, struct_new,
    //  string_concat, call);
    //    runs at function entry, in declaration order. Owned by Function::initInsts.
    Value *init = nullptr;
    Instruction *initInst = nullptr;
    // debug: source name (if different from the IR name) and the artificial flag (frontend
    // temporary: invisible in the debugger)
    std::string dbgName;
    bool dbgArtificial = false;
    // `var T $x = uninit`: no initial value; the first assignment is `init`. Definite-assignment
    // analysis (the verifier) checks it.
    bool uninit = false;
    SrcLoc loc;
    unsigned textLine = 0, textCol = 0;
    Var(Type *t, Function *f, std::string n) : Value(ValueKind::Var, t), parent(f) {
        name = std::move(n);
    }
};

// ---------------------------------------------------------------- Instructions

enum class Op : uint8_t {
    // arithmetic (integer overflow: Add/Sub/Mul/Neg wrap in a release build and panic under
    // `--debug`, K-80; IEEE for float)
    Add,
    Sub,
    Mul,
    Div,
    Rem,
    Neg,
    AddWrap,
    SubWrap,
    MulWrap, // explicitly wrapping
    And,
    Or,
    Xor,
    Not,
    Shl,
    Shr, // Shl/Shr: shift amount >= bit width -> panic
    // comparison (result bool; signedness comes from the type)
    Eq,
    Ne,
    Lt,
    Le,
    Gt,
    Ge,
    // conversion (checked in every narrowing/sign-changing case)
    Conv,
    ConvWrap, // integer -> integer, unchecked: trunc / sext / zext, never panics
    // value
    Copy,
    Select,
    // struct / obj
    StructNew,
    ObjNew,
    FieldGet,
    FieldSet,
    // module-level variable
    GlobalLoad,
    GlobalStore,
    // string
    StringConst,
    StringLen,
    StringConcat,
    StringEq,
    StringGet,
    StringGetUnchecked,
    StringNew,          // string_new %n: an owned string of n zero bytes (L-3.10)
    StringSetUnchecked, // string_set_unchecked %s, %i, %b: fills a string made by string_new
    BytesCopy,          // bytes_copy %dst, %src, %from, %n: memcpy between strings / byte arrays
    BytesFind,          // bytes_find %src, %byte, %from: the first offset >= from holding byte, -1 (memchr)
    StringLetters,      // string_letters %s: the cached letter count, -1 while it is not known yet
    StringSetLetters,   // string_set_letters %s, %n: stores the letter count (std letterCount, once per string)
    StringNewUninit,    // string_new_uninit %n: like string_new, the n bytes are NOT zeroed (the tail is)
    // array
    ArrayNew,
    ArrayNewZero,
    ArrayNewUninit, // array_new_uninit T %n: len = cap = n, the elements are NOT zeroed
    ArrayLen,
    ArrayGet,
    ArraySet,
    ArrayPush,
    ArrayPushReserved, // array_push_reserved T %a, %v: array_push without the capacity check (array_reserve made room)
    ArrayFill,         // array_fill T %a, %i, %v: moves v into the slot i beyond the length (array_set_len counts it)
    ArraySetLen,       // array_set_len T %a, %n: the length becomes n once, after the slots were filled
    ArrayReserve, // array_reserve T %a, %n: room for n elements (no length change)
    ArrayPop, // array_pop T %a: releases the last element and shortens the array by one (panics when empty)
    ArrayGetUnchecked,
    ArraySetUnchecked,
    // opt
    OptNone,
    OptSome,
    OptIs,
    OptUnwrap,
    // RC
    Retain,
    Release,
    Init, // init T $x, v: the first assignment of an uninit $variable (v is moved, there is no old
          // value)
    // function
    FnRef,
    Call,
    CallIndirect,
    // stack references (non-escaping; docs/heavyir-lowering.md "Stack references")
    VarRef,
    RefLoad,
    RefStore,
    Bind,
    CallBound,
    // obj layout prefixes and function tables (docs/heavyir-lowering.md "Function tables")
    ObjView,
    AnyObjFrom,
    CallTable,
    // weak references (docs/heavyir-ownership.md "weak_new / weak_get")
    WeakNew,
    WeakGet,
    // the same pointer as an i64 and back (docs/heavyir-lowering.md "ref_bits / bits_ref"); no count changes
    RefBits,
    BitsRef,
    // a call of a registered runtime symbol (docs/heavyir-ownership.md "call_runtime"); `str` is the symbol
    CallRuntime,
    // preemption poll (K-103): only at the start of a function's entry block or right before the branch of a back edge
    Safepoint,
    // terminators (must stay last)
    Ret,
    Br,
    CondBr,
    Unreachable,
};

// Instruction count: terminators come last and Unreachable stays the last (new instructions are
// added before the terminators)
inline constexpr unsigned OP_COUNT = (unsigned)Op::Unreachable + 1;
const char *opName(Op op);

// The runtime symbols `call_runtime` may name, with their signatures written as HIR types, e.g. "i64 (i64)".
// Returns null for a name that is not registered.
const char *runtimeSignature(const std::string &symbol); // RuntimeDeclarations.cpp

class Instruction : public Value {
  public:
    Op op;
    std::vector<Value *> ops;
    std::vector<Block *> blocks; // Br/CondBr
    Type *aux = nullptr;         // the written type of the instruction (container/element/source)
    int field = -1;              // FieldGet/FieldSet field index
    std::vector<int>
        fieldOrder;  // StructNew/ObjNew: which field ops[i] is for (the order in the text)
    std::string str; // StringConst text
    Function *callee = nullptr;       // Call / FnRef
    GlobalVariable *global = nullptr; // GlobalLoad / GlobalStore
    FnTable *table = nullptr;         // AnyObjFrom / CallTable (CallTable: `field` is the slot)
    Var *dest = nullptr;              // if the result is written to a $variable
    SrcLoc loc;
    unsigned textLine = 0, textCol = 0;
    Block *parent = nullptr;

    Instruction(Op o, Type *t) : Value(ValueKind::Inst, t), op(o) {}
    bool isTerminator() const { return op >= Op::Ret; }
};

class Block {
  public:
    std::string name;
    Function *parent;
    std::vector<std::unique_ptr<Instruction>> insts;
    unsigned textLine = 0, textCol = 0;
    Block(std::string n, Function *f) : name(std::move(n)), parent(f) {}
    Instruction *terminator() const {
        return (!insts.empty() && insts.back()->isTerminator()) ? insts.back().get() : nullptr;
    }
};

class Module;

class Function {
  public:
    std::string name;
    Type *retType;
    std::vector<std::unique_ptr<Param>> params;
    std::vector<std::unique_ptr<Var>> vars;
    std::vector<std::unique_ptr<Instruction>> initInsts; // $variable initial instructions
    std::vector<std::unique_ptr<Block>> blocks;          // blocks[0] = entry
    bool isExtern = false;
    // `func alwaysinline`: the backend inlines every call (the frontend marks generated helpers
    // that must not stay calls, e.g. the `as` conversions). Meaningless on an extern function.
    bool alwaysInline = false;
    SrcLoc loc;
    unsigned textLine = 0;
    Module *parent;
    // debug: visible name ("Panel.rect"), owner type, kind (free text: "method", "static",
    // "free"...), index of the self parameter (-1 = none). The IR name (linkage name) stays
    // separate.
    std::string dbgName, dbgKind;
    // where the user wrote the function (`bench --profile`, K-146); 0: the compiler made it. Not
    // part of the text form.
    unsigned definitionLine = 0;
    TypeDef *dbgOwner = nullptr;
    int dbgSelf = -1;
    bool hasDebug() const {
        if (!dbgName.empty() || !dbgKind.empty() || dbgOwner || dbgSelf >= 0)
            return true;
        for (auto &v : vars)
            if (!v->dbgName.empty() || v->dbgArtificial)
                return true;
        return false;
    }

    Function(Module *m, std::string n, Type *ret, const std::vector<Type *> &ps);
    Var *addVar(Type *t, std::string n, Value *init);
    Var *getVar(const std::string &n) const;
    Block *addBlock(std::string n);
    Type *fnType();
};

// A module-level variable (`global T @name`): one static variable, zero at program start. The
// frontend initializes it; the backend knows no order (docs/heavyir-ownership.md global_load).
struct GlobalVariable {
    std::string name;
    Type *type;
    unsigned textLine = 0, textCol = 0;
};

class Module {
  public:
    std::string name;
    TypeContext types;
    std::vector<std::string> files; // 1-based: files[0] = #1
    // obj and array types of which a `share`d (frozen) value can exist: only their retain and
    // release look at the sign of the count (`shareable T` in the text form)
    std::vector<Type *> shareable;
    bool isShareable(const Type *t) const {
        for (const Type *s : shareable)
            if (s == t)
                return true;
        return false;
    }

    explicit Module(std::string n) : name(std::move(n)) {}
    unsigned addFile(const std::string &path);
    Function *addFunction(std::string n, Type *ret, const std::vector<Type *> &ps);
    Function *getFunction(const std::string &n) const;
    const std::vector<std::unique_ptr<Function>> &functions() const { return funcs_; }
    // nullptr if a global of that name already exists
    GlobalVariable *addGlobal(std::string n, Type *type);
    GlobalVariable *getGlobal(const std::string &n) const;
    const std::vector<std::unique_ptr<GlobalVariable>> &globals() const { return globals_; }

    ConstInt *constInt(Type *t, u128 v);
    ConstFloat *constFloat(Type *t, double v);
    ConstBool *constBool(bool v);
    ConstDec *constDec(__int128 raw);
    ConstNull *constNull(Type *optT);
    ConstZero *constZero(Type *t);
    ConstStr *constStr(const std::string &s);

  private:
    std::vector<std::unique_ptr<Function>> funcs_;
    std::vector<std::unique_ptr<GlobalVariable>> globals_;
    std::vector<std::unique_ptr<Value>> consts_;
};

// Remove all debug tags (critical test: behavior must not change)
void stripDebug(Module &m);

// .hir text
std::string print(const Module &m);
// Verification: "line:column: message" (if it came from text) or "@function/block: message"
std::vector<std::string> verify(const Module &m);

} // namespace saqut::hir

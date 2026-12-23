// HeavyIR, the part below the values: source locations, types, type definitions, function tables
// and the TypeContext that owns them (included by HIR.h).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace saqut::hir {

using u128 = unsigned __int128;

// ---------------------------------------------------------------- Source location

struct SrcLoc {
    unsigned file = 0, line = 0, col = 0; // file: 1-based index into Module::files
    bool valid() const { return file && line; }
};

// ---------------------------------------------------------------- Types

// StackRef and Bound are stack-bound (docs/heavyir-lowering.md "Stack references"): a stackref<T>
// is the address of a $variable, a bound(...) -> R is a function address plus the address of its
// environment. The verifier keeps them from outliving their frame (no return, heap, $variable).
// AnyObj (anyobj<T>): a reference to any obj that carries the function table T
// (docs/heavyir-lowering.md "Function tables"); its concrete type is read from the object's own
// descriptor.
enum class TypeKind : uint8_t {
    Void,
    Bool,
    Int,
    Float,
    Struct,
    Obj,
    String,
    Array,
    Opt,
    Fn,
    StackRef,
    Bound,
    AnyObj,
    Dec // `dec`: fixed-point decimal, an i128 scaled by 10^18 (DECISIONS.md K-138)
};
inline constexpr unsigned TYPE_KIND_COUNT = (unsigned)TypeKind::Dec + 1;
// Its name in the text (the docs/heavyir-debug.md table matches these names): void, bool, int,
// float, struct, obj, string, array, opt, fn, stackref, bound, anyobj, dec
const char *typeKindName(TypeKind k);

struct TypeDef;        // struct / obj definition
struct FnTable;        // a function table shape
struct GlobalVariable; // a module-level variable

class Type {
  public:
    TypeKind kind;
    unsigned bits = 0;        // Int/Float
    bool isSigned = false;    // Int
    TypeDef *def = nullptr;   // Struct/Obj
    FnTable *table = nullptr; // AnyObj
    Type *elem = nullptr;     // Array/Opt element type, Fn/Bound return type, StackRef target type
    std::vector<Type *> params; // Fn/Bound

    explicit Type(TypeKind k) : kind(k) {}
    bool isVoid() const { return kind == TypeKind::Void; }
    bool isBool() const { return kind == TypeKind::Bool; }
    bool isInt() const { return kind == TypeKind::Int; }
    bool isFloat() const { return kind == TypeKind::Float; }
    bool isDec() const { return kind == TypeKind::Dec; }
    bool isStruct() const { return kind == TypeKind::Struct; }
    bool isObj() const { return kind == TypeKind::Obj; }
    bool isString() const { return kind == TypeKind::String; }
    bool isArray() const { return kind == TypeKind::Array; }
    bool isOpt() const { return kind == TypeKind::Opt; }
    bool isFn() const { return kind == TypeKind::Fn; }
    bool isStackRef() const { return kind == TypeKind::StackRef; }
    bool isAnyObj() const { return kind == TypeKind::AnyObj; }
    bool isBound() const { return kind == TypeKind::Bound; }
    // A value that points into a stack frame: stackref, bound, or a struct holding one. It may live
    // only in %temporaries, parameters, arguments and struct values (verifier).
    bool isStackBound() const;
    // Lives on the heap, RC-counted, a reference that is never null
    bool isRef() const { return isObj() || isString() || isArray() || isAnyObj(); }
    bool isNumeric() const { return isInt() || isFloat() || isDec(); }
    // Types for which retain/release do something (ref, opt<ref>, struct containing a ref)
    bool hasRefs() const;
    // Types whose value can be "zero": they contain no non-null reference
    bool zeroable() const;
    std::string str() const;
};

// ---------------------------------------------------------------- Debug tags
// Entirely separate from semantics: the backend carries these into DWARF WITHOUT understanding
// them. When all tags are removed, the program's output and behavior stay exactly the same
// (verified in tests). In the text they are separate lines:  debug type|field|func|var ...

struct Field {
    std::string name;
    Type *type;
    std::string dbgName; // visible name (empty = IR name)
};

class Function;

// A function table shape: named slots, each a function type WITHOUT the receiver (the receiver is
// always the first parameter of the implementing function). No language concept: the frontend
// decides what a table means (docs/heavyir-lowering.md "Function tables").
struct FnTable {
    struct Slot {
        std::string name;
        Type *type; // fn(P...) -> R
    };
    std::string name;
    std::vector<Slot> slots;
    unsigned textLine = 0, textCol = 0;
    int slotIndex(const std::string &n) const {
        for (size_t i = 0; i < slots.size(); ++i)
            if (slots[i].name == n)
                return (int)i;
        return -1;
    }
};

struct TypeDef {
    std::string name;
    bool isObj; // true: obj (reference), false: struct (value)
    std::vector<Field> fields;
    // obj only: the layout prefix. Its fields are exactly the first fields of this type, so a
    // reference to this type may be viewed as the prefix type (obj_view).
    TypeDef *prefix = nullptr;
    // obj only: the object is reached from several threads and manages itself; retain and release
    // are the runtime's atomic rt_handle_retain / rt_handle_release, and obj_new cannot make one
    bool atomicRc = false;
    // obj only: the function tables this type carries, in order; a prefix's tables come first,
    // in the same order. functions[k] implements slot k; its first parameter is the receiver.
    struct TableImpl {
        FnTable *table;
        std::vector<Function *> functions;
    };
    std::vector<TableImpl> tables;
    int tableIndex(const FnTable *t) const {
        for (size_t i = 0; i < tables.size(); ++i)
            if (tables[i].table == t)
                return (int)i;
        return -1;
    }
    // this type or one of its prefixes; stops on a looping chain (the verifier reports it)
    bool hasPrefix(const TypeDef *d) const {
        const TypeDef *fast = this;
        for (const TypeDef *x = this; x; x = x->prefix) {
            if (x == d)
                return true;
            fast = fast && fast->prefix ? fast->prefix->prefix : nullptr;
            if (fast && fast == x->prefix)
                return false;
        }
        return false;
    }
    Type *type = nullptr; // the type of this definition
    unsigned textLine = 0, textCol = 0;
    // debug: visible name and visible kind (free text: "class", "interface", ... the backend does
    // not understand it)
    std::string dbgName, dbgKind;
    bool hasDebug() const {
        if (!dbgName.empty() || !dbgKind.empty())
            return true;
        for (auto &f : fields)
            if (!f.dbgName.empty())
                return true;
        return false;
    }
    int fieldIndex(const std::string &n) const {
        for (size_t i = 0; i < fields.size(); ++i)
            if (fields[i].name == n)
                return (int)i;
        return -1;
    }
};

class TypeContext {
  public:
    TypeContext();
    Type *voidTy() { return void_; }
    Type *boolTy() { return bool_; }
    Type *intTy(unsigned bits, bool isSigned);
    Type *i64() { return intTy(64, true); }
    Type *i32() { return intTy(32, true); }
    Type *floatTy(unsigned bits) { return bits == 32 ? f32_ : f64_; }
    Type *stringTy() { return string_; }
    Type *decTy() { return dec_; }
    Type *arrayTy(Type *elem);
    Type *optTy(Type *inner);
    Type *fnTy(Type *ret, std::vector<Type *> params);
    Type *stackRefTy(Type *target);
    Type *boundTy(Type *ret, std::vector<Type *> params);
    Type *anyObjTy(FnTable *table);
    FnTable *addTable(std::string name);
    FnTable *getTable(const std::string &name) const;
    const std::vector<std::unique_ptr<FnTable>> &tables() const { return tables_; }
    TypeDef *addDef(std::string name, bool isObj);
    // The field-less obj type `weak.<Name>` that stands for a weak box of obj `target` (weak_new /
    // weak_get).
    TypeDef *weakBoxDef(const TypeDef *target);
    TypeDef *getDef(const std::string &name) const;
    const std::vector<std::unique_ptr<TypeDef>> &defs() const { return defs_; }

  private:
    std::vector<std::unique_ptr<Type>> owned_;
    std::vector<std::unique_ptr<TypeDef>> defs_;
    std::vector<std::unique_ptr<FnTable>> tables_;
    Type *void_, *bool_, *f32_, *f64_, *string_, *dec_;
    Type *make(TypeKind k);
};

} // namespace saqut::hir

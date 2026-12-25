// Semantic types of the checker (DECISIONS.md L-2, L-7-L-9). A Ty is a small value that points to
// an interned type node: the same type always gives the same pointer, so `==` is identity. Scalars
// are constants (`Ty::Int`); composite types are built with arrayOf / optionalOf / structOf /
// functionOf. Error is the type of a broken expression: it silences follow-up diagnostics.
#pragma once

#include "runtime/foreign_types.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace saqut::frontend {
struct SyntaxNode;
}

namespace saqut::compiler {

enum class TyKind {
    Error,
    Void,
    Bool,
    Byte,
    Int,
    Uint,
    Long,
    Ulong,
    Double,
    Decimal,
    String,
    Null,     // the type of a bare `null` before it meets an opt context
    Array,    // element()
    Optional, // element() is the inner type
    Struct,   // structInfo()
    Function, // element() is the return type, parameters()
    Result,   // element() is the success type; the failure is the built-in struct Error
    Weak, // element() is a class type; a counted box that does not keep the target alive (ADR-5)
    Enum, // enumInfo(); an int32 at run time
    TypeParameter, // typeParameter(): `T` inside a generic declaration (DECISIONS.md L-7.7)
};

class Ty;
struct StructInfo;
struct EnumInfo;
struct ModuleScope;
struct FunctionInfo;
struct TypeParameterInfo;

struct TyData {
    TyKind kind = TyKind::Error;
    const TyData *element = nullptr;
    StructInfo *structInfo = nullptr;
    std::vector<const TyData *> parameters;
    EnumInfo *enumInfo = nullptr;
    TypeParameterInfo *typeParameter = nullptr;
    bool shared = false; // `shared<T>`: the same shape as `T`, read only (DECISIONS.md K-120/14)
};

class Ty {
  public:
    Ty();
    constexpr explicit Ty(const TyData *data) : data_(data) {}

    static const Ty Error, Void, Bool, Byte, Int, Uint, Long, Ulong, Double, Decimal, String, Null;
    static Ty arrayOf(Ty element);
    static Ty optionalOf(Ty inner);
    static Ty resultOf(Ty success);
    static Ty weakOf(Ty target);
    static Ty structOf(StructInfo *info);
    // a generic struct or class with its type arguments (`Pair<int, string>`); parameters()
    static Ty structOf(StructInfo *info, const std::vector<Ty> &arguments);
    static Ty typeParameterOf(TypeParameterInfo *info);
    static Ty enumOf(EnumInfo *info);
    static Ty functionOf(Ty returnType, const std::vector<Ty> &parameters);

    // `shared<T>` of a struct or array (or of the content of an opt); other types stay as they are
    static Ty sharedOf(Ty type);
    Ty unshared() const; // deep: what the value looks like at run time
    bool isShared() const { return data_->shared; }

    TyKind kind() const { return data_->kind; }
    bool is(TyKind kind) const { return data_->kind == kind; }
    Ty element() const { return Ty(data_->element); } // array element, opt inner, fn return
    StructInfo *structInfo() const { return data_->structInfo; }
    EnumInfo *enumInfo() const { return data_->enumInfo; }
    TypeParameterInfo *typeParameter() const { return data_->typeParameter; }
    std::vector<Ty> parameters() const;
    const TyData *data() const { return data_; }

    bool operator==(const Ty &other) const { return data_ == other.data_; }
    bool operator!=(const Ty &other) const { return data_ != other.data_; }

  private:
    const TyData *data_;
};

struct FieldInfo {
    std::string name;
    Ty type;
    const frontend::SyntaxNode *node = nullptr;
};

struct ClassInfo; // ProgramInfo.h

// `T` of a generic declaration and its constraint (DECISIONS.md L-7.10).
struct TypeParameterInfo {
    enum class Constraint { None, Equatable, Comparable, Hashable, Serializable };
    std::string name;
    Constraint constraint = Constraint::None;
    const frontend::SyntaxNode *node = nullptr;
};

// Type parameter -> type argument (monomorphization, DECISIONS.md K-41)
using TypeBindings = std::vector<std::pair<const TypeParameterInfo *, Ty>>;

// A user struct (a reference type, #315). Fields are filled after every struct name is known, so
// a field may name a struct declared later.
// The C layout of a `struct` of an `extern` block (docs/PLAN.md "Dilim 4"): what each field is
// in C and where it lies. `members` runs parallel to the fields.
struct CLayout {
    struct Member {
        rt::ForeignKind kind;
        uint32_t offset = 0;
    };
    std::vector<Member> members;
    uint32_t size = 0; // 0 until laid out
    uint32_t alignment = 0;
    bool text = false; // a `string` somewhere in it: it only comes from C
};

struct StructInfo {
    std::string name;
    std::vector<FieldInfo> fields;
    const frontend::SyntaxNode *node = nullptr;
    ModuleScope *module = nullptr; // null for the built-in Error
    // `handle Ad;` of an `extern` block: one hidden field that numbers the handle
    // (runtime/foreign_handles.h). `closer` is the saQut function written beside it, if any.
    bool externHandle = false;
    FunctionInfo *closer = nullptr;
    bool closedByFunction = false;   // a `closes` function of an `extern` block ends such a handle
    int32_t handleType = 0;          // index into TypedProgram::externHandles
    std::shared_ptr<CLayout> layout; // set for a `struct` of an `extern` block
    // A class or an interface (DECISIONS.md L-7.5-7.9) is a StructInfo with this set: it is a
    // reference type like a struct; `fields` then holds every field, the base class's first.
    ClassInfo *classInfo = nullptr;
    std::vector<TypeParameterInfo *> typeParameters; // a generic struct or class
    int fieldIndex(const std::string &fieldName) const;
};

// A user enum (DECISIONS.md L-7.8): members with int values; `Red, Green = 2, Blue` is 0, 2, 3.
struct EnumMember {
    std::string name;
    int64_t value = 0;
};
struct EnumInfo {
    std::string name;
    std::vector<EnumMember> members;
    const frontend::SyntaxNode *node = nullptr;
    int memberIndex(const std::string &memberName) const;
};

std::string tyName(Ty type);
bool isIntegerTy(Ty type);
bool isSignedIntegerTy(Ty type);
bool isNumericTy(Ty type);
unsigned bitsOf(Ty type); // integer/double width
// A class (not an interface, not a plain struct) can be the target of a weak reference.
bool isWeakTarget(Ty type);
// `channel<T>` (std/channel.sqt)
bool isChannelTy(Ty type);
// `channel<T>`, `mutex<T>`, `atomic<T>`: a handle both sides of a thread boundary share
bool isHandleTy(Ty type);
bool isMutexTy(Ty type);
// A struct or array (or opt of one): a mutable heap value that `send` moves; false for strings and
// channels.
bool isMovableTy(Ty type);
// Values that are references counted by RC: string, array, struct, opt of those.
bool isReferenceTy(Ty type);
// `type` with every bound type parameter replaced
Ty substitute(Ty type, const TypeBindings &bindings);
bool containsTypeParameter(Ty type);
// a generic struct type's own bindings: its type parameters -> the type's arguments
TypeBindings bindingsOf(Ty structType);

} // namespace saqut::compiler

template <> struct std::hash<saqut::compiler::Ty> {
    size_t operator()(const saqut::compiler::Ty &type) const {
        return std::hash<const void *>()(type.data());
    }
};

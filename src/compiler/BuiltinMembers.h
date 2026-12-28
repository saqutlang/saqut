// Built-in members of the language's own types (DECISIONS.md L-10.1-10.2): `a.length`,
// `a.push(v)`, `s.length`, `int.max`, `int.create(n)`. This table is the only place that knows
// them; the checker asks it for the type of a member and the emitter for what to generate. A new
// member is one row here plus its emitter case.
#pragma once

#include "compiler/Types.h"
#include "support/CompilerMutation.h"

#include <optional>
#include <string>
#include <vector>

namespace saqut::compiler {

enum class BuiltinMember {
    ForeignLoad,      // name.load() of an `extern optional` block
    ForeignClose,     // handle.close() of an `extern` handle that has a closer
    ArrayLength,      // a.length : int (read only)
    ArrayPush,        // a.push(v : T) : void
    ChannelLength,    // ch.length : int, values waiting to be received (read only)
    ChannelCapacity,  // ch.capacity : int, as given at creation (read only)
    StringLength,     // s.length : int, Unicode code points
    WeakGet,          // w.get() : opt<T>, the target while it lives
    StringByteLength, // s.byteLength : int, UTF-8 bytes
    TypeMaximum,      // int.max : int (integer types)
    TypeMinimum,      // int.min : int
    TypeCreate,       // T.create(n : int) / T.create(n : int, value : T) : T[]
    StructField,      // not built in: a user struct's field (TypedProgram::fieldIndices)
    ClassMethod,      // not built in: a class or interface method (TypedProgram::methodCalls)
    EnumValue,        // `Color.Red` (TypedProgram::enumValues)
    StaticValue,      // `Class.name`, a `static const`
    EnumFrom,         // `Color.from(n : int) : Result<Color>`
    ValueText,        // `toString()` of an enum or an opt (emit/TextEmitter.cpp)
    ErrorStack,       // `e.stack` of the built-in Error: the text of its path (K-169)
    StandardFunction, // not built in: a std/ function with a `self` parameter (memberFunctions)
};

struct MemberSignature {
    BuiltinMember member;
    bool isMethod = false;      // called with `(...)`
    Ty result;                  // type of the property / return type of the method
    std::vector<Ty> parameters; // methods; T.create has an optional second parameter
    size_t requiredParameters = 0;
    // What the editor shows. Every member of the built-in table has a name for each parameter and
    // one line about what it does; the checker's own signatures (user members) leave them empty.
    std::vector<std::string> names;
    const char *summary = "";
};

// `length : int` for each of the first `count` parameters, as a declaration writes them.
std::vector<std::string> writtenParameters(const MemberSignature &member, size_t count);
// `byte[] create(length : int)`: a method with its first `count` parameters.
std::string writtenMember(const MemberSignature &member, const std::string &name, size_t count);

// The members no name lookup in the table finds: `Color.from(n)`, `toString()` of an enum or an
// opt, and `close()` and `load()` of `extern` declarations.
MemberSignature enumFromMember(Ty type);
MemberSignature textMember();
MemberSignature foreignCloseMember();
MemberSignature foreignLoadMember();

// `opt<T>` or `Result<T>`: the value has to be taken out before the members of T are reached. The
// editor and the hints look through it; the language does not. mutation 1435: not through a Result
inline bool holdsValue(Ty type) {
    return type.is(TyKind::Optional) || (type.is(TyKind::Result) && compilerMutation() != 1435);
}

// A member of a value of type `base` (`a.length`, `a.push`). nullopt: no such member.
std::optional<MemberSignature> valueMember(Ty base, const std::string &name);
// A member of a type written by name (`int.max`, `int.create`). nullopt: no such member.
std::optional<MemberSignature> typeMember(Ty type, const std::string &name);
// "length, push" for the diagnostic hint.
std::string availableValueMembers(Ty base);
std::string availableTypeMembers(Ty type);
// The scalar type a keyword names (`int` -> Ty::Int), Ty::Error if the text is not one.
Ty typeKeyword(const std::string &text);

} // namespace saqut::compiler

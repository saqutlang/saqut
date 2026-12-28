// The result of the type-checking stage (issue #312). The checker fills a TypedProgram; the HIR
// emitter only reads it and assumes the program is well typed. Types: compiler/Types.h.
#pragma once

#include "compiler/BuiltinMembers.h"
#include "compiler/Types.h"
#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"
#include "runtime/foreign_types.h"

#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace saqut::compiler {
// `s.bytes()` as a for-each source (DECISIONS.md K-76): the string expression `s`, else nullptr.
// `bytes()` is valid nowhere else; the checker rejects any other use.
inline const frontend::SyntaxNode *bytesSubject(const frontend::SyntaxNode &source) {
    if (source.kind != frontend::NodeKind::Call || source.children.size() != 1)
        return nullptr;
    const frontend::SyntaxNode &callee = *source.children[0];
    if (callee.kind != frontend::NodeKind::Member || callee.text != "bytes")
        return nullptr;
    return callee.children[0];
}
} // namespace saqut::compiler

namespace saqut::compiler {

struct ModuleScope;

// A std-only memory mechanism: a hidden `__name` that lowers to one HeavyIR instruction (or a pair
// the verifier ties together) instead of a runtime call. It is typed by its kind, not by a
// signature (DECISIONS.md K-73, K-78; check/IntrinsicCalls.cpp).
enum class Intrinsic {
    None,
    ArrayPop,      // __array_pop(a : T[])           array_pop: drop the last element
    StringSlice,   // __string_slice(s, from, count) the bytes [from, from + count) as a new string
    StringByte,    // __string_byte(s, i)            the byte at index i, unchecked
    StringNew,     // __string_new(n)                a new string of n zero bytes (owned, unshared)
    StringSet,     // __string_set(s, i, b)          writes byte i of a string StringNew just made
    Panic,         // __panic(code)                  the runtime panic `code` (an integer literal)
    StringToBytes, // __string_to_bytes(s)         the UTF-8 bytes as a new byte[]
    BytesToString, // __bytes_to_string(b)         the bytes as a new string (not validated, L-3.11)
    StringLetters, // __string_letters(s)             the letter count kept in the header, -1 when
                   // not known
    StringSetLetters, // __string_set_letters(s, n)      keeps the letter count in the header
    ForeachIndex, // __foreach_index()          the index of the innermost array for-each (std only)
    ArrayFill,    // __array_fill(a, i, v)      moves v into slot i beyond the length (no old value
                  // released)
    ArraySetLen,  // __array_set_len(a, n)      counts the filled slots, once
    BytesFind, // __bytes_find(s, byte, from)     memchr: the offset of the first `byte` at or after
               // from, -1
    SystemError, // __systemError(message)  an Error with the `type` and `code` of the last
                 // foreign function that failed (K-169)
    Hash,        // __hash(x)          the seeded hash of a Hashable value, as ulong
    ElementText, // __element_text(x)  the text of any value as an array shows it (strings quoted)
    StringCopy,  // __string_copy(dst, dstFrom, src, srcFrom, n)  bytes_copy into a fresh
                 // __string_new result
    ArrayPushReserved, // __array_push_reserved(a, v)  push without the capacity check (after
                       // __array_reserve)
    ArrayReserve, // __array_reserve(a, n)           room for n elements (a runtime call, no new HIR
                  // instruction)
    // The operations of the handles (std/channel.sqt, std/sync.sqt): runtime calls, with the value
    // passed as a 64 bit slot
    ChannelSend,       // __channel_send(ch, value)
    ChannelReceive,    // __channel_receive(ch)        opt<T>
    ChannelClose,      // __channel_close(ch)
    MutexLock,         // __mutex_lock(m)
    MutexGet,          // __mutex_get(m)               opt<T>
    MutexUnlock,       // __mutex_unlock(m, value)
    AtomicGet,         // __atomic_get(a)
    AtomicSet,         // __atomic_set(a, value)
    AtomicCas,         // __atomic_cas(a, expected, desired)
    AtomicAdd,         // __atomic_add(a, amount)
    AtomicSub,         // __atomic_sub(a, amount)
    ArraySetUnchecked, // __array_set_unchecked(a, i, v)  a store without a bounds check; the
                       // elements hold no reference
    // std "serialize": `box` is a `T[]`; the compiler adds the text of T (emit/SerializeSchema.h)
    SerializeWrite, // __serialize_write(box, data)   appends the bytes of box[0] to data
    SerializeRead,  // __serialize_read(box, data)    puts the value into box; "" or the reason
};

// The C view of a function of an `extern` block (DECISIONS.md K-164): what each value is on the C
// side. `parameters` of the FunctionInfo hold the saQut types.
struct ForeignSignature {
    struct Parameter {
        rt::ForeignKind kind;
        bool out = false;       // `out name : type`: C gets the address and may write it
        bool closes = false;    // `closes name : Ad`: the call ends the handle
        int32_t handleType = 0; // of a handle
    };
    rt::ForeignKind result = rt::ForeignKind::Void;
    int32_t resultHandle = 0;
    bool borrowedResult = false; // `borrowed Ad f(...)`: the handle stays C's, nothing closes it
    std::string frees; // `frees f`: the C function of the library that takes the returned text back
    std::vector<Parameter> parameters;
};

struct FunctionInfo {
    std::string name;
    Ty returnType = Ty::Void;
    std::vector<Ty> parameters;
    std::vector<std::string> parameterNames;
    // Set by the checker: parameter i is assigned somewhere in the body. Only such a parameter gets
    // an owned local copy in the HIR; the others stay borrowed (DECISIONS.md K-39).
    std::vector<bool> assignedParameters;
    const frontend::SyntaxNode *node = nullptr; // null for builtins
    // A std body the program does not reach: it was not checked and nothing is emitted for it.
    bool skipped = false;
    bool builtin = false;
    // A hidden primitive (DECISIONS.md K-73, K-78): a C++ runtime function that only std/ files
    // may call by its `__name`. `externName` is the runtime symbol.
    bool primitive = false;
    // A std type member (K-89): the first parameter is named `type`; `int.parse(s)` calls it with a
    // dummy first argument.
    bool typeMember = false;
    Intrinsic intrinsic = Intrinsic::None; // set: not a runtime call, see Intrinsic
    std::string externName; // builtins and primitives: the runtime function that implements it
    bool foreign = false;   // std: declared without a body, `externName` is its C++ symbol
    // set for a function of an `extern` block; `externName` is its C symbol
    std::shared_ptr<const ForeignSignature> external;
    size_t overloadIndex = 0;      // 0 for the first function of a name; the HIR symbol gets ".N"
    ModuleScope *module = nullptr; // the file it is declared in
    bool exported = false;
    bool variadic = false; // the last parameter is `...name : T[]` (DECISIONS.md L-4.7)
    // Lambdas (DECISIONS.md L-5): `node` is the Lambda node (same children as a Function).
    // A parameter that some lambda captures gets a local copy like an assigned one, so the lambda
    // can reach it through a stack reference (DECISIONS.md L-5.8).
    bool isLambda = false;
    bool isDefer = false;    // ... the body of a `defer`: a lambda that runs at the end of a block
    bool isCallback = false; // the lambda of `onMessage`: its parameter is owned (K-125/4)
    Ty thisType = Ty::Error; // a callback that uses `this`: the class (K-125/5)
    std::vector<bool> capturedParameters;
    struct Capture {
        std::string name;
        Ty type; // a function type: the bound value is copied; otherwise the variable is referenced
    };
    std::vector<Capture> captures; // outer names the body uses, in first-use order
    // Methods and constructors (DECISIONS.md L-7.5): the class; `parameters` exclude the
    // receiver (`this`), which the HIR function takes first.
    StructInfo *methodOf = nullptr;
    bool isConstructor = false;
    // A `static` function of a class (DECISIONS.md K-188): an ordinary function without a
    // receiver, named `Class.name`; `access` as for any member.
    StructInfo *staticOf = nullptr;
    std::string access;
    std::vector<TypeParameterInfo *> typeParameters; // a generic function (DECISIONS.md L-7.7)
};

// A method of a class or an interface (an interface method has no body).
struct MethodInfo {
    std::string name;
    FunctionInfo *function = nullptr;
    std::string access;     // "private" | "protected" | "public"
    bool isVirtual = false; // `virtual` or `override`: called through the function table
    bool isOverride = false;
    StructInfo *owner = nullptr; // the declaring class or interface
    const frontend::SyntaxNode *node = nullptr;
    StructInfo *slotOwner = nullptr; // virtual: the class that introduced the slot (its table)
    int slot = -1;                   // virtual / interface method: the slot index
};

struct ModuleValueInfo;

// Class details (DECISIONS.md L-7.5-7.9). The StructInfo's `fields` hold every field in layout
// order (the base class's first); the vectors below run parallel to it.
struct ClassInfo {
    bool isInterface = false;
    StructInfo *base = nullptr;
    std::vector<StructInfo *> interfaces; // declared with `implements` on this class
    std::vector<std::string> fieldAccess;
    std::vector<StructInfo *> fieldOwner;                    // the declaring class
    std::vector<const frontend::SyntaxNode *> fieldDefaults; // `= value` or null
    std::vector<std::unique_ptr<MethodInfo>> methods;        // own methods, not inherited
    std::vector<MethodInfo *> newSlots;       // virtual methods introduced here (interface: all)
    FunctionInfo *constructor = nullptr;      // own constructor; null: the implicit one
    std::string constructorAccess = "public"; // unlike a member: nothing written means public
    int state = 0;                            // 0 new, 1 resolving, 2 done (base cycles)
    // `static` members, by their written name; they are not inherited
    std::map<std::string, std::vector<FunctionInfo *>> staticFunctions;
    std::map<std::string, ModuleValueInfo *> staticValues;
};

// A module-level `const` or `let` (DECISIONS.md L-11.1, 11.3). A `const` with a literal value is
// inlined where it is read; every other one is a global variable (K-72) that an initializer
// function fills before `main` runs.
struct ModuleValueInfo {
    std::string name;
    Ty type;
    const frontend::SyntaxNode *value = nullptr; // its initializer (typed by the checker)
    const frontend::SyntaxNode *node = nullptr;  // its Declarator
    ModuleScope *module = nullptr;
    bool exported = false;
    bool isConst = true;
    bool inlined = false;           // a literal const: no global, the emitter reads the literal
    size_t initIndex = 0;           // position in TypedProgram::globals (initialization order)
    StructInfo *staticOf = nullptr; // a `static const` of this class, named `Class.name`
    std::string access;             // of a `static const`
};

// What one body (a function, a global's initializer or a class's field defaults) reads and calls,
// for the use-before-initialization analysis (DECISIONS.md L-11.5). A lambda counts for the body
// it is written in.
struct UseNode {
    struct Read {
        const ModuleValueInfo *value = nullptr;
        const frontend::SyntaxNode *node = nullptr;
        bool isWrite = false;
    };
    struct Call {
        const void *target = nullptr; // a FunctionInfo or a StructInfo (field defaults)
        std::string name;
    };
    std::string name;
    std::vector<Read> reads;
    std::vector<Call> calls;
};

// One file = one module (DECISIONS.md K-45). Its names: own declarations and imported ones (an
// import adds the exporter's entity under the alias).
struct ModuleScope {
    // `as name` of the file's `extern optional` blocks: index into TypedProgram::externLibraries
    std::unordered_map<std::string, size_t> externNames;
    size_t index = 0; // 0 = the entry file
    const frontend::SourceFile *file = nullptr;
    const frontend::SyntaxNode *unit = nullptr;
    bool isStandard = false; // a file of the embedded standard library (std/*.sqt, K-78)
    std::string importedAt;  // of a std module: `file:line` of the first user `import` of it
    frontend::SyntaxTree *tree = nullptr; // set when it has bodies to parse on use
    // Import node -> the module it names (an import whose file could not be read is absent)
    std::unordered_map<const frontend::SyntaxNode *, ModuleScope *> importTargets;
    std::unordered_map<std::string, std::vector<FunctionInfo *>> functions;
    std::unordered_map<std::string, StructInfo *> structs;
    std::unordered_map<std::string, EnumInfo *> enums;
    std::unordered_map<std::string, ModuleValueInfo *> values;
    std::unordered_set<std::string> exportedTypes; // own structs/enums marked `export`
    std::unordered_set<std::string> ownNames; // everything declared in this file (not imported)
    // The context its global initializers are checked and emitted in (never called by name)
    std::unique_ptr<FunctionInfo> initializer;
    // HIR symbols of the other files get a prefix: two files may declare the same private name
    std::string symbolPrefix() const;
};

// How a struct or array argument of `send` / `spawn` leaves the sender (Ownership.cpp).
enum class Transfer {
    MoveLocal, // an owned local: checked to be unique, then the local is emptied
    Temporary, // a freshly made value (literal, `receive`): checked to be unique
    Share,     // `share x`: checked to be unique, the sender keeps its reference and may only read
};

// What the checker resolved that cannot be worked out from its other maps afterwards. Filled only
// for editor checking (CheckOptions::editor).
// What the checker saw at the placeholder an editor writes at the cursor (kProbeName).
struct Probe {
    enum class Kind {
        None,
        Member,
        TypeMember,
        StaticMember, // `Class.`
        Name,
        Type,
        Field,
        ExternBlock
    };
    Kind kind = Kind::None;
    Ty expected = Ty::Error; // Name: what the place takes, when it says
    Ty subject = Ty::Error;  // Member: the object's type; TypeMember: the type; Field: the struct
    // Name: the variables in scope (inner declarations hide outer ones)
    std::unordered_map<std::string, const frontend::SyntaxNode *> locals;
    const ModuleScope *module = nullptr;
    const StructInfo *currentClass = nullptr; // for private and protected members
};
inline constexpr std::string_view kProbeName = "__complete";

struct EditorRecord {
    // Name node of a local, parameter or capture -> the node that declares it
    std::unordered_map<const frontend::SyntaxNode *, const frontend::SyntaxNode *> localUses;
    // declaring node -> the type of the variable
    std::unordered_map<const frontend::SyntaxNode *, Ty> declaredTypes;
    Probe probe;
};

struct TypedProgram {
    // nodes the checker writes into a tree (`print(x)` becomes `print(x.toString())`)
    frontend::SyntaxArena synthesized;
    bool lazyStandard = false;           // CheckOptions::lazyStandard
    StructInfo *channelStruct = nullptr; // std/channel.sqt: the type behind `channel<T>`
    std::unordered_map<std::string, StructInfo *> syncStructs; // std/sync.sqt, by class name
    std::unordered_set<const StructInfo *> usedAtomics;        // only these classes are compiled
    // `mutex<T>(v)` and `lock` statements: the std methods the emitter calls
    struct MutexMethods {
        FunctionInfo *lock = nullptr, *get = nullptr, *unlock = nullptr;
    };
    std::unordered_map<const frontend::SyntaxNode *, MutexMethods> mutexMethods;
    std::unordered_set<const frontend::SyntaxNode *> locks;     // LockStatement nodes
    std::unordered_set<const frontend::SyntaxNode *> sendCalls; // `ch.send(x)` call nodes
    std::unordered_map<const frontend::SyntaxNode *, FunctionInfo *>
        spawns; // Call node of `spawn f(...)`
    std::unordered_map<const frontend::SyntaxNode *, Transfer> transfers; // argument nodes
    // `copy` nodes that are themselves such an argument: the copy is born as the other side's own.
    std::unordered_set<const frontend::SyntaxNode *> crossingCopies;
    // send / spawn call nodes: the names some path still reads afterwards (compiler/Liveness.cpp)
    std::unordered_map<const frontend::SyntaxNode *, std::unordered_set<std::string>> liveAfter;
    std::unordered_map<const frontend::SyntaxNode *, FunctionInfo *>
        channelLoops; // for-each: `receive`
    // for-each over a class (DECISIONS.md K-161): `iterator()` and what its walker offers. `key` is
    // null in the one-name form.
    struct ClassLoop {
        MethodInfo *iterator = nullptr, *next = nullptr, *key = nullptr, *value = nullptr;
        // a std walker's `stale()`: asked before `next()`, so the panic points at the loop
        MethodInfo *stale = nullptr;
    };
    std::unordered_map<const frontend::SyntaxNode *, ClassLoop> classLoops;
    // `ch.onMessage(lambda)` call nodes (K-121/7): the channel's `receive` and the lambda
    struct Callback {
        FunctionInfo *receive = nullptr;
        FunctionInfo *lambda = nullptr;
    };
    std::unordered_map<const frontend::SyntaxNode *, Callback> callbacks;
    // declarators and parameters a callback captures: each lives in a heap cell
    std::unordered_set<const frontend::SyntaxNode *> boxedDeclarations;
    std::vector<std::unique_ptr<FunctionInfo>> functions; // user functions in source order
    std::vector<std::unique_ptr<FunctionInfo>> builtins;  // print(string), print(int)
    // The non-generic functions of the std files by name: the conversions of `as` and the letter
    // count of `length` are written there and bound by the emitter (DECISIONS.md K-73).
    std::unordered_map<std::string, FunctionInfo *> standardFunctions;
    // the `extern` blocks of all files, in the order they are loaded
    struct ExternLibrary {
        std::vector<std::string> names; // tried in this order
        std::string location;           // "file:line" of the block
        std::vector<FunctionInfo *> functions;
        bool optional = false; // loaded by `load()`, not before `main`
        bool standard = false; // written in std/*.sqt
        // false: an `optional` block of std/*.sqt that no checked code reaches; nothing of it is
        // built into the program (CheckStandard.cpp)
        bool used = true;
        std::string note; // said after the names in the list of `saqut build`
    };
    std::vector<ExternLibrary> externLibraries;
    std::vector<StructInfo *> externHandles;
    // the `name.load()` calls (by their member node): index into externLibraries
    std::unordered_map<const frontend::SyntaxNode *, size_t> externLoads;
    std::vector<std::unique_ptr<FunctionInfo>> primitives; // hidden primitives, `__name` (K-78)
    std::vector<std::unique_ptr<ModuleScope>> modules;     // [0] is the entry file
    std::vector<std::unique_ptr<ModuleValueInfo>> values;
    // The globals in initialization order: modules by import dependency, then source order
    std::vector<ModuleValueInfo *> globals;
    // Body (FunctionInfo, StructInfo or ModuleValueInfo) -> its reads and calls
    std::unordered_map<const void *, UseNode> useGraph;
    std::vector<std::unique_ptr<StructInfo>> structs; // in source order
    std::vector<std::unique_ptr<EnumInfo>> enums;
    // Name nodes that read a module-level const: the constant
    // Name nodes that read or write a module-level value (a const or a global)
    std::unordered_map<const frontend::SyntaxNode *, const ModuleValueInfo *> valueReads;
    // Member nodes naming an enum member (`Color.Red`): its value
    std::unordered_map<const frontend::SyntaxNode *, int64_t> enumValues;
    std::unordered_map<const frontend::SyntaxNode *, Ty> types; // every checked expression node
    // Member nodes naming a `static` member (`Color.black`): a function is in `callTargets` of
    // the call, a const in `valueReads` of the member node
    std::unordered_set<const frontend::SyntaxNode *> staticMembers;
    // For-each nodes over a string: the declared loop variable type (`uint` or `string`, K-76)
    std::unordered_map<const frontend::SyntaxNode *, Ty> stringLoopElements;
    std::unordered_map<const frontend::SyntaxNode *, FunctionInfo *> callTargets;
    // Member nodes that name a built-in member (`a.length`, `int.create`)
    std::unordered_map<const frontend::SyntaxNode *, BuiltinMember> builtinMembers;
    // Member nodes of a call written as a std function with a `self` parameter (K-78): the function
    std::unordered_map<const frontend::SyntaxNode *, FunctionInfo *> memberFunctions;
    // Member nodes that read or write a struct field: the field's index
    std::unordered_map<const frontend::SyntaxNode *, int> fieldIndices;
    std::vector<std::unique_ptr<FunctionInfo>> lambdas;
    std::vector<std::unique_ptr<ClassInfo>> classes;
    std::vector<std::unique_ptr<TypeParameterInfo>> typeParameters;
    // Call nodes of generic functions: the type arguments, in the order of the type parameters
    // (they may name the caller's own type parameters; the emitter substitutes them)
    std::unordered_map<const frontend::SyntaxNode *, std::vector<Ty>> typeArguments;
    std::vector<std::unique_ptr<FunctionInfo>> methods; // methods and constructors of classes
    // Call nodes of `x.m(...)` on a class or interface: the method; `new C(...)` and `super(...)`
    // nodes: the class whose constructor runs
    std::unordered_map<const frontend::SyntaxNode *, MethodInfo *> methodCalls;
    std::unordered_map<const frontend::SyntaxNode *, StructInfo *> constructorCalls;
    std::unordered_map<const frontend::SyntaxNode *, FunctionInfo *> lambdaInfos; // Lambda nodes
    // Name reads of a variable that some lambda assigns: a call may change it under a borrowed
    // read, so the emitter treats such a read like a container read (RC rules 1, 2)
    std::unordered_set<const frontend::SyntaxNode *> sharedReads;
    // Name reads of an opt local that is known not to be null there (the checker's own list), and
    // those read as the value T: the emitter unwraps these, without a check (DECISIONS.md K-194)
    std::unordered_set<const frontend::SyntaxNode *> narrowableReads;
    std::unordered_set<const frontend::SyntaxNode *> narrowedReads;
    // `x += v` assignments whose opt target is narrowed: computed with the value
    std::unordered_set<const frontend::SyntaxNode *> narrowedCompounds;
    StructInfo *errorStruct = nullptr; // the built-in `Error` (DECISIONS.md K-169)
    EnumInfo *errorTypeEnum = nullptr; // the built-in `ErrorType`
    std::unordered_set<const frontend::SyntaxNode *> errorCalls; // `Error("...")` call nodes
    std::unordered_set<const frontend::SyntaxNode *> weakCalls;  // `weak(x)` call nodes
    FunctionInfo *main = nullptr;
    bool editor = false;                        // CheckOptions::editor
    bool wantsWarnings = false;                 // CheckOptions::warnings
    bool wholeFileSet = false;                  // CheckOptions::wholeFileSet
    std::vector<frontend::Diagnostic> warnings; // merged into the sink after the check
    EditorRecord record;
};

} // namespace saqut::compiler

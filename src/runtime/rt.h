// saqut runtime: the small, dependency-free C++ layer called by code lowered from HeavyIR.
//
// HEAP OBJECTS: all start with the same header  { i64 rc, const TypeDesc *desc }
//   obj    : { rc, desc, alanlar... }
//   string : { rc, desc, i64 len, u8 bytes[len], u8 zero[4] } (bytes live in the same block as the
//   header;
//                                                         the 4 zero bytes are not counted in len)
//   array  : { rc, desc, i64 len, i64 cap, ptr data }    (data is a separate block; on growth only
//                                                         data moves, the reference stays fixed)
// A debugger and a future heap explorer special-case no type: the desc in the header
// describes everything.
//
// rc == -1 (RT_IMMORTAL): static/immortal object (string_const). retain/release do not touch it.
// Any other rc < 0: the object is part of a frozen graph, counted by its group.
//
// Iterative drop: an object whose count reaches 0 is handed to rt_release_dead. The rc field is
// reused as the "next dead object" pointer (an intrusive list, no extra allocation). desc->drop
// only releases reference fields/elements (they are appended to the list too); the runtime
// frees the memory (including an array's data block). Stack depth is independent of chain length.
//
// RC is NOT atomic: a writable object is reachable from one thread only. Handles (channel, mutex,
// atomic) and frozen graphs are the exception: their counts are atomic.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace saqut::rt {

inline constexpr int64_t RT_IMMORTAL = -1;

// Layout of the counter word (docs/ADR.md ADR-5). Retain is a plain `+1`; release tests the count
// bits only.
//   bit 63      the sign bit: -1 (RT_IMMORTAL) is immortal; any other negative word belongs to a
//               frozen graph and holds the address of its group (runtime/frozen.h)
//   bit 62      RC_BUFFERED  the object is a cycle candidate ("purple"); the collector finds
//   candidates by
//                            walking the heap, there is no buffer (K-113)
//   bit 60-61   RC_COLOR     collector colour (black, gray, white, purple)
//   bit 59      RC_HAS_WEAK  a weak box points at this object
//   bit 58      RC_MOVED     the object crossed to another thread: its page's walk skips it
//   bit 57      RC_PROTECTED  part of the value of a `mutex` (ADR-9/7)
//   bit 0-56    RC_COUNT_MASK the reference count (57 bits: it cannot overflow, no check)
inline constexpr int64_t RC_COUNT_MASK = (int64_t(1) << 57) - 1;
inline constexpr int64_t RC_PROTECTED = int64_t(1) << 57;
inline constexpr int64_t RC_MOVED = int64_t(1) << 58;
inline constexpr int64_t RC_HAS_WEAK = int64_t(1) << 59;
inline constexpr int RC_COLOR_SHIFT = 60;
inline constexpr int64_t RC_COLOR_MASK = int64_t(3) << RC_COLOR_SHIFT;
inline constexpr int64_t RC_BUFFERED = int64_t(1) << 62;
enum RcColor : int64_t { COLOR_BLACK = 0, COLOR_GRAY = 1, COLOR_WHITE = 2, COLOR_PURPLE = 3 };

// The bytes after the last byte of every string: four zeros (the NUL plus three more, DECISIONS.md
// L-3.11) and four of the letter table (letters.h), born zero too.
inline constexpr int64_t kStringTailBytes = 8;

// ------------------------------------------------------------------ type descriptor
// Produced at compile time, lives in read-only memory; one per heap type.
// The format is VERSIONED: `version` is always the first field (offset 0). Adding or changing
// a field bumps the version. Independent of DWARF; the runtime needs it (drop, element size).
inline constexpr uint32_t TYPEDESC_VERSION =
    4; // 2: function tables (tableCount, tables); 3: `flags` (was reserved); 4: TYPEDESC_HANDLE

// TypeDesc::flags bits
inline constexpr uint32_t TYPEDESC_MAY_CYCLE =
    1; // an object of this type can be on a reference cycle (CycleAnalysis)
inline constexpr uint32_t TYPEDESC_HANDLE =
    2; // a channel, mutex or atomic: in the process heap, counted atomically, never walked into

enum DescKind : uint32_t {
    KIND_OBJ = 1,    // heap, reference counted
    KIND_ARRAY = 2,  // heap
    KIND_STRING = 3, // heap
    KIND_STRUCT = 4, // VALUE type: appears in no header; only describes layout inside field tables
};

// Field / element type code
enum TypeCode : uint32_t {
    CODE_VOID = 0,
    CODE_BOOL = 1,
    CODE_I8 = 2,
    CODE_I16 = 3,
    CODE_I32 = 4,
    CODE_I64 = 5,
    CODE_U8 = 6,
    CODE_U16 = 7,
    CODE_U32 = 8,
    CODE_U64 = 9,
    CODE_F32 = 10,
    CODE_F64 = 11,
    CODE_REF = 12,    // non-null heap reference; `type` = descriptor of the target
    CODE_OPT = 13,    // nullable heap reference; `type` = descriptor of the target
    CODE_STRUCT = 14, // embedded value struct; `type` = struct descriptor
    CODE_FN = 15,     // function pointer
    CODE_DEC = 16,    // `dec`: 16 bytes, no references
};

enum FieldFlags : uint32_t {
    FIELD_OWNED_REF = 1, // an owned reference: released in drop (REF/OPT)
    FIELD_NULLABLE = 2,  // may be null (OPT)
    FIELD_HAS_REFS = 4,  // the embedded struct contains references
};

struct TypeDesc;

// A function table an obj carries (docs/heavyir-lowering.md "Function tables"): `shape` is the
// address of the table shape's identity global (`fntable.<Name>`), `functions[k]` implements
// slot k and takes the object first.
struct TableDesc {
    const void *shape;
    void *const *functions;
};
static_assert(sizeof(TableDesc) == 16);

struct FieldDesc {
    const char *name;
    int64_t offset;       // bytes from the start of the object (header included)
    const TypeDesc *type; // descriptor for REF/OPT/STRUCT, null for the others
    uint32_t code;        // TypeCode
    uint32_t flags;       // FieldFlags
};

struct TypeDesc {
    uint32_t version; // = TYPEDESC_VERSION, ofset 0 (sabit)
    uint32_t kind;    // DescKind
    const char *name; // "Node", "array<Item>", "string"
    int64_t size;     // obj/struct: full size; array/string: header size
    void (*drop)(
        void *); // releases reference fields/elements; null when there is nothing to release
    const TypeDesc *elem; // array: element descriptor (if REF/OPT/STRUCT), otherwise null
    uint32_t elemCode;    // array: element TypeCode
    uint32_t fieldCount;  // obj/struct: number of fields
    const FieldDesc *fields;
    int64_t elemSize;        // array: element size
    uint32_t tableCount;     // obj: number of function tables (0 for the other kinds)
    uint32_t flags;          // TYPEDESC_* bits
    const TableDesc *tables; // the prefix's tables first, in the same order
};

// The LightIR lowering emits this layout as `rt.typedesc` / `rt.fielddesc` structs.
static_assert(offsetof(TypeDesc, version) == 0 && offsetof(TypeDesc, kind) == 4 &&
              offsetof(TypeDesc, name) == 8 && offsetof(TypeDesc, size) == 16 &&
              offsetof(TypeDesc, drop) == 24 && offsetof(TypeDesc, elem) == 32 &&
              offsetof(TypeDesc, elemCode) == 40 && offsetof(TypeDesc, fieldCount) == 44 &&
              offsetof(TypeDesc, fields) == 48 && offsetof(TypeDesc, elemSize) == 56 &&
              offsetof(TypeDesc, tableCount) == 64 && offsetof(TypeDesc, tables) == 72 &&
              sizeof(TypeDesc) == 80);
static_assert(offsetof(FieldDesc, name) == 0 && offsetof(FieldDesc, offset) == 8 &&
              offsetof(FieldDesc, type) == 16 && offsetof(FieldDesc, code) == 24 &&
              offsetof(FieldDesc, flags) == 28 && sizeof(FieldDesc) == 32);

// Common header of all heap objects
struct ObjHeader {
    int64_t rc;
    const TypeDesc *desc;
};

// Array header: `data` is a separate block (see the top of this file)
struct ArrayHeader {
    int64_t rc;
    const TypeDesc *desc;
    int64_t len, cap;
    void *data;
};
static_assert(sizeof(ArrayHeader) == 40);

enum PanicCode : int32_t {
    PANIC_BOUNDS = 1,            // array index out of bounds
    PANIC_OVERFLOW = 2,          // integer overflow
    PANIC_DIV_ZERO = 3,          // division by zero / INT_MIN / -1
    PANIC_UNWRAP = 4,            // opt_unwrap of an empty opt
    PANIC_CONV = 5,              // narrowing conversion did not fit
    PANIC_SHIFT = 6,             // shift amount >= bit width
    PANIC_CAPACITY = 7,          // negative array capacity
    PANIC_OOM = 8,               // out of memory
    PANIC_LENGTH_CHANGED = 9,    // an array's length changed during a for-each over it (frontend)
    PANIC_NUMBER_FORMAT = 10,    // `s as int`: the text is not a valid number (DECISIONS.md K-79)
    PANIC_NUMBER_RANGE = 11,     // `s as int`: the number does not fit the target type (K-79)
    PANIC_SHARED = 12,           // a moved struct or array is still referenced elsewhere (K-120/24)
    PANIC_CHANNEL_CAPACITY = 13, // `channel<T>(n)` with n < 0
    PANIC_STACK_OVERFLOW = 14,   // raised by the guard-region handler in a spawned thread
    PANIC_POISONED = 15,         // `lock` on a mutex whose owner died
    PANIC_DECIMAL_OVERFLOW = 16, // `dec` arithmetic does not fit, in every build mode (K-138)
    PANIC_LATIN1 = 17,           // `latin1.encode`: a letter above U+00FF
    PANIC_JSON_KIND = 18,        // `json`: set or push on a value of another kind
    PANIC_RANGE_ORDER = 19,      // `clamp`, `randomInt`: low > high; the text is set just before
    PANIC_TOML_KIND = 20,        // `toml`: set or push on a value of another kind
    PANIC_CLI_NAME = 21,         // `cli`: a result is asked about a name that was never declared
    PANIC_WALK_CHANGED = 22,     // `Map`/`Set`: a key was added or removed during a walk (K-161)
    PANIC_FOREIGN = 23,          // an `extern` call cannot pass or return a value; text set before
};

const char *panicMessage(int32_t code);
// The text of the PANIC_RANGE_ORDER that the running OS thread raises next.
void setRangePanic(std::string_view low, std::string_view high);
// The text of the PANIC_FOREIGN that the running OS thread raises next.
void setForeignPanic(std::string text);
// The NUL-terminated bytes of a saQut string.
const char *stringText(const void *string);
// All its bytes, zero bytes included.
std::string_view stringBytes(const void *string);
// An owned (+1) string of the running thread with a copy of these bytes.
void *makeString(std::string_view bytes);

// Program arguments (the frontend's `main(string[] args)` bridge reads them with rt_argc/rt_arg).
// The JIT driver sets them in the JIT, rt_aot_init(argc, argv) in AOT. args[0] is NOT the program
// name; it is the first argument.
void setProgramArgs(std::vector<std::string> args);
const std::vector<std::string> &programArgs();

// Program end: the cycle collector's last collection (docs/ADR.md ADR-1); call before
// liveAllocations().
void finishProgram(bool debugReport);
// A runtime object that does not come from rt_new (a handle): counted like the others.
void noteCreatedObject();
// The cycle collector frees `object` without rt_release_dead: debug checking validates it here, at
// its death.
void noteCollectedObject(const void *object);

// True once a spawned thread died of a panic: what its frames held is never released (no
// unwinding), so the leak counter and the object count say nothing any more.
bool anyThreadPanicked();
// Number of live (not yet freed) allocations: leak test
int64_t liveAllocations();

// Debug checking: every object's header (desc version and kind) is validated at birth and death.
// An invalid header ends the process with exit code 102 and the message "desc validation failed".
void setDebugChecks(bool on);
// Every unlock of a mutex walks its value and checks it. Only the sqt tests turn it on: it costs as
// much as the value is big, so a user's program must not pay it, not even under `--debug`.
bool lockChecksEnabled();
void setLockChecks(bool on);
// Tests (`// NO_LEAK`): the leak counter is checked although threads panicked.
bool strictLeaks();
void setStrictLeaks(bool on);
// Where the word of an `atomic<T>` sits, for the generated code (checked in atomic.cpp).
inline constexpr int64_t kAtomicValueOffset = 24;
// Read directly on hot paths (rt_cc_candidate), where a call would cost a stack frame.
extern bool gDebugChecks;
bool debugChecksEnabled();
struct DebugStats {
    int64_t created;   // heap objects created by rt_new / the runtime
    int64_t validated; // objects whose header was validated at death
};
DebugStats debugStats();

// Symbols exposed to the JIT: { name, address } (functions and rt_desc_string data)
const std::vector<std::pair<const char *, void *>> &symbols();
// Tests only: adds a symbol the JIT resolves (the sqt test driver registers its probe primitive).
void registerSymbol(const char *name, void *address);

} // namespace saqut::rt

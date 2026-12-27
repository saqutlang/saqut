// The C prototypes of the runtime functions, generated from RuntimeFunctions.def. Every file that
// defines one of them includes this header, inside namespace saqut::rt: a definition that differs
// from the list (even int32_t against uint32_t) does not compile. CMakeLists.txt makes a definition
// without a prototype an error too, so one written in another namespace cannot slip through.
#pragma once

#include "runtime/rt.h"

#include <cstddef>
#include <cstdint>

// The C type behind each type word of the list.
#define SAQUT_C_VOID void
#define SAQUT_C_BOOL bool
#define SAQUT_C_I32 int32_t
#define SAQUT_C_I64 int64_t
#define SAQUT_C_U64 uint64_t
#define SAQUT_C_F64 double
#define SAQUT_C_DEC __int128
#define SAQUT_C_DEC_REF __int128 *
#define SAQUT_C_STRING void *
#define SAQUT_C_CONST_STRING const void *
#define SAQUT_C_OBJECT void *
#define SAQUT_C_CONST_OBJECT const void *
#define SAQUT_C_REFERENCE_BITS void * // a reference that HeavyIR carries as an i64
#define SAQUT_C_DESC const TypeDesc *
#define SAQUT_C_TEXT const char *
#define SAQUT_C_TABLE void *const *
#define SAQUT_C_ENTRY RuntimeEntry
#define SAQUT_C_ENTRY_WITH_ARGUMENT RuntimeEntryWithArgument
#define SAQUT_C_ARGUMENT_VECTOR char **
#define SAQUT_C_BOUND RuntimeBound

// SAQUT_FOR_EACH(macro, a, b, c) is `macro(a), macro(b), macro(c)`; nothing for no arguments.
#define SAQUT_FOR_EACH_1(m, a) m(a)
#define SAQUT_FOR_EACH_2(m, a, b) m(a), m(b)
#define SAQUT_FOR_EACH_3(m, a, b, c) m(a), m(b), m(c)
#define SAQUT_FOR_EACH_4(m, a, b, c, d) m(a), m(b), m(c), m(d)
#define SAQUT_FOR_EACH_5(m, a, b, c, d, e) m(a), m(b), m(c), m(d), m(e)
#define SAQUT_PICK_6TH(a, b, c, d, e, picked, ...) picked
#define SAQUT_FOR_EACH(m, ...)                                                                     \
    __VA_OPT__(SAQUT_PICK_6TH(__VA_ARGS__, SAQUT_FOR_EACH_5, SAQUT_FOR_EACH_4, SAQUT_FOR_EACH_3,   \
                              SAQUT_FOR_EACH_2, SAQUT_FOR_EACH_1)(m, __VA_ARGS__))
#define SAQUT_C_TYPE(word) SAQUT_C_##word
#define SAQUT_C_PARAMETERS(...) SAQUT_FOR_EACH(SAQUT_C_TYPE, __VA_ARGS__)

#define SAQUT_C_NONE
#define SAQUT_C_NORETURN [[noreturn]]
#define SAQUT_C_COLD_NORETURN [[noreturn]]

#define SAQUT_PROTOTYPE(result, name, ...) SAQUT_C_##result name(SAQUT_C_PARAMETERS(__VA_ARGS__));

namespace saqut::rt {

using RuntimeEntry = void (*)();
using RuntimeEntryWithArgument = void (*)(int64_t);
struct RuntimeBound { // HeavyIR's `bound() -> void`, passed as its two pointers
    void (*function)(void *);
    void *environment;
};

extern "C" {
#define SAQUT_CALL_RUNTIME(result, name, ...) SAQUT_PROTOTYPE(result, name, __VA_ARGS__)
#define SAQUT_RUNTIME_FUNCTION(attributes, result, name, ...)                                      \
    SAQUT_C_##attributes SAQUT_PROTOTYPE(result, name, __VA_ARGS__)
#ifdef SAQUT_EXPERIMENT
#define SAQUT_EXPERIMENT_FUNCTION(result, name, ...) SAQUT_PROTOTYPE(result, name, __VA_ARGS__)
#endif
#define SAQUT_INTERNAL_FUNCTION(result, name, ...) SAQUT_PROTOTYPE(result, name, __VA_ARGS__)
#define SAQUT_RUNTIME_DATA(name) extern const TypeDesc name;
#include "runtime/RuntimeFunctions.def"
}

} // namespace saqut::rt

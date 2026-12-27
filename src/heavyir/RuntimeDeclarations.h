// The runtime functions as the compiler sees them (runtime/RuntimeFunctions.def): their signatures
// for HeavyIR (`call_runtime`, extern declarations) and their LightIR declarations.
#pragma once

#include "lightir/IR.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace saqut::hir {

// The type words of RuntimeFunctions.def; VOID ends a parameter list.
enum class RuntimeType : uint8_t {
    VOID,
    BOOL,
    I32,
    I64,
    U64,
    F64,
    STRING,
    CONST_STRING,
    OBJECT,
    CONST_OBJECT,
    REFERENCE_BITS,
    DESC,
    TEXT,
    TABLE,
    ENTRY,
    ENTRY_WITH_ARGUMENT,
    ARGUMENT_VECTOR,
    DEC,
    DEC_REF,
    BOUND, // a function with the address of its environment: two pointers
};

enum class RuntimeAttributes : uint8_t { NONE, NORETURN, COLD_NORETURN };

// One enumerator per function of the list: a misspelled name does not compile.
enum class RuntimeId : uint16_t {
#define SAQUT_CALL_RUNTIME(result, name, ...) name,
#define SAQUT_RUNTIME_FUNCTION(attributes, result, name, ...) name,
#define SAQUT_EXPERIMENT_FUNCTION(result, name, ...) name,
#define SAQUT_INTERNAL_FUNCTION(result, name, ...) name,
#define SAQUT_LOWERED_FUNCTION(result, name, ...) name,
#define SAQUT_LIBRARY_FUNCTION(cast, result, name, ...) name,
#include "runtime/RuntimeFunctions.def"
};

struct RuntimeFunction {
    const char *name;
    RuntimeType result;
    std::array<RuntimeType, 5> parameters;
    RuntimeAttributes attributes;
    bool callRuntime; // HeavyIR may name it in `call_runtime`

    size_t parameterCount() const {
        size_t count = 0;
        while (count < parameters.size() && parameters[count] != RuntimeType::VOID)
            ++count;
        return count;
    }
};

const RuntimeFunction &runtimeFunction(RuntimeId id);
// Null when the list has no such name.
const RuntimeFunction *findRuntimeFunction(std::string_view name);

// Adds the function to `module` as an external declaration, with its attributes.
lir::Function *declareRuntimeFunction(lir::Module &module, RuntimeId id);

} // namespace saqut::hir

// The table behind RuntimeDeclarations.h, and the three spellings of a signature it serves: the
// HeavyIR text of `call_runtime`, the LightIR declaration and the raw type words.
#include "heavyir/RuntimeDeclarations.h"

#include "heavyir/HIR.h"
#include "runtime/RuntimeFunctions.h"

#include <cassert>
#include <string>
#include <vector>

namespace saqut::hir {

namespace {

#define SAQUT_TYPE_WORD(word) RuntimeType::word
#define SAQUT_ENTRY(attributes, result, name, callRuntime, ...)                                    \
    {#name,                                                                                        \
     RuntimeType::result,                                                                          \
     {SAQUT_FOR_EACH(SAQUT_TYPE_WORD, __VA_ARGS__)},                                               \
     RuntimeAttributes::attributes,                                                                \
     callRuntime},

// Same order as RuntimeId.
constexpr RuntimeFunction kRuntimeFunctions[] = {
#define SAQUT_CALL_RUNTIME(result, name, ...) SAQUT_ENTRY(NONE, result, name, true, __VA_ARGS__)
#define SAQUT_RUNTIME_FUNCTION(attributes, result, name, ...)                                      \
    SAQUT_ENTRY(attributes, result, name, false, __VA_ARGS__)
#define SAQUT_EXPERIMENT_FUNCTION(result, name, ...)                                               \
    SAQUT_ENTRY(NONE, result, name, false, __VA_ARGS__)
#define SAQUT_INTERNAL_FUNCTION(result, name, ...)                                                 \
    SAQUT_ENTRY(NONE, result, name, false, __VA_ARGS__)
#define SAQUT_LOWERED_FUNCTION(result, name, ...) SAQUT_ENTRY(NONE, result, name, true, __VA_ARGS__)
#define SAQUT_LIBRARY_FUNCTION(cast, result, name, ...)                                            \
    SAQUT_ENTRY(NONE, result, name, false, __VA_ARGS__)
#include "runtime/RuntimeFunctions.def"
};

// How HeavyIR writes the type; null for the types it cannot name.
const char *heavyIrText(RuntimeType type) {
    switch (type) {
    case RuntimeType::VOID:
        return "void";
    case RuntimeType::BOOL:
        return "bool";
    case RuntimeType::I32:
        return "i32";
    case RuntimeType::I64:
    case RuntimeType::REFERENCE_BITS:
        return "i64";
    case RuntimeType::F64:
        return "f64";
    case RuntimeType::STRING:
    case RuntimeType::CONST_STRING:
        return "string";
    case RuntimeType::ENTRY:
        return "fn() -> void";
    case RuntimeType::ENTRY_WITH_ARGUMENT:
        return "fn(i64) -> void";
    case RuntimeType::DEC:
        return "dec";
    case RuntimeType::DEC_REF:
        return "stackref<dec>";
    case RuntimeType::BOUND:
        return "bound() -> void";
    default:
        return nullptr;
    }
}

lir::Type *lightIrType(lir::TypeContext &types, RuntimeType type) {
    switch (type) {
    case RuntimeType::VOID:
        return types.voidTy();
    case RuntimeType::BOOL:
        return types.i1();
    case RuntimeType::I32:
        return types.i32();
    case RuntimeType::I64:
    case RuntimeType::U64:
        return types.i64();
    case RuntimeType::F64:
        return types.f64();
    case RuntimeType::DEC:
        return types.dec();
    case RuntimeType::BOUND: // as `bound` itself is laid out: the C side takes a struct of two
        return types.structTy({types.ptr(), types.ptr()});
    default: // every other word is a pointer
        return types.ptr();
    }
}

std::string signatureText(const RuntimeFunction &function) {
    std::string text = heavyIrText(function.result);
    text += " (";
    for (size_t i = 0; i < function.parameterCount(); ++i) {
        assert(heavyIrText(function.parameters[i]) != nullptr);
        text += i ? ", " : "";
        text += heavyIrText(function.parameters[i]);
    }
    return text + ")";
}

} // namespace

const RuntimeFunction &runtimeFunction(RuntimeId id) {
    return kRuntimeFunctions[static_cast<size_t>(id)];
}

const RuntimeFunction *findRuntimeFunction(std::string_view name) {
    for (const RuntimeFunction &function : kRuntimeFunctions)
        if (name == function.name)
            return &function;
    return nullptr;
}

const char *runtimeSignature(const std::string &symbol) {
    static const std::vector<std::string> signatures = [] {
        std::vector<std::string> texts;
        for (const RuntimeFunction &function : kRuntimeFunctions)
            texts.push_back(function.callRuntime ? signatureText(function) : std::string());
        return texts;
    }();
    const RuntimeFunction *function = findRuntimeFunction(symbol);
    if (function == nullptr || !function->callRuntime)
        return nullptr;
    return signatures[function - kRuntimeFunctions].c_str();
}

lir::Function *declareRuntimeFunction(lir::Module &module, RuntimeId id) {
    const RuntimeFunction &function = runtimeFunction(id);
    std::vector<lir::Type *> parameters;
    for (size_t i = 0; i < function.parameterCount(); ++i)
        parameters.push_back(lightIrType(module.types, function.parameters[i]));
    auto *declared = module.addFunction(function.name, lightIrType(module.types, function.result),
                                        parameters, lir::Linkage::Extern);
    if (function.attributes == RuntimeAttributes::COLD_NORETURN)
        declared->attrs = lir::FnAttr::Cold | lir::FnAttr::NoReturn;
    return declared;
}

} // namespace saqut::hir

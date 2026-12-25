// StandardLibrary (DECISIONS.md K-73, K-78).
//  - A function whose first parameter is named `self` is a member of that parameter's type:
//    `s.trim()` calls `trim(s)`. Such a member is looked up before the built-in table.
//    In any other file the form is an error (methods outside a class are parked).
//  - A hidden primitive `__name` is a C++ runtime function; calling it outside std/ is an error.
#include "compiler/check/StandardLibrary.h"
#include "compiler/TestPrimitives.h"
#include "heavyir/RuntimeDeclarations.h"
#include "support/CompilerMutation.h"
#include <cstdlib>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// The saQut type of a type word of a runtime primitive's signature.
Ty primitiveType(hir::RuntimeType type) {
    switch (type) {
    case hir::RuntimeType::VOID:
        return Ty::Void;
    case hir::RuntimeType::BOOL:
        return Ty::Bool;
    case hir::RuntimeType::I64:
        return Ty::Long;
    case hir::RuntimeType::F64:
        return Ty::Double;
    case hir::RuntimeType::STRING:
        return Ty::String;
    default:
        std::abort(); // a new word needs its case here
    }
}

} // namespace

static bool sameNameDifferentArity(const std::vector<FunctionInfo *> &members) {
    for (const FunctionInfo *member : members)
        if (member->parameters.size() != members[0]->parameters.size())
            return true;
    return false;
}

// The hidden primitives: none of its own yet (K-73: the decimal text conversions are generated
// HIR). The tests of the mechanism register `__probe` (compiler/TestPrimitives.h).
FunctionInfo *StandardLibrary::findPrimitive(const std::string &name) {
    for (auto &primitive : program_.primitives)
        if (primitive->name == name)
            return primitive.get();
    if (FunctionInfo *intrinsic = declareIntrinsic(name))
        return intrinsic;
    if (FunctionInfo *runtime = declareRuntimePrimitive(name))
        return runtime;
    return declareTestPrimitive(name);
}

// The primitives that lower to HeavyIR instructions (emit/IntrinsicEmitter.cpp).
FunctionInfo *StandardLibrary::declareIntrinsic(const std::string &name) {
    static const struct {
        const char *name;
        Intrinsic kind;
    } kIntrinsics[] = {{"__array_pop", Intrinsic::ArrayPop},
                       {"__string_slice", Intrinsic::StringSlice},
                       {"__string_byte", Intrinsic::StringByte},
                       {"__string_new", Intrinsic::StringNew},
                       {"__string_set", Intrinsic::StringSet},
                       {"__panic", Intrinsic::Panic},
                       {"__string_to_bytes", Intrinsic::StringToBytes},
                       {"__bytes_to_string", Intrinsic::BytesToString},
                       {"__array_set_unchecked", Intrinsic::ArraySetUnchecked},
                       {"__array_reserve", Intrinsic::ArrayReserve},
                       {"__array_push_reserved", Intrinsic::ArrayPushReserved},
                       {"__string_copy", Intrinsic::StringCopy},
                       {"__element_text", Intrinsic::ElementText},
                       {"__hash", Intrinsic::Hash},
                       {"__systemError", Intrinsic::SystemError},
                       {"__bytes_find", Intrinsic::BytesFind},
                       {"__foreach_index", Intrinsic::ForeachIndex},
                       {"__array_fill", Intrinsic::ArrayFill},
                       {"__array_set_len", Intrinsic::ArraySetLen},
                       {"__string_letters", Intrinsic::StringLetters},
                       {"__string_set_letters", Intrinsic::StringSetLetters},
                       {"__channel_send", Intrinsic::ChannelSend},
                       {"__channel_receive", Intrinsic::ChannelReceive},
                       {"__channel_close", Intrinsic::ChannelClose},
                       {"__mutex_lock", Intrinsic::MutexLock},
                       {"__mutex_get", Intrinsic::MutexGet},
                       {"__mutex_unlock", Intrinsic::MutexUnlock},
                       {"__atomic_get", Intrinsic::AtomicGet},
                       {"__atomic_set", Intrinsic::AtomicSet},
                       {"__atomic_cas", Intrinsic::AtomicCas},
                       {"__atomic_add", Intrinsic::AtomicAdd},
                       {"__atomic_sub", Intrinsic::AtomicSub},
                       {"__serialize_write", Intrinsic::SerializeWrite},
                       {"__serialize_read", Intrinsic::SerializeRead}};
    for (const auto &entry : kIntrinsics) {
        if (name != entry.name)
            continue;
        auto info = std::make_unique<FunctionInfo>();
        info->name = name;
        info->primitive = true;
        info->intrinsic = entry.kind;
        program_.primitives.push_back(std::move(info));
        return program_.primitives.back().get();
    }
    return nullptr;
}

// Production primitives that call a runtime symbol (std only). T-B moves them to
// `call_runtime`.
FunctionInfo *StandardLibrary::declareRuntimePrimitive(const std::string &name) {
    struct RuntimePrimitive {
        const char *name;
        hir::RuntimeId symbol; // the signature comes with it (runtime/RuntimeFunctions.def)
    };
    const std::vector<RuntimePrimitive> runtimePrimitives = {
        {"__sqrt", hir::RuntimeId::sqrt}, // the C library's sqrt (a machine instruction)
        // what `decimal.parse` answers before it converts (std/string.sqt)
        {"__decimal_problem", hir::RuntimeId::rt_dec_text_problem},
        {"__double_problem", hir::RuntimeId::rt_double_text_problem},
        {"__cc_collect", hir::RuntimeId::rt_cc_collect},
        {"__cc_set_mode", hir::RuntimeId::rt_cc_set_mode},
        {"__cc_stat", hir::RuntimeId::rt_cc_stat},
        // green threads (std/thread.sqt, std/channel.sqt; src/runtime/scheduler.cpp, thread.cpp)
        {"__thread_park", hir::RuntimeId::rt_park},
        {"__thread_unpark", hir::RuntimeId::rt_unpark},
        {"__thread_self", hir::RuntimeId::rt_thread_self},
        {"__thread_alive", hir::RuntimeId::rt_thread_alive},
        {"__thread_yield", hir::RuntimeId::rt_yield},
        {"__thread_sleep", hir::RuntimeId::rt_sleep},
        {"__sched_cpu_count", hir::RuntimeId::rt_cpu_count},
        {"__sched_set_max_running", hir::RuntimeId::rt_set_max_running},
        {"__sched_max_running", hir::RuntimeId::rt_max_running},
        {"__sched_set_preemption", hir::RuntimeId::rt_set_preemption},
    };
    for (const RuntimePrimitive &entry : runtimePrimitives) {
        if (name != entry.name)
            continue;
        auto info = std::make_unique<FunctionInfo>();
        info->name = name;
        const hir::RuntimeFunction &symbol = hir::runtimeFunction(entry.symbol);
        info->externName = symbol.name;
        info->primitive = true;
        info->returnType = primitiveType(symbol.result);
        for (size_t i = 0; i < symbol.parameterCount(); ++i) {
            info->parameters.push_back(primitiveType(symbol.parameters[i]));
            info->parameterNames.push_back("value" + std::to_string(i));
            info->assignedParameters.push_back(false);
            info->capturedParameters.push_back(false);
        }
        program_.primitives.push_back(std::move(info));
        return program_.primitives.back().get();
    }
    return nullptr;
}

// Registered by the tests of the mechanism (compiler/TestPrimitives.h).
FunctionInfo *StandardLibrary::declareTestPrimitive(const std::string &name) {
    for (const TestPrimitive &registered : testPrimitives()) {
        if (registered.name != name)
            continue;
        auto info = std::make_unique<FunctionInfo>();
        info->name = registered.name;
        info->externName = registered.symbol;
        info->primitive = true;
        info->returnType = Ty::Long;
        info->parameters = {Ty::Long};
        info->parameterNames = {"value"};
        info->assignedParameters = {false};
        info->capturedParameters = {false};
        program_.primitives.push_back(std::move(info));
        return program_.primitives.back().get();
    }
    return nullptr;
}

// Called by declareFunction for a function whose first parameter is `self`. False: it was an error
// and the function must not be registered. A member is registered under its name only in
// members_ (not in the module's function table): it is neither imported nor called by name.
bool StandardLibrary::declareStandardMember(FunctionInfo &info, const SyntaxNode &node) {
    const SyntaxNode &parameter = *node.children[1]->children[0];
    if (!module_->isStandard && compilerMutation() != 125) { // mutation 125: any file may do it
        report(DiagnosticCode::NotSupportedYet, parameter,
               info.typeMember
                   ? "a first parameter named `type` defines a member of a type name, which "
                     "only the standard library (std/) may do"
                   : "a first parameter named `self` defines a member of its type, which only the "
                     "standard library (std/) may do",
               "methods outside a class are not supported yet");
        return false;
    }
    if (!info.exported) {
        report(DiagnosticCode::InvalidExport, node, "a member `" + info.name + "` must be exported",
               "write `export` before the function");
        return false;
    }
    if (info.variadic) {
        report(DiagnosticCode::NotSupportedYet, node, "a member cannot be variadic yet");
        return false;
    }
    std::vector<FunctionInfo *> &members = members_[info.name];
    for (const FunctionInfo *existing : members)
        if (existing->parameters == info.parameters ||
            (!existing->typeParameters.empty() && !info.typeParameters.empty() &&
             existing->parameters.size() == info.parameters.size() &&
             existing->parameters[0].kind() == info.parameters[0].kind())) {
            report(DiagnosticCode::DuplicateDeclaration, node,
                   "member `" + info.name + "` is already defined for " +
                       tyName(info.parameters[0]));
            return false;
        }
    info.overloadIndex = members.size();
    members.push_back(&info);
    return true;
}

// The std member `name` of a value of type `receiver`, null if there is none.
FunctionInfo *StandardLibrary::standardMemberFor(Ty receiver, const std::string &name,
                                                 bool typeName) {
    auto found = members_.find(name);
    if (found == members_.end())
        return nullptr;
    // members of one name may differ in their parameter count (`toString()`, `toString(n)`): the
    // count of the call picks one; a call that fits none gets the first one of the receiver, so
    // that the report is about the arguments
    bool byCount = body_.callArguments >= 0 && found->second.size() > 1 &&
                   sameNameDifferentArity(found->second);
    FunctionInfo *otherCount = nullptr;
    for (FunctionInfo *member : found->second) {
        if (member->typeMember != typeName &&
            compilerMutation() != 145) // mutation 145: a value calls a type member
            continue;
        if (!fitsReceiver(*member, receiver))
            continue;
        if (!byCount || static_cast<int>(member->parameters.size()) - 1 == body_.callArguments)
            return member;
        if (otherCount == nullptr)
            otherCount = member;
    }
    return otherCount;
}

bool StandardLibrary::fitsReceiver(FunctionInfo &member, Ty receiver) {
    if (member.typeParameters.empty())
        return member.parameters[0] == receiver;
    // a generic member (`T first<T>(self : T[])`) fits when its receiver shape binds to the type
    TypeBindings bindings;
    types_.unify(member.parameters[0], receiver, member, bindings);
    if (compilerMutation() == 130) // mutation 130: a generic member fits every receiver
        return true;
    return substitute(member.parameters[0], bindings) == receiver;
}

// The members a call of `name` with `count` arguments may mean: same name, receiver and count,
// different parameter types (`json.set(name, 1)`, `json.set(name, "a")`). Generic members are not
// overloaded by type.
std::vector<FunctionInfo *>
StandardLibrary::standardOverloadsFor(Ty receiver, const std::string &name, size_t count) {
    std::vector<FunctionInfo *> overloads;
    auto found = members_.find(name);
    if (found == members_.end())
        return overloads;
    for (FunctionInfo *member : found->second)
        if (!member->typeMember && member->typeParameters.empty() &&
            member->parameters.size() == count + 1 && member->parameters[0] == receiver)
            overloads.push_back(member);
    return overloads;
}

} // namespace saqut::compiler

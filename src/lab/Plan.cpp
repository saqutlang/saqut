// Numbers the functions of a program for `saqut lab` (lab/Plan.h).
#include "lab/Plan.h"

#include "heavyir/HIR.h"
#include "runtime/Foreign.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <string_view>

namespace saqut::lab {

namespace {

constexpr const char *kRuntimeNames[] = {
#define SAQUT_CALL_RUNTIME(result, name, ...) #name,
#define SAQUT_RUNTIME_FUNCTION(attributes, result, name, ...) #name,
#define SAQUT_INTERNAL_FUNCTION(result, name, ...) #name,
#include "runtime/RuntimeFunctions.def"
};

// Left out: reference counting, panics, the runtime's own start and end, and operations so small
// and frequent that two time stamps around each call would be most of what is measured. Their time
// is in the calling function. A trailing `*` matches any ending.
constexpr std::string_view kUnmeasured[] = {
    "rt_panic*",
    "rt_release_dead",
    "rt_free",
    "rt_finish_drain",
    "rt_cc_candidate",
    "rt_handle_retain",
    "rt_handle_release",
    "rt_frozen_retain",
    "rt_frozen_release",
    "rt_yield_preempted",
    "rt_bits_of_f64",
    "rt_f64_of_bits",
    "rt_string_letter*",
    "rt_string_loop_entry",
    "rt_table_functions",
    "rt_isolate_globals",
    "rt_atomic_load*",
    "rt_atomic_store*",
    "rt_atomic_cas*",
    "rt_atomic_add*",
    "rt_atomic_sub*",
    "rt_held_*",
    "rt_hash_*",
    "rt_aot_*",
    "rt_cpu_require",
    "rt_profile_start",
    "rt_lab_*",
    "rt_exp_*",
    // internal steps of a `channel`, a `mutex` or a `?`, and questions answered at once
    "rt_channel_received",
    "rt_channel_length",
    "rt_channel_capacity",
    "rt_handle_destroy",
    "rt_error_through",
    "rt_mutex_get",
    "rt_mutex_enter",
    "rt_mutex_leave",
    "rt_string_immortalize",
    "rt_cpu_count",
    "rt_set_max_running",
    "rt_max_running",
    "rt_set_preemption",
    "rt_thread_self",
    "rt_thread_alive",
    "rt_thread_count",
};

bool measured(std::string_view name) {
    // the steps that prepare an `extern` call are cheap; the call itself is what is measured
    if (name.starts_with("rt_foreign_"))
        return name.starts_with("rt_foreign_call");
    for (std::string_view pattern : kUnmeasured) {
        if (pattern.ends_with('*')) {
            if (name.starts_with(pattern.substr(0, pattern.size() - 1)))
                return false;
        } else if (name == pattern) {
            return false;
        }
    }
    return true;
}

constexpr std::pair<std::string_view, std::string_view> kKnownAs[] = {
    {"rt_spawn", "spawn"},
    {"rt_spawn_with", "spawn"},
    {"rt_callback_with", "onMessage"},
    {"rt_wait_threads", "wait for threads"},
    {"rt_join", "join"},
    {"rt_sleep", "sleep"},
    {"rt_yield", "yield"},
    {"rt_i64_to_string", "number to string"},
    {"rt_f64_to_string", "number to string"},
    {"rt_dec_to_string", "number to string"},
    {"rt_bool_to_string", "bool to string"},
    {"rt_string_eq", "string.compare"},
};

// "rt_string_concat" -> "string.concat"
std::string operationName(std::string_view symbol) {
    if (symbol.starts_with("rt_foreign_call"))
        return "extern call";
    for (auto [known, name] : kKnownAs)
        if (symbol == known)
            return std::string(name);
    if (symbol.starts_with("print") || symbol.starts_with("rt_print"))
        return symbol.ends_with("ln") ? "println" : "print";
    if (symbol.starts_with("rt_"))
        symbol.remove_prefix(3);
    std::string name(symbol);
    if (size_t at = name.find('_'); at != std::string::npos)
        name[at] = '.';
    return name;
}

std::vector<std::string> runtimeOperations() {
    std::set<std::string> names(std::begin(kRuntimeNames), std::end(kRuntimeNames));
    for (const auto &[name, address] : rt::foreignSymbols())
        names.insert(name);
    std::vector<std::string> operations;
    for (const std::string &name : names)
        if (measured(name))
            operations.push_back(name);
    return operations;
}

// The C functions the program calls: `rt_foreign_site` names each before its call.
std::vector<std::string> externCalls(const hir::Module &module) {
    std::set<std::string> names;
    for (const auto &function : module.functions())
        for (const auto &block : function->blocks)
            for (const auto &instruction : block->insts) {
                if (instruction->op != hir::Op::CallRuntime ||
                    instruction->str != "rt_foreign_site" || instruction->ops.size() < 4)
                    continue;
                hir::Value *name = instruction->ops[3];
                if (name->vkind == hir::ValueKind::ConstStr)
                    names.insert(static_cast<hir::ConstStr *>(name)->text);
                else if (name->vkind == hir::ValueKind::Inst)
                    names.insert(static_cast<hir::Instruction *>(name)->str);
            }
    return {names.begin(), names.end()};
}

std::string visibleName(const hir::Function &function) {
    if (function.name.find(".lambda.") != std::string::npos)
        return "lambda";
    if (function.name.find(".defer.") != std::string::npos)
        return "defer";
    return function.dbgName.empty() ? "(unnamed)" : function.dbgName;
}

} // namespace

Plan planOf(const hir::Module &module, const std::vector<std::string> &ownFiles) {
    Plan plan;
    std::map<std::string, unsigned> written; // name and place -> number
    for (const auto &function : module.functions()) {
        if (function->isExtern || function->definitionLine == 0)
            continue;
        unsigned file = function->loc.file; // 1-based
        std::string path = file != 0 && file <= module.files.size() ? module.files[file - 1] : "";
        bool own = std::find(ownFiles.begin(), ownFiles.end(), path) != ownFiles.end();
        Function entry{visibleName(*function),
                       own ? std::filesystem::path(path).filename().string()
                           : std::filesystem::path(path).stem().string(),
                       function->definitionLine, own};
        std::string key = entry.name + '\t' + path + '\t' + std::to_string(entry.line);
        auto [at, added] = written.emplace(key, plan.functions.size());
        if (added)
            plan.functions.push_back(entry);
        plan.symbols[function->name] = at->second;
    }
    plan.operations = runtimeOperations();
    for (const std::string &file : ownFiles)
        plan.ownFiles.push_back(std::filesystem::absolute(file).lexically_normal().string());
    plan.externs = externCalls(module);
    return plan;
}

std::string tableText(const Plan &plan) {
    std::string text;
    for (const Function &function : plan.functions)
        text += std::string(function.user ? "u" : "s") + '\t' + std::to_string(function.line) +
                '\t' + function.file + '\t' + function.name + '\n';
    for (const std::string &symbol : plan.operations)
        text += "r\t0\t-\t" + operationName(symbol) + '\n';
    for (const std::string &name : plan.externs)
        text += "x\t0\t-\textern " + name + '\n';
    return text;
}

} // namespace saqut::lab

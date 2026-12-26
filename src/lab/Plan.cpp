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

// "rt_string_concat" -> "string.concat"
std::string operationName(std::string_view symbol) {
    if (symbol.starts_with("rt_foreign_call"))
        return "extern.call";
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

std::string visibleName(const hir::Function &function) {
    if (function.name.find(".lambda.") != std::string::npos)
        return "lambda";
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
                       own ? std::filesystem::path(path).filename().string() : "std",
                       function->definitionLine, own};
        std::string key = entry.name + '\t' + path + '\t' + std::to_string(entry.line);
        auto [at, added] = written.emplace(key, plan.functions.size());
        if (added)
            plan.functions.push_back(entry);
        plan.symbols[function->name] = at->second;
    }
    plan.operations = runtimeOperations();
    return plan;
}

std::string tableText(const Plan &plan) {
    std::string text;
    for (const Function &function : plan.functions)
        text += std::string(function.user ? "u" : "s") + '\t' + std::to_string(function.line) +
                '\t' + function.file + '\t' + function.name + '\n';
    for (const std::string &symbol : plan.operations)
        text += "r\t0\t-\t" + operationName(symbol) + '\n';
    return text;
}

} // namespace saqut::lab

// See Findings.h. "Called" is what the name index of the editor finds (language/Index.h), plus the
// calls the language writes itself (for-each over a class, `print` of an object).
#include "lab/Findings.h"

#include "language/Index.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <unordered_set>
#include <vector>

namespace saqut::lab {

namespace {

using compiler::FunctionInfo;
using frontend::SyntaxNode;

constexpr size_t kLargest = 10;

struct Written {
    const FunctionInfo *function = nullptr;
    std::string name, place; // "Class.method", "file.sqt:12"
    size_t lines = 0;
    bool fromOutside = false; // exported: another program may call it
    bool byLanguage = false;  // `main`, or a method that something calls without naming it
};

std::string shortName(const frontend::SourceFile &file) {
    return std::filesystem::path(file.name()).filename().string();
}

size_t lineOf(const frontend::SourceFile &file, size_t offset) {
    return file.lineColumn(offset).line;
}

// A method that an interface asks for, or that replaces one of a base class: called through them.
std::unordered_set<const compiler::MethodInfo *>
implementing(const compiler::TypedProgram &program) {
    std::unordered_set<const compiler::MethodInfo *> found;
    for (const auto &type : program.structs) {
        for (const compiler::StructInfo *current = type.get();
             current != nullptr && current->classInfo != nullptr;
             current = current->classInfo->base)
            for (const compiler::StructInfo *interface : current->classInfo->interfaces)
                for (const auto &wanted : interface->classInfo->methods)
                    if (auto *own = language::findClassMethod(type.get(), wanted->name))
                        found.insert(own);
    }
    return found;
}

class Collector {
  public:
    explicit Collector(const compiler::CheckedProgram &checked)
        : checked_(checked), program_(checked.program()), implementing_(implementing(program_)) {}

    std::vector<Written> run() {
        for (const auto &function : program_.functions)
            add(*function, nullptr, nullptr);
        for (const auto &type : program_.structs) {
            if (type->classInfo == nullptr || type->classInfo->isInterface)
                continue;
            for (const auto &method : type->classInfo->methods)
                if (method->function != nullptr)
                    add(*method->function, type.get(), method.get());
        }
        return std::move(found_);
    }

  private:
    void add(const FunctionInfo &function, const compiler::StructInfo *type,
             const compiler::MethodInfo *method) {
        const SyntaxNode *node = function.node;
        if (node == nullptr || function.module == nullptr || function.module->isStandard ||
            function.external != nullptr || function.isLambda || function.isConstructor)
            return;
        const frontend::SourceFile *file = checked_.sources().fileById(node->span.file);
        if (file == nullptr)
            return;
        Written one;
        one.function = &function;
        // the specializations of a generic class are one method in the source
        std::string name = method != nullptr ? std::string(node->text) : function.name;
        if (type != nullptr)
            name = std::string(type->node != nullptr ? type->node->text : type->name) + "." + name;
        one.name = name;
        one.place = shortName(*file) + ":" + std::to_string(lineOf(*file, node->span.begin));
        one.lines = lineOf(*file, node->span.end) - lineOf(*file, node->span.begin) + 1;
        if (method != nullptr) {
            one.fromOutside =
                type->node != nullptr && type->node->exported && method->access == "public";
            one.byLanguage = method->isOverride || implementing_.count(method) != 0 ||
                             (method->name == "toString" && method->access == "public");
        } else {
            one.fromOutside = function.exported;
            one.byLanguage = &function == program_.main;
        }
        found_.push_back(std::move(one));
    }

    const compiler::CheckedProgram &checked_;
    const compiler::TypedProgram &program_;
    std::unordered_set<const compiler::MethodInfo *> implementing_;
    std::vector<Written> found_;
};

bool inside(const SyntaxNode &outer, uint32_t file, size_t offset) {
    return outer.span.file == file && offset >= outer.span.begin && offset < outer.span.end;
}

// The declarations something names from outside their own body.
std::unordered_set<const SyntaxNode *> called(const compiler::CheckedProgram &checked) {
    std::unordered_set<const SyntaxNode *> found;
    auto use = [&](const SyntaxNode *declaration, const SyntaxNode &at) {
        // mutation 1199: a function that only calls itself counts as called
        if (declaration != nullptr &&
            (!inside(*declaration, at.span.file, at.span.begin) || compilerMutation() == 1199))
            found.insert(declaration);
    };
    for (const language::Occurrence &one : language::buildIndex(checked))
        if (!one.isDeclaration && one.declaration != nullptr && one.node != nullptr)
            use(one.declaration, *one.node);
    const compiler::TypedProgram &program = checked.program();
    for (const auto &[node, method] : program.methodCalls)
        if (method->function != nullptr)
            use(method->function->node, *node);
    for (const auto &[node, loop] : program.classLoops)
        for (const compiler::MethodInfo *method :
             {loop.iterator, loop.next, loop.key, loop.value, loop.stale})
            if (method != nullptr && method->function != nullptr)
                use(method->function->node, *node);
    return found;
}

void list(std::string &out, const char *heading, const std::vector<const Written *> &entries) {
    if (entries.empty())
        return;
    out += std::string("\n") + heading + "\n";
    for (const Written *one : entries)
        out += "  " + one->name + "  " + one->place + "\n";
}

void largest(std::string &out, const char *heading,
             std::vector<std::pair<size_t, std::string>> entries) {
    std::stable_sort(entries.begin(), entries.end(),
                     [](const auto &a, const auto &b) { return a.first > b.first; });
    if (entries.empty())
        return;
    out += std::string("\n") + heading + "\n       lines  name\n";
    for (size_t i = 0; i < entries.size() && i < kLargest; ++i) {
        char text[32];
        std::snprintf(text, sizeof text, "%12zu  ", entries[i].first);
        out += text + entries[i].second + "\n";
    }
}

std::vector<std::pair<size_t, std::string>> files(const compiler::CheckedProgram &checked) {
    std::vector<std::pair<size_t, std::string>> found;
    for (const compiler::SourceModule &module : checked.sources().modules) {
        if (module.isStandard)
            continue;
        const frontend::SourceFile &file = *module.file;
        size_t lines = file.lineCount();
        // the line after the last line break holds nothing
        if (lines > 0 && file.lineStart(lines) == file.size())
            --lines;
        found.push_back({lines, shortName(file)});
    }
    return found;
}

} // namespace

std::string findingsText(const compiler::CheckedProgram &checked) {
    std::vector<Written> functions = Collector(checked).run();
    std::unordered_set<const SyntaxNode *> named = called(checked);
    std::vector<const Written *> unused, outside;
    std::vector<std::pair<size_t, std::string>> sizes;
    std::unordered_set<std::string> seen;
    for (const Written &one : functions) {
        if (!seen.insert(one.name + "\n" + one.place).second)
            continue;
        sizes.push_back({one.lines, one.name + "  " + one.place});
        // mutation 1198: what the language calls is listed as never called
        bool byLanguage = one.byLanguage && compilerMutation() != 1198;
        if (!byLanguage && named.count(one.function->node) == 0)
            (one.fromOutside ? outside : unused).push_back(&one);
    }
    std::string out;
    list(out, "never called anywhere in the code (found without running)", unused);
    list(out, "exported and not called here (other programs may use them)", outside);
    largest(out, "largest files", files(checked));
    largest(out, "largest functions", std::move(sizes));
    return out;
}

} // namespace saqut::lab

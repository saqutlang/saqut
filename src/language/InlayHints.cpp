// `textDocument/inlayHint`: parameter names before arguments, and the types that are not written
// (`let x = 1`, `catch e`). Parameter and lambda types are always written in the language.
#include "compiler/ProgramInfo.h"
#include "language/FeatureSupport.h"
#include "language/Features.h"
#include "language/Index.h"

namespace saqut::language {

namespace json = llvm::json;
using compiler::FunctionInfo;
using compiler::Ty;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

constexpr int kType = 1;
constexpr int kParameter = 2;

class Hints {
  public:
    Hints(const compiler::CheckedProgram &checked, const frontend::SourceFile &file, size_t begin,
          size_t end)
        : checked_(checked), program_(checked.program()), file_(file), lines_(file.text()),
          begin_(begin), end_(end) {}

    void visit(const SyntaxNode &node) {
        if (node.span.end < begin_ || node.span.begin > end_)
            return;
        switch (node.kind) {
        case NodeKind::Call:
            call(node);
            break;
        case NodeKind::New:
            construction(node);
            break;
        case NodeKind::Declarator:
            if (!node.children.empty() && node.children[0]->kind == NodeKind::Missing)
                type(node);
            break;
        case NodeKind::Catch:
            type(node);
            break;
        default:
            break;
        }
    }

    json::Array result;

  private:
    void type(const SyntaxNode &node) {
        auto declared = program_.record.declaredTypes.find(&node);
        frontend::SourceSpan name;
        if (declared == program_.record.declaredTypes.end() || declared->second == Ty::Error ||
            !writtenName(file_, node, name) || name.end < begin_ || name.end > end_)
            return;
        add(name.end, ": " + compiler::tyName(declared->second), kType, false);
    }

    void call(const SyntaxNode &node) {
        const FunctionInfo *found = nullptr;
        if (node.children.empty())
            return;
        if (auto target = program_.callTargets.find(&node); target != program_.callTargets.end())
            found = target->second;
        else if (auto method = program_.methodCalls.find(node.children[0]);
                 method != program_.methodCalls.end())
            found = method->second->function;
        if (!found) // methods are recorded on the callee
            return;
        const FunctionInfo &function = *found;
        if (function.builtin || function.primitive)
            return;
        // the receiver of a std member is not an argument
        const SyntaxNode &callee = *node.children[0];
        size_t skipped = 0;
        if (callee.kind == NodeKind::Member && !function.parameterNames.empty() &&
            (function.parameterNames[0] == "self" || function.parameterNames[0] == "type"))
            skipped = 1;
        bool standard = function.module && function.module->isStandard;
        if (standard && node.children.size() == 2) // `list.push(value)` needs no name
            return;
        arguments(node, function, skipped);
    }

    void construction(const SyntaxNode &node) {
        auto found = program_.constructorCalls.find(&node);
        if (found != program_.constructorCalls.end() && found->second->classInfo &&
            found->second->classInfo->constructor)
            arguments(node, *found->second->classInfo->constructor, 0);
    }

    // Methods and constructors keep their names in the syntax tree only.
    static std::vector<std::string> parameterNames(const FunctionInfo &function) {
        if (!function.parameterNames.empty() || !function.node)
            return function.parameterNames;
        std::vector<std::string> names;
        for (const SyntaxNode *child : function.node->children)
            if (child->kind == NodeKind::ParameterList)
                for (const SyntaxNode *parameter : child->children)
                    names.emplace_back(parameter->text);
        return names;
    }

    void arguments(const SyntaxNode &node, const FunctionInfo &function, size_t skipped) {
        std::vector<std::string> names = parameterNames(function);
        for (size_t i = 1; i < node.children.size(); ++i) {
            size_t parameter = i - 1 + skipped;
            if (parameter >= names.size())
                return;
            const SyntaxNode &argument = *node.children[i];
            const std::string &name = names[parameter];
            bool variadic = function.variadic && parameter + 1 == names.size();
            bool obvious = (argument.kind == NodeKind::Name || argument.kind == NodeKind::Member) &&
                           argument.text == name;
            if (name.empty() || name.starts_with("_") || obvious ||
                argument.kind == NodeKind::Lambda || argument.kind == NodeKind::SpreadArgument ||
                argument.span.begin < begin_ || argument.span.begin > end_ ||
                argument.span.begin >= argument.span.end)
                continue;
            add(argument.span.begin, (variadic ? "..." : "") + name + ":", kParameter, true);
            if (variadic)
                return;
        }
    }

    void add(size_t offset, const std::string &label, int kind, bool paddingRight) {
        json::Object hint{{"position", positionJson(lines_.positionAt(offset))},
                          {"label", jsonText(label)},
                          {"kind", kind}};
        if (paddingRight)
            hint["paddingRight"] = true;
        result.push_back(std::move(hint));
    }

    const compiler::CheckedProgram &checked_;
    const compiler::TypedProgram &program_;
    const frontend::SourceFile &file_;
    LineIndex lines_;
    size_t begin_, end_;
};

} // namespace

json::Value inlayHints(FeatureContext &context, const json::Object &params) {
    FeatureTarget target = featureTarget(context.documents, uriOfRequest(params));
    const json::Object *range = params.getObject("range");
    if (!target.file || !range)
        return nullptr;
    LineIndex lines(target.file->text());
    std::optional<size_t> begin = offsetOfPosition(lines, range->getObject("start"));
    std::optional<size_t> end = offsetOfPosition(lines, range->getObject("end"));
    if (!begin || !end)
        return nullptr;
    const compiler::CheckedProgram &checked = target.analysis->checked();
    QueryTypes types(checked);
    Hints hints(checked, *target.file, *begin, *end);
    for (const SyntaxNode *node :
         frontend::collectNodes(*checked.sources().modules[target.file->id()].unit))
        hints.visit(*node);
    return std::move(hints.result);
}

} // namespace saqut::language

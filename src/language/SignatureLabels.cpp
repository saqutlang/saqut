// See SignatureLabels.h.
#include "language/SignatureLabels.h"

#include "frontend/DeclarationText.h"

namespace saqut::language {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// `type` with the bound parameters replaced; nothing when it names none, or one stays unbound.
std::string bound(compiler::Ty type, const compiler::TypeBindings &bindings) {
    if (bindings.empty() || !compiler::containsTypeParameter(type))
        return {};
    compiler::Ty result = compiler::substitute(type, bindings);
    return compiler::containsTypeParameter(result) ? std::string() : compiler::tyName(result);
}

} // namespace

CallSignature composedSignature(const std::string &head, const std::vector<std::string> &parameters,
                                const std::string &tail) {
    CallSignature result;
    result.label = head + "(";
    for (size_t i = 0; i < parameters.size(); ++i) {
        if (i != 0)
            result.label += ", ";
        size_t begin = result.label.size();
        result.label += parameters[i];
        result.parameters.emplace_back(begin, result.label.size());
    }
    result.label += ")" + tail;
    return result;
}

CallSignature declaredSignature(const compiler::CheckedProgram &checked,
                                const compiler::FunctionInfo &function, bool skipFirst,
                                const compiler::TypeBindings &bindings) {
    const SyntaxNode *node = function.node;
    const frontend::SourceFile *file =
        node == nullptr ? nullptr : checked.sources().fileById(node->span.file);
    if (file == nullptr)
        return composedSignature(function.name, {});
    const SyntaxNode *list = nullptr;
    for (const SyntaxNode *child : node->children)
        if (child->kind == NodeKind::ParameterList)
            list = child;
    std::vector<std::string> parameters;
    bool variadic = false;
    if (list != nullptr)
        for (size_t i = skipFirst ? 1 : 0; i < list->children.size(); ++i) {
            const SyntaxNode &parameter = *list->children[i];
            std::string written =
                frontend::oneLineSource(*file, parameter.span.begin, parameter.span.end);
            if (i < function.parameters.size() && !parameter.variadic)
                if (std::string type = bound(function.parameters[i], bindings); !type.empty())
                    written = std::string(parameter.text) + " : " + type;
            parameters.push_back(std::move(written));
            variadic = parameter.variadic;
        }
    std::string head;
    const SyntaxNode *result = node->children.empty() ? nullptr : node->children.front();
    if (result != nullptr && result != list && result->kind != NodeKind::Missing) {
        std::string type = bound(function.returnType, bindings);
        head = (type.empty() ? frontend::oneLineSource(*file, result->span.begin, result->span.end)
                             : type) +
               " ";
    }
    CallSignature signature = composedSignature(head + std::string(node->text), parameters);
    signature.variadic = variadic;
    signature.documentation = frontend::commentAbove(*file, *node);
    return signature;
}

} // namespace saqut::language

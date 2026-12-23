// See SignatureLabels.h.
#include "language/SignatureLabels.h"

#include "frontend/DeclarationText.h"

namespace saqut::language {

using frontend::NodeKind;
using frontend::SyntaxNode;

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
                                const compiler::FunctionInfo &function, bool skipFirst) {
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
            parameters.push_back(
                frontend::oneLineSource(*file, parameter.span.begin, parameter.span.end));
            variadic = parameter.variadic;
        }
    std::string head;
    const SyntaxNode *result = node->children.empty() ? nullptr : node->children.front();
    if (result != nullptr && result != list && result->kind != NodeKind::Missing)
        head = frontend::oneLineSource(*file, result->span.begin, result->span.end) + " ";
    CallSignature signature = composedSignature(head + std::string(node->text), parameters);
    signature.variadic = variadic;
    signature.documentation = frontend::commentAbove(*file, *node);
    return signature;
}

} // namespace saqut::language

// See ConversionHover.h.
#include "language/ConversionHover.h"

#include "compiler/ProgramInfo.h"
#include "language/Index.h"
#include "support/CompilerMutation.h"

namespace saqut::language {

using compiler::Ty;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// The innermost conversion whose `as ...` part holds `offset`.
const SyntaxNode *conversionAt(const SyntaxNode &node, size_t offset) {
    for (const SyntaxNode *child : node.children)
        if (child != nullptr)
            if (const SyntaxNode *found = conversionAt(*child, offset))
                return found;
    if (node.kind == NodeKind::Cast && offset >= node.children[0]->span.end &&
        offset < node.span.end)
        return &node;
    return nullptr;
}

} // namespace

std::optional<Hover> conversionHoverAt(const compiler::CheckedProgram &checked,
                                       const frontend::SourceFile &file, size_t offset) {
    const SyntaxNode *cast = conversionAt(*checked.sources().modules[file.id()].unit, offset);
    if (cast == nullptr || compilerMutation() == 768) // mutation 768: nothing is said
        return std::nullopt;
    QueryTypes names(checked);
    const auto &types = checked.program().types;
    auto source = types.find(cast->children[0]), target = types.find(cast);
    if (source == types.end() || target == types.end())
        return std::nullopt;
    Ty from = source->second.unshared(), to = target->second.unshared();
    frontend::SourceSpan span = cast->span;
    span.begin = file.text().find_first_not_of(" \t\r\n", cast->children[0]->span.end);
    if (from == Ty::arrayOf(Ty::Byte) && to == Ty::String)
        return Hover{span,
                     "byte[] as string",
                     "The bytes are taken as UTF-8 and are not checked: invalid bytes stay in the "
                     "string. `utf8.decode` checks them.",
                     {}};
    if (from == Ty::String && to == Ty::arrayOf(Ty::Byte))
        return Hover{span,
                     "string as byte[]",
                     "A copy of the UTF-8 bytes of the string. `as string` takes bytes back "
                     "without checking them; `utf8.decode` checks them.",
                     {}};
    return std::nullopt;
}

} // namespace saqut::language

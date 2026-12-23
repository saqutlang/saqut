// The text being typed rarely parses (`a.` and a line end, `foo(a.`, an open block), so a few
// repaired forms are tried until the checker reaches the placeholder.
#include "compiler/ProgramInfo.h"
#include "language/Completion.h"
#include "language/CompletionItems.h"
#include "language/CursorContext.h"
#include "language/RepairedText.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::language {

namespace {

bool isWordByte(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

// The cursor's word follows a `.`: only members belong there.
bool afterDot(std::string_view text, size_t offset) {
    while (offset > 0 && isWordByte(text[offset - 1]))
        --offset;
    while (offset > 0 && (text[offset - 1] == ' ' || text[offset - 1] == '\t' ||
                          text[offset - 1] == '\n' || text[offset - 1] == '\r'))
        --offset;
    return offset > 0 && text[offset - 1] == '.';
}

CompletionSlot slotOf(compiler::Probe::Kind kind) {
    if (kind == compiler::Probe::Kind::Name)
        return CompletionSlot::Value;
    if (kind == compiler::Probe::Kind::Type)
        return CompletionSlot::Type;
    return CompletionSlot::None;
}

} // namespace

std::vector<Completion> Analysis::completionsAt(const frontend::SourceFile &file, size_t offset,
                                                char typed, CompletionSlot *slot) const {
    CompletionSlot ignored;
    CompletionSlot &found = slot != nullptr ? *slot : ignored;
    found = CompletionSlot::None;
    offset = std::min(offset, file.size());
    if (auto paths = importPathCompletions(file, offset))
        return std::move(*paths);
    // elsewhere these open a string, a comment or a division
    if ((typed == '"' || typed == '/') &&
        compilerMutation() != 430) // mutation 430: they list names
        return {};
    if (checked_.sources().files.empty() || inCommentOrString(file, offset))
        return {};
    ImportPlace place = importPlace(file, offset);
    if (compilerMutation() == 427) // mutation 427: an import statement is like any other
        place = ImportPlace::None;
    if (place == ImportPlace::Nothing)
        return {};
    if (place == ImportPlace::From)
        return {{"from", "keyword", {}, SymbolKind::Keyword, {}, false}};
    std::vector<std::string> candidates = repairedTexts(file.text(), offset);
    for (const std::string &candidate : candidates) {
        compiler::CheckedProgram patched = checkWith(checked_, file.name(), candidate);
        std::vector<Completion> result = listCompletions(patched);
        CompletionSlot here = slotOf(patched.program().record.probe.kind);
        if (afterNew(file, offset) && here != CompletionSlot::None)
            here = CompletionSlot::NewType;
        if (here != CompletionSlot::None)
            found = here;
        if (afterNew(file, offset) &&
            compilerMutation() != 429) // mutation 429: any type after `new`
            std::erase_if(result, [&](const Completion &item) {
                const compiler::Probe &probe = patched.program().record.probe;
                if (item.kind == SymbolKind::Class && probe.module != nullptr)
                    return !canConstruct(*probe.module, item.name, probe.currentClass);
                return item.kind != SymbolKind::Class && item.name != "channel";
            });
        if (!result.empty())
            return result;
    }
    // no list of names is better than a wrong one
    if (place == ImportPlace::Names || afterDot(file.text(), offset)) {
        found = CompletionSlot::None;
        return {};
    }
    if (found == CompletionSlot::None) // no placeholder was reached
        found = afterNew(file, offset) ? CompletionSlot::NewType : CompletionSlot::Value;
    return topLevelCompletions(checked_, file.id());
}

} // namespace saqut::language

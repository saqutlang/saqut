// What the editor features share: finding the document and the offset of a request, parsing a text
// and walking its tree.
#pragma once

#include "frontend/SyntaxTree.h"
#include "language/EditorFeatures.h"
#include "language/ProtocolConversion.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace saqut::language {

// The checked program and file a URI names; both null when there is none.
struct FeatureTarget {
    const Analysis *analysis = nullptr;
    const frontend::SourceFile *file = nullptr;
};

std::string uriOfRequest(const llvm::json::Object &params);
FeatureTarget featureTarget(DocumentStore &documents, const std::string &uri);
// The byte offset of a protocol position; nothing when it is missing or malformed.
std::optional<size_t> offsetOfPosition(const LineIndex &lines, const llvm::json::Object *position);
UriOf uriFunction(const FeatureContext &context);

// A text parsed on its own: the tree answers even when the program does not check.
struct ParsedText {
    std::unique_ptr<frontend::SourceFile> file;
    frontend::SyntaxTree tree;
};
ParsedText parseText(const std::string &name, std::string_view text);
// The editor's text of an open document, else the file on disk; nothing when unreadable.
std::optional<std::string> textOfFile(DocumentStore &documents, const std::string &path);

// The nodes holding `offset`, the root first and the innermost last.
std::vector<const frontend::SyntaxNode *> nodesAt(const frontend::SyntaxNode &root, size_t offset);
// Where the node's name stands in `file`; false when it has none.
bool writtenName(const frontend::SourceFile &file, const frontend::SyntaxNode &node,
                 frontend::SourceSpan &span);

} // namespace saqut::language

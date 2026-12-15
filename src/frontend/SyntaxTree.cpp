// SyntaxArena, düğüm gezinme ve döküm (issue #311 adım 3, 7). Döküm özyinelemesizdir.
#include "frontend/SyntaxTree.h"

#include <utility>

namespace saqut::frontend {

std::string_view nodeKindName(NodeKind kind) {
    switch (kind) {
#define NODE(name)                                                                                 \
    case NodeKind::name:                                                                           \
        return #name;
#include "frontend/SyntaxNodeKinds.def"
#undef NODE
    }
    return "Unknown";
}

SyntaxNode *SyntaxArena::create(NodeKind kind, SourceSpan span, std::string_view text) {
    SyntaxNode &node = nodes_.emplace_back();
    node.kind = kind;
    node.span = span;
    node.text = text;
    return &node;
}

std::vector<const SyntaxNode *> collectNodes(const SyntaxNode &root) {
    std::vector<const SyntaxNode *> result;
    std::vector<const SyntaxNode *> stack{&root};
    while (!stack.empty()) {
        const SyntaxNode *node = stack.back();
        stack.pop_back();
        result.push_back(node);
        for (auto it = node->children.rbegin(); it != node->children.rend(); ++it)
            stack.push_back(*it);
    }
    return result;
}

namespace {

std::string escapeText(std::string_view text) {
    std::string escaped = "\"";
    for (char c : text) {
        if (c == '"' || c == '\\') {
            escaped += '\\';
            escaped += c;
        } else if (c == '\n') {
            escaped += "\\n";
        } else if (c == '\r') {
            escaped += "\\r";
        } else if (c == '\t') {
            escaped += "\\t";
        } else {
            escaped += c;
        }
    }
    return escaped + "\"";
}

std::string openText(const SyntaxNode &node, const SourceFile *positions) {
    std::string text = "(" + std::string(nodeKindName(node.kind));
    if (positions != nullptr) {
        LineColumn at = positions->lineColumn(node.span.begin);
        text += " " + std::to_string(at.line) + ":" + std::to_string(at.column);
    }
    if (!node.text.empty())
        text += " " + escapeText(node.text);
    if (!node.access.empty())
        text += " @" + std::string(node.access);
    if (node.exported)
        text += " export";
    if (node.hasValue)
        text += " =" + std::to_string(node.integerValue);
    return text;
}

// Özyinelemesiz döküm: yığındaki çerçeve = (düğüm, sonraki çocuk, derinlik).
std::string dumpImpl(const SyntaxNode &root, const SourceFile *positions, bool compact) {
    struct Frame {
        const SyntaxNode *node;
        size_t next;
        size_t depth;
    };
    std::string out;
    std::vector<Frame> stack;
    auto open = [&](const SyntaxNode *node, size_t depth) {
        if (compact) {
            if (depth > 0 || !out.empty())
                out += " ";
        } else {
            if (!out.empty())
                out += "\n";
            out += std::string(depth * 2, ' ');
        }
        out += openText(*node, positions);
        stack.push_back({node, 0, depth});
    };
    open(&root, 0);
    while (!stack.empty()) {
        Frame &frame = stack.back();
        if (frame.next < frame.node->children.size()) {
            const SyntaxNode *child = frame.node->children[frame.next++];
            open(child, frame.depth + 1);
        } else {
            out += ")";
            stack.pop_back();
        }
    }
    return out;
}

} // namespace

std::string dumpSyntaxTree(const SyntaxNode &root, const SourceFile *positions) {
    return dumpImpl(root, positions, false);
}

std::string dumpSyntaxTreeCompact(const SyntaxNode &root) { return dumpImpl(root, nullptr, true); }

} // namespace saqut::frontend

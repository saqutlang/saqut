// What the syntax tree says about each item: which braces are blocks, where statements start,
// whether `<` is a comparison. The walk is not recursive: operator chains make deep trees.
#include "format/Items.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::format {

using frontend::NodeKind;
using frontend::SyntaxNode;
using frontend::TokenKind;

namespace {

struct Visit {
    const SyntaxNode *node;
    const SyntaxNode *parent;
    const SyntaxNode *grandparent;
};

class RoleWalker {
  public:
    explicit RoleWalker(std::vector<Item> &items) : items_(items) {}

    void visit(const Visit &visit) {
        const SyntaxNode &node = *visit.node;
        switch (node.kind) {
        case NodeKind::Block:
            block(visit);
            break;
        case NodeKind::Binary:
            binary(node);
            break;
        case NodeKind::Unary:
            mark(firstFrom(node.span.begin), kPrefix);
            break;
        case NodeKind::ShareArgument: // `share` is a plain name to the lexer
            mark(firstFrom(node.span.begin), kPrefixWord);
            break;
        case NodeKind::LockStatement:
            mark(firstFrom(node.span.begin) + 1, kSpacedParen);
            break;
        case NodeKind::StructLiteral:
            mark(braceFrom(node.span.begin), kLiteralOpen);
            break;
        case NodeKind::Import:
            mark(braceFrom(node.span.begin), kImportOpen);
            break;
        case NodeKind::SwitchStatement:
        case NodeKind::SwitchExpression:
            switchBody(node);
            break;
        case NodeKind::Struct:
        case NodeKind::Class:
        case NodeKind::Interface:
        case NodeKind::MemberGroup:
        case NodeKind::ExternBlock:
            container(node, false);
            break;
        case NodeKind::Enum:
            container(node, true);
            break;
        case NodeKind::SourceUnit:
            startItems(node.children, -1, 0);
            break;
        default:
            break;
        }
    }

  private:
    int firstFrom(size_t offset) const {
        auto it =
            std::lower_bound(items_.begin(), items_.end(), offset, [](const Item &item, size_t at) {
                return item.token.span.begin < at;
            });
        int i = static_cast<int>(it - items_.begin());
        return skipComments(i);
    }

    int skipComments(int i) const {
        while (i < static_cast<int>(items_.size()) && items_[i].isComment())
            ++i;
        return i;
    }

    int lastBefore(size_t offset) const {
        int i = firstFrom(offset) - 1;
        while (i >= 0 && items_[i].isComment())
            --i;
        return i;
    }

    int braceFrom(size_t offset) const {
        int i = firstFrom(offset);
        while (i < static_cast<int>(items_.size()) && !items_[i].is(TokenKind::LeftBrace))
            ++i;
        return i;
    }

    void mark(int i, uint32_t role) {
        if (i >= 0 && i < static_cast<int>(items_.size()))
            items_[i].roles |= role;
    }

    // Every member starts its own line: the first one behind the `{`, the next ones behind the
    // previous member and its `,` or `;`.
    void startItems(const std::vector<const SyntaxNode *> &members, int open, uint32_t extra) {
        int next = open + 1;
        for (const SyntaxNode *member : members) {
            int i = skipComments(next);
            while (i < static_cast<int>(items_.size()) &&
                   (items_[i].is(TokenKind::Comma) || items_[i].is(TokenKind::Semicolon)))
                i = skipComments(i + 1);
            if (member->kind != NodeKind::EmptyStatement)
                mark(i, kItemStart | extra);
            next = std::max(lastBefore(member->span.end) + 1, i);
        }
    }

    // The `catch e` / `else` in front of the `{` stands first on its line.
    bool handlerStartsLine(int open) const {
        int i = open - 1;
        while (i > 0 && !items_[i].is(TokenKind::Catch) && !items_[i].is(TokenKind::Else))
            --i;
        return i >= 0 && items_[i].indent == items_[i].column;
    }

    void openBlock(int open, int anchor) {
        if (open >= static_cast<int>(items_.size()))
            return;
        items_[open].roles |= kBlockOpen;
        items_[open].anchor = anchor;
    }

    void container(const SyntaxNode &node, bool isEnum) {
        std::vector<const SyntaxNode *> members;
        for (const SyntaxNode *child : node.children)
            if (child->kind != NodeKind::TypeParameters && child->kind != NodeKind::ClassBase &&
                child->kind != NodeKind::ClassInterfaces && child->kind != NodeKind::String)
                members.push_back(child);
        int anchor = firstFrom(node.span.begin);
        int open = braceFrom(node.span.begin);
        openBlock(open, anchor);
        startItems(members, open, 0);
        if (isEnum)
            mark(open, kMayStayInline);
    }

    void switchBody(const SyntaxNode &node) {
        if (node.children.empty())
            return;
        int open = braceFrom(node.children[0]->span.end);
        openBlock(open, firstFrom(node.span.begin));
        std::vector<const SyntaxNode *> cases(node.children.begin() + 1, node.children.end());
        startItems(cases, open, kCaseLabel);
        for (const SyntaxNode *item : cases) {
            const SyntaxNode &body = *item->children.back();
            int colon = lastBefore(body.span.begin);
            if (body.children.empty())
                continue;
            colon = lastBefore(body.children[0]->span.begin);
            mark(colon, kCaseColon);
            startItems(body.children, colon, kCaseBodyItem);
            const SyntaxNode &first = *body.children[0];
            if (body.children.size() == 1 &&
                (first.kind == NodeKind::Yield || first.kind == NodeKind::Block))
                mark(colon + 1, kMayFollowCase);
        }
        // a case without statements
        for (const SyntaxNode *item : cases) {
            const SyntaxNode &body = *item->children.back();
            if (body.children.empty())
                mark(lastBefore(body.span.begin), kCaseColon);
        }
    }

    bool mayStayInline(const Visit &visit) const {
        const std::vector<const SyntaxNode *> &body = visit.node->children;
        const SyntaxNode *parent = visit.parent;
        bool single = body.size() == 1;
        bool yields = single && body[0]->kind == NodeKind::Yield;
        switch (parent->kind) {
        case NodeKind::Lambda:
        case NodeKind::Defer:
            return body.size() <= 1;
        case NodeKind::Catch:
        case NodeKind::Else:
        case NodeKind::IfExpression:
            return yields;
        case NodeKind::Function: // the closer of an extern handle
            return parent->text == "close" && visit.grandparent &&
                   visit.grandparent->kind == NodeKind::ExternHandle && body.size() <= 1;
        case NodeKind::Block: // `case X: { ... }`
            return single && visit.grandparent && visit.grandparent->kind == NodeKind::SwitchCase;
        default:
            return false;
        }
    }

    void block(const Visit &visit) {
        int open = firstFrom(visit.node->span.begin);
        // a case body has no braces of its own
        if (open >= static_cast<int>(items_.size()) || !items_[open].is(TokenKind::LeftBrace) ||
            (visit.parent && visit.parent->kind == NodeKind::SwitchCase))
            return;
        NodeKind above = visit.parent ? visit.parent->kind : NodeKind::Block;
        // a handler is indented from the line of its `catch` / `else`, which may be a later one
        bool handler = above == NodeKind::Catch || above == NodeKind::Else;
        bool ownLine = above == NodeKind::Block || (handler && handlerStartsLine(open));
        int anchor = ownLine ? open : firstFrom(visit.parent->span.begin);
        openBlock(open, std::min(anchor, open));
        startItems(visit.node->children, open, 0);
        // mutation 1231: every one-line body may keep its line
        if (visit.parent && (compilerMutation() == 1231 || mayStayInline(visit)))
            mark(open, kMayStayInline);
    }

    void binary(const SyntaxNode &node) {
        int i = lastBefore(node.children[1]->span.begin);
        mark(i, kBinary);
        if (node.text == ">>" && i > 0) {
            mark(i, kShiftSecond);
            mark(i - 1, kBinary);
        }
    }

    std::vector<Item> &items_;
};

} // namespace

void assignRoles(std::vector<Item> &items, const SyntaxNode &root) {
    RoleWalker walker(items);
    std::vector<Visit> pending{{&root, nullptr, nullptr}};
    while (!pending.empty()) {
        Visit visit = pending.back();
        pending.pop_back();
        walker.visit(visit);
        for (const SyntaxNode *child : visit.node->children)
            pending.push_back({child, visit.node, visit.parent});
    }
    for (Item &item : items)
        if ((item.is(TokenKind::Less) || item.is(TokenKind::Greater)) && !item.has(kBinary))
            item.roles |= kGeneric;
}

bool splitTypeClosers(const std::vector<Item> &items, std::vector<frontend::Token> &tokens) {
    std::vector<size_t> closers;
    for (const Item &item : items)
        if (item.is(TokenKind::GreaterEqual) && !item.has(kBinary))
            closers.push_back(item.token.span.begin);
    for (size_t i = tokens.size(); i-- > 0 && !closers.empty();) {
        if (tokens[i].span.begin != closers.back())
            continue;
        closers.pop_back();
        frontend::Token equals = tokens[i];
        equals.kind = TokenKind::Equal;
        equals.span.begin += 1;
        equals.text = equals.text.substr(1);
        tokens[i].kind = TokenKind::Greater;
        tokens[i].span.end = equals.span.begin;
        tokens[i].text = tokens[i].text.substr(0, 1);
        tokens.insert(tokens.begin() + static_cast<long>(i) + 1, equals);
    }
    return std::any_of(items.begin(), items.end(), [](const Item &item) {
        return item.is(TokenKind::GreaterEqual) && !item.has(kBinary);
    });
}

} // namespace saqut::format

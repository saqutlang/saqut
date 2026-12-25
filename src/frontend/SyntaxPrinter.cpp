// Expression/type printer for print-parse round trips (issue #311 step 7). The tree keeps Paren
// nodes and precedence is already encoded in its shape, so printing children inline reproduces the
// same tree when the text is parsed again.
#include "frontend/Dump.h"

#include "frontend/FrontendMutation.h"

namespace saqut::frontend {

namespace {

bool printNode(const SyntaxNode &node, std::string &out);

bool printList(const SyntaxNode &node, size_t first, std::string &out) {
    for (size_t i = first; i < node.children.size(); ++i) {
        if (i > first)
            out += ", ";
        if (!printNode(*node.children[i], out))
            return false;
    }
    return true;
}

bool printNode(const SyntaxNode &node, std::string &out) {
    switch (node.kind) {
    case NodeKind::Integer:
    case NodeKind::Double:
    case NodeKind::String:
    case NodeKind::Bool:
    case NodeKind::Null:
    case NodeKind::This:
    case NodeKind::Super:
    case NodeKind::Name:
        out += node.text;
        return true;
    case NodeKind::Paren:
        out += "(";
        if (!printNode(*node.children[0], out))
            return false;
        out += ")";
        return true;
    case NodeKind::Unary: {
        out += node.text;
        std::string operand;
        if (!printNode(*node.children[0], operand))
            return false;
        if (!operand.empty() && operand[0] == '-' && frontendMutation() != 52) // mutation 52
            out += " ";                                                        // never print `--`
        out += operand;
        return true;
    }
    case NodeKind::Binary:
        if (!printNode(*node.children[0], out))
            return false;
        out += " " + std::string(node.text) + " ";
        return printNode(*node.children[1], out);
    case NodeKind::Cast:
        if (!printNode(*node.children[0], out))
            return false;
        out += node.text.empty() || frontendMutation() == 53
                   ? " as "
                   : " as<" + std::string(node.text) + "> ";
        return printNode(*node.children[1], out);
    case NodeKind::Call:
        if (!printNode(*node.children[0], out))
            return false;
        out += "(";
        if (!printList(node, 1, out))
            return false;
        out += ")";
        return true;
    case NodeKind::OutArgument:
        out += "out ";
        return printNode(*node.children[0], out);
    case NodeKind::ShareArgument:
        out += "share ";
        return printNode(*node.children[0], out);
    case NodeKind::MoveArgument:
    case NodeKind::CopyArgument:
        out += node.kind == NodeKind::MoveArgument ? "move " : "copy ";
        return printNode(*node.children[0], out);
    case NodeKind::Member:
        if (!printNode(*node.children[0], out))
            return false;
        out += "." + std::string(node.text);
        return true;
    case NodeKind::Index:
        if (!printNode(*node.children[0], out))
            return false;
        out += "[";
        if (!printNode(*node.children[1], out))
            return false;
        out += "]";
        return true;
    case NodeKind::Propagate:
        if (!printNode(*node.children[0], out))
            return false;
        out += "?";
        return true;
    case NodeKind::New:
        if (node.text != "channel" && node.text != "mutex" && node.text != "atomic")
            out += "new ";
        if (!printNode(*node.children[0], out))
            return false;
        out += "(";
        if (!printList(node, 1, out))
            return false;
        out += ")";
        return true;
    case NodeKind::ArrayLiteral:
        out += "[";
        if (!printList(node, 0, out))
            return false;
        out += "]";
        return true;
    case NodeKind::StructLiteral:
        out += "{";
        for (size_t i = 0; i < node.children.size(); ++i) {
            const SyntaxNode &field = *node.children[i];
            if (i > 0)
                out += ", ";
            out += std::string(field.text) + " = ";
            if (field.children.empty() || !printNode(*field.children[0], out))
                return false;
        }
        out += "}";
        return true;
    case NodeKind::NamedType:
        out += node.text;
        if (!node.children.empty()) {
            out += "<";
            if (!printList(node, 0, out))
                return false;
            out += ">";
        }
        return true;
    case NodeKind::ArrayType:
        if (!printNode(*node.children[0], out))
            return false;
        out += "[]";
        return true;
    case NodeKind::FunctionType:
        if (!printNode(*node.children[0], out))
            return false;
        out += "(";
        if (!printList(node, 1, out))
            return false;
        out += ")";
        return true;
    default:
        return false; // statements, lambdas, handlers, errors: not printable here
    }
}

} // namespace

bool printExpression(const SyntaxNode &node, std::string &output) {
    std::string text;
    if (!printNode(node, text)) {
        output.clear();
        return false;
    }
    output = std::move(text);
    return true;
}

} // namespace saqut::frontend

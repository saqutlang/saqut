// Tree building for `saqut exec` (driver/ExecProgram.h).
#include "driver/ExecProgram.h"

#include "compiler/check/InferredType.h"
#include "support/CompilerMutation.h"

namespace saqut::driver {

using compiler::Ty;
using compiler::TyKind;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// The function around the text. No identifier has a space, so the text cannot name it; a
// diagnostic about its result calls it by this.
constexpr std::string_view kBodyName = "exec text";

// The variable an opt is opened into.
constexpr std::string_view kValueName = "exec value";

// The code around the text. A failure that reaches the top is written to stderr and ends with 1.
constexpr const char *kPrintsValue =
    "import { write as __exec_write } from \"stderr\";\n"
    "Result<void> __exec_body() {}\n"
    "int main() {\n"
    "    __exec_body() catch __failure {\n"
    "        __exec_write(__failure.message + \"\\n\") catch __ignored { };\n"
    "        return 1;\n"
    "    };\n"
    "    return 0;\n"
    "}\n";
constexpr const char *kReturnsCode =
    "import { write as __exec_write } from \"stderr\";\n"
    "Result<int> __exec_body() {}\n"
    "int main() {\n"
    "    return __exec_body() catch __failure {\n"
    "        __exec_write(__failure.message + \"\\n\") catch __ignored { };\n"
    "        yield 1;\n"
    "    };\n"
    "}\n";

// `return` outside every function and lambda, found in the tree.
bool returns(const SyntaxNode &node) {
    if (node.kind == NodeKind::Return)
        return true;
    // mutation 471: the `return` of a lambda counts as one of the text
    if (node.kind == NodeKind::Lambda && compilerMutation() != 471)
        return false;
    for (const SyntaxNode *child : node.children)
        if (returns(*child))
            return true;
    return false;
}

bool hasValuedReturn(const SyntaxNode &node) {
    if (node.kind == NodeKind::Return)
        return !node.children.empty();
    if (node.kind == NodeKind::Lambda)
        return false;
    for (const SyntaxNode *child : node.children)
        if (hasValuedReturn(*child))
            return true;
    return false;
}

// Gives every node of the surrounding code a place in the user's text.
void place(const SyntaxNode &node, frontend::SourceSpan span) {
    auto &changed = const_cast<SyntaxNode &>(node);
    changed.span = span;
    if (changed.text == "__exec_body")
        changed.text = kBodyName;
    for (const SyntaxNode *child : node.children)
        place(*child, span);
}

const char *typeName(TyKind kind) {
    switch (kind) {
    case TyKind::Bool:
        return "bool";
    case TyKind::Byte:
        return "byte";
    case TyKind::Int:
        return "int";
    case TyKind::Uint:
        return "uint";
    case TyKind::Long:
        return "long";
    case TyKind::Ulong:
        return "ulong";
    case TyKind::Double:
        return "double";
    case TyKind::Decimal:
        return "decimal";
    case TyKind::String:
        return "string";
    default:
        return nullptr;
    }
}

// The type of an array of literals that are all alike (`[[1], [2]]`: int, two deep), as where a
// generic works its type out; Error for any other array and for every other expression.
struct LiteralArray {
    Ty base = Ty::Error;
    unsigned depth = 0;
};

LiteralArray literalArrayOf(const SyntaxNode &node) {
    if (node.kind != NodeKind::ArrayLiteral || node.children.empty())
        return {};
    LiteralArray all;
    for (const SyntaxNode *item : node.children) {
        LiteralArray one = item->kind == NodeKind::ArrayLiteral
                               ? literalArrayOf(*item)
                               : LiteralArray{compiler::literalTypeOf(*item), 0};
        if (one.base == Ty::Error ||
            (all.base != Ty::Error && (one.base != all.base || one.depth + 1 != all.depth)))
            return {};
        all = {one.base, one.depth + 1};
    }
    return all;
}

// What has a `toString`: the simple types and arrays of them.
bool isPrintable(Ty type) {
    if (type.is(TyKind::Array))
        return isPrintable(type.element());
    return typeName(type.kind()) != nullptr;
}

} // namespace

ExecProgram::ExecProgram(const std::string &text, frontend::DiagnosticSink &sink) {
    file_ =
        std::make_unique<frontend::SourceFile>(frontend::SourceFile::load("<exec>", text, sink, 0));
    frontend::Script script = frontend::parseScript(*file_, sink);
    tree_ = std::make_unique<frontend::SyntaxTree>(std::move(script.tree));
    span_ = file_->span(0, file_->size());
    for (const SyntaxNode *item : tree_->root->children)
        if (item->kind == NodeKind::Function && item->text == "main")
            sink.error(frontend::DiagnosticCode::InvalidMain, item->span,
                       "`main` cannot be defined here: the exec text is the body of the program");
    bool returnsSomewhere = false, returnsAValue = false;
    for (const SyntaxNode *statement : script.statements) {
        returnsSomewhere = returnsSomewhere || returns(*statement);
        returnsAValue = returnsAValue || hasValuedReturn(*statement);
    }
    if (sink.errorCount() > 0)
        return;
    surround(returnsAValue, sink);
    *body_ = std::move(script.statements);
    if (!returnsSomewhere && !body_->empty() &&
        body_->back()->kind == NodeKind::ExpressionStatement) {
        value_ = body_->back()->children[0];
        valueAt_ = body_->size() - 1;
    }
    SyntaxNode *last = node(NodeKind::Return, {}, {});
    if (returnsAValue) {
        SyntaxNode *zero = node(NodeKind::Integer, "0", {});
        last->children = {zero};
    }
    body_->push_back(last);
    declareLiteralArray();
}

// Parses the surrounding code and puts its declarations beside those of the text.
void ExecProgram::surround(bool returnsCode, frontend::DiagnosticSink &sink) {
    surroundingFile_ = std::make_unique<frontend::SourceFile>(
        "<exec>", returnsCode ? kReturnsCode : kPrintsValue, 0);
    surroundingTree_ =
        std::make_unique<frontend::SyntaxTree>(frontend::parseSourceUnit(*surroundingFile_, sink));
    auto &items = const_cast<SyntaxNode *>(tree_->root)->children;
    for (const SyntaxNode *item : surroundingTree_->root->children) {
        place(*item, span_);
        items.push_back(item);
        if (item->kind == NodeKind::Function && item->text == kBodyName)
            body_ = &const_cast<SyntaxNode *>(item->children[2])->children;
    }
}

SyntaxNode *ExecProgram::node(NodeKind kind, std::string_view text,
                              std::initializer_list<const SyntaxNode *> children) {
    SyntaxNode *made = tree_->arena.create(kind, value_ ? value_->span : span_, text);
    made->children = children;
    return made;
}

const SyntaxNode *ExecProgram::typeNode(Ty type) {
    if (type.is(TyKind::Array))
        return node(NodeKind::ArrayType, {}, {typeNode(type.element())});
    return node(NodeKind::NamedType, typeName(type.kind()), {});
}

// `print(value.toString());`
const SyntaxNode *ExecProgram::print(const SyntaxNode *value) {
    const SyntaxNode *member = node(NodeKind::Member, "toString", {value});
    const SyntaxNode *text = node(NodeKind::Call, {}, {member});
    const SyntaxNode *call = node(NodeKind::Call, {}, {node(NodeKind::Name, "print", {}), text});
    return node(NodeKind::ExpressionStatement, {}, {call});
}

// `let v : T[] = [..];`: the value now has a type, and it is the name that is printed.
void ExecProgram::declareLiteralArray() {
    LiteralArray array = value_ != nullptr ? literalArrayOf(*value_) : LiteralArray{};
    if (array.base == Ty::Error || compilerMutation() == 771) // mutation 771: no type is worked out
        return;
    const SyntaxNode *type = typeNode(array.base);
    for (unsigned i = 0; i < array.depth; ++i)
        type = node(NodeKind::ArrayType, {}, {type});
    const SyntaxNode *declarator = node(NodeKind::Declarator, kValueName, {type, value_});
    (*body_)[valueAt_] = node(NodeKind::Let, {}, {declarator});
    const SyntaxNode *name = node(NodeKind::Name, kValueName, {});
    value_ = name;
    valueAt_ += 1;
    body_->insert(body_->begin() + static_cast<long>(valueAt_),
                  node(NodeKind::ExpressionStatement, {}, {name}));
}

// `let v : T = value else { print("null"); return; }; print(v.toString());`
void ExecProgram::printOptional(const SyntaxNode *value, Ty type) {
    const SyntaxNode *word = node(NodeKind::String, "\"null\"", {});
    const SyntaxNode *call = node(NodeKind::Call, {}, {node(NodeKind::Name, "print", {}), word});
    const SyntaxNode *block =
        node(NodeKind::Block, {},
             {node(NodeKind::ExpressionStatement, {}, {call}), node(NodeKind::Return, {}, {})});
    const SyntaxNode *opened = node(NodeKind::Else, {}, {value, block});
    const SyntaxNode *declarator = node(NodeKind::Declarator, kValueName, {typeNode(type), opened});
    (*body_)[valueAt_] = node(NodeKind::Let, {}, {declarator});
    body_->insert(body_->begin() + static_cast<long>(valueAt_) + 1,
                  print(node(NodeKind::Name, kValueName, {})));
}

void ExecProgram::printValue(Ty type) {
    const SyntaxNode *value = value_;
    // mutation 472: a failed last call is dropped like a value
    if (type.is(TyKind::Result) && compilerMutation() != 472) {
        value = node(NodeKind::Propagate, {}, {value});
        type = type.element();
        (*body_)[valueAt_] = node(NodeKind::ExpressionStatement, {}, {value});
    }
    if (isPrintable(type))
        (*body_)[valueAt_] = print(value);
    else if (type.is(TyKind::Optional) && isPrintable(type.element()))
        printOptional(value, type.element());
}

} // namespace saqut::driver

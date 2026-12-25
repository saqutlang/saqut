// Syntax tree: single-type (SyntaxNode) nodes held in an arena; no semantic information, every node
// carries a SourceSpan. A bad spot leaves an ErrorExpression/ErrorStatement node and parsing goes
// on. Issue #311 step 3. One node type was chosen: LSP, dumping and traversal live in one place, no
// class per kind.
//
// Child layout (text = the node's name/operator/spelling):
//   Integer/Double/String/Bool/Null/This/Name   text = source spelling; no children
//   Paren [expression]   Unary text=op [operand]   Binary text=op [left, right]
//   Cast text=mode("" or wrap clamp truncate round floor ceil) [expression, target type]
//   Call [callee, arguments...]   MoveArgument/CopyArgument/SpreadArgument [expression]
//   Member text=field [object]   Index [object, index]   Propagate [expression]
//   Catch text=bound name [expression, block]   Else [expression, block]
//   Lambda [return type, ParameterList, block]   New [type, arguments...]
//   StructLiteral [FieldInitializer...]   FieldInitializer text=field [expression]
//   ArrayLiteral [elements...]
//   IfStatement/IfExpression [condition, block, (block | If)?]   While* [condition, block]
//   For* [initializer|Missing, condition|Missing, step|Missing, block]
//   ForEach* text=variable name, isConst [type|Missing, sequence expression, block, ForEachValue?]
//   ForEachValue text=the second variable name (`k : K, v : V in map`), isConst [type]
//   Switch* [subject, SwitchCase...]   SwitchCase text="default" or "" [values..., Block]
//   NamedType text=name [type arguments...]   ArrayType [element type]
//   FunctionType [return type, parameter types...]
//   Block [statements...]   Let/Const [Declarator...]   Declarator text=name [type|Missing,
//   initializer?] Assignment text=op [target, value]   ExpressionStatement [expression]
//   SpawnStatement [call]   Return [expression?]   Yield [expression] Parameter text=name, variadic
//   [type|Missing]   ParameterList [Parameter...] Function(exported) text=name [return type,
//   ParameterList, block | ForeignBody]   ForeignBody text=C symbol [String source] (`: symbol from
//   "source";`) Struct(exported) text=name [Field...] Field text=name [type, initializer?] (the
//   access level is in `access`, not in text)   Class(exported) text=name [ClassBase?,
//   ClassInterfaces?, members...] ClassBase [NamedType]   ClassInterfaces [NamedType...]
//   MemberGroup access [members...] Method [return type | Missing (constructor), ParameterList,
//   block | Missing (interface)] text=name, modifier   Interface(exported) text=name [Method...]
//   ExternBlock [String names..., Function(body ForeignBody)..., ExternHandle..., Struct...]; an
//   `out` parameter has
//   modifier "out"   OutArgument [expression] (`out x` in a call)
//   Super (`super`) Generics (DECISIONS.md L-7.7, 7.10): a Function gets TypeParameters as its 4th
//   child, a Struct or Class as its first child. TypeParameters [TypeParameter...]   TypeParameter
//   text=name [constraint type?]
//   Enum(exported) text=name [EnumMember...]   EnumMember text=name (integerValue/hasValue) Import
//   [ImportSpecifier..., String(path)]   ImportSpecifier text=name (with `as`: the second child is
//   a Name) SourceUnit [top-level items...]
#pragma once

#include "frontend/SourceFile.h"
#include "frontend/SourceSpan.h"

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace saqut::frontend {

enum class NodeKind {
#define NODE(name) name,
#include "frontend/SyntaxNodeKinds.def"
#undef NODE
};

std::string_view nodeKindName(NodeKind kind);

struct SyntaxNode {
    NodeKind kind = NodeKind::Missing;
    SourceSpan span;
    std::string_view text;
    std::string_view
        access; // Field/Method/MemberGroup: "public" | "private" | "" (default private)
    uint64_t integerValue = 0; // Integer, EnumMember value
    bool wide = false;         // Integer above the u64 range: only a `decimal` holds it
    double doubleValue = 0;    // Double
    bool exported = false;     // the `export` prefix
    bool isConst = false;      // ForEach*: the loop variable is `const` (false: `let`)
    bool hasValue = false;     // EnumMember: `= value` was written
    bool variadic = false;     // Parameter: written `...name : T[]`
    std::string_view modifier; // Method: "virtual" | "override" | ""
    bool borrowed = false;     // extern Function: `borrowed Ad f(...)`, C keeps the handle
    bool deferred = false;     // Block: a body the parser only skipped (`SyntaxTree::deferred`)
    std::vector<const SyntaxNode *> children;
};

class Parser;

// Owns the nodes; addresses are stable (deque). The tree counts as immutable once the parser is
// done.
class SyntaxArena {
  public:
    SyntaxNode *create(NodeKind kind, SourceSpan span, std::string_view text = {});
    size_t size() const { return nodes_.size(); }

  private:
    std::deque<SyntaxNode> nodes_;
};

struct SyntaxTree {
    SyntaxArena arena;
    const SyntaxNode *root = nullptr;
    size_t progressGuardTrips = 0; // parser loop made no progress (must stay 0; tests assert)
    size_t maxDepth = 0;           // deepest recursion level reached while parsing
    // Kept when function bodies were skipped: it holds the tokens and owns the nodes it parses.
    std::shared_ptr<Parser> deferred;
    // Parses a skipped body in place; a block that was parsed before is left as it is.
    void parseBody(const SyntaxNode &block);
};

// All nodes (root included) in pre-order; non-recursive (very deep trees cannot overflow the
// stack).
std::vector<const SyntaxNode *> collectNodes(const SyntaxNode &root);

// Deterministic S-expression: `(Kind "text" child...)`; with positions `(Kind line:column "text"
// ...)`. In the multi-line form every node is on its own line, indented by 2 spaces (for golden
// files).
std::string dumpSyntaxTree(const SyntaxNode &root, const SourceFile *positions = nullptr);
// Short single-line form (tree shape comparison in tests).
std::string dumpSyntaxTreeCompact(const SyntaxNode &root);

} // namespace saqut::frontend

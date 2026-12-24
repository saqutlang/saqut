// Which loops are split into chunks (CountedLoopEmitter): the direction, the step and the bound of
// a loop whose bound cannot change while a chunk runs (DECISIONS.md K-115).
#pragma once

#include "compiler/emit/EmitterContext.h"

#include <cstdint>
#include <optional>

namespace saqut::compiler::emit {

class ScopeEmitter;

struct CountedShape {
    const frontend::SyntaxNode *bound = nullptr; // a literal, a local name or `name.length`
    int64_t step = 1;                            // negative: the loop falls
    bool inclusive = false;                      // `<=` or `>=`
    // The counter may wrap on its way to the bound unless the bound leaves room for one more
    // step: a runtime test picks between the split loop and the loop as written.
    bool needsRoom() const { return step != 1 || inclusive; }
};

class CountedLoopShapes {
  public:
    CountedLoopShapes(EmitterContext &context, ScopeEmitter &scopes)
        : context_(context), state_(context.state), scopes_(scopes) {}
    // `for (let i = a; i < bound; i += step) body` and its `<=`, `>`, `>=`, `-=` forms
    std::optional<CountedShape> ofFor(const frontend::SyntaxNode &node);
    // `while (i < bound) { ...; i += 1; }`
    std::optional<CountedShape> ofWhile(const frontend::SyntaxNode &node);

  private:
    bool boundIsFixed(const frontend::SyntaxNode &bound, std::string_view variable,
                      const frontend::SyntaxNode &body);
    const Binding *localBinding(std::string_view name);
    bool cannotResize(const frontend::SyntaxNode &node, std::string_view array);
    bool isPlainNode(const frontend::SyntaxNode &node);

    EmitterContext &context_;
    FunctionState &state_;
    ScopeEmitter &scopes_;
};

} // namespace saqut::compiler::emit

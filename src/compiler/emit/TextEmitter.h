// The text of the values that have no std `toString`: an enum gives the name of its value, an opt
// the text of what it holds or "null" (DECISIONS.md K-151, K-90).
#pragma once

#include "compiler/emit/EmitValues.h"
#include "compiler/emit/EmitterContext.h"
#include "frontend/SyntaxTree.h"

namespace saqut::compiler::emit {

class CountingEmitter;
class FlowEmitter;
class LocalEmitter;
class ObjectEmitter;
class OptionalEmitter;
class StringEmitter;
class TypeEmitter;

class TextEmitter {
  public:
    TextEmitter(EmitterContext &context, CountingEmitter &counting, FlowEmitter &flow,
                LocalEmitter &locals, ObjectEmitter &objects, OptionalEmitter &optionals,
                StringEmitter &strings, TypeEmitter &types)
        : context_(context), builder_(context.builder), counting_(counting), flow_(flow),
          locals_(locals), objects_(objects), optionals_(optionals), strings_(strings),
          types_(types) {}
    // An enum or an opt as text. `element`: inside an array, where a string is quoted and a class
    // object shows its type name; otherwise it is what `value.toString()` gives. The value stays
    // the caller's.
    Val emitText(const frontend::SyntaxNode &node, const Val &value, bool element);

  private:
    Val emitEnumName(const frontend::SyntaxNode &node, const Val &value);
    Val emitOptional(const frontend::SyntaxNode &node, const Val &value, bool element);

    EmitterContext &context_;
    hir::Builder &builder_;
    CountingEmitter &counting_;
    FlowEmitter &flow_;
    LocalEmitter &locals_;
    ObjectEmitter &objects_;
    OptionalEmitter &optionals_;
    StringEmitter &strings_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

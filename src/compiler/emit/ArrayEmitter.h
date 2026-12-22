// Arrays (DECISIONS.md L-9-L-10). The RC rules that need a container live here: an element read
// is borrowed (`array_get`); rule 10 retains it before an owned temporary base is released; rule 4
// releases an overwritten element after the write; storing into an array takes a count of its own
// (rule 6).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ConversionEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FlowEmitter;
class LocalEmitter;
class LockGuardEmitter;
class OperatorEmitter;
class TypeEmitter;

class ArrayEmitter {
  public:
    ArrayEmitter(EmitterContext &context, ConversionEmitter &conversions, CountingEmitter &counting,
                 ExpressionEmitter &expressions, FlowEmitter &flow, LocalEmitter &locals,
                 LockGuardEmitter &lockGuard, OperatorEmitter &operators, TypeEmitter &types)
        : context_(context), builder_(context.builder), state_(context.state),
          conversions_(conversions), counting_(counting), expressions_(expressions), flow_(flow),
          locals_(locals), lockGuard_(lockGuard), operators_(operators), types_(types) {}
    Val emitArrayLiteral(const frontend::SyntaxNode &node);
    Val arrayOf(const std::vector<Val> &values, Ty type);
    Val emitIndex(const frontend::SyntaxNode &node);
    Val emitTypeCreate(const frontend::SyntaxNode &node);
    void emitIndexAssignment(const frontend::SyntaxNode &node);

  private:
    EmitterContext &context_;
    hir::Builder &builder_;
    FunctionState &state_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    LocalEmitter &locals_;
    LockGuardEmitter &lockGuard_;
    OperatorEmitter &operators_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

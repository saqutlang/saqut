// Binary and short-circuit operators.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CountingEmitter;
class ExpressionEmitter;
class FlowEmitter;
class FunctionDeclarations;
class TypeEmitter;

class OperatorEmitter {
  public:
    OperatorEmitter(EmitterContext &context, CountingEmitter &counting,
                    ExpressionEmitter &expressions, FlowEmitter &flow,
                    FunctionDeclarations &functions, TypeEmitter &types)
        : context_(context), builder_(context.builder), counting_(counting),
          expressions_(expressions), flow_(flow), functions_(functions), types_(types) {}
    Val emitLogical(const frontend::SyntaxNode &node);
    Val applyBinary(const std::string &op, Ty operandType, const Val &left, const Val &right);
    Val emitBinary(const frontend::SyntaxNode &node);

  private:
    EmitterContext &context_;
    hir::Builder &builder_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    FunctionDeclarations &functions_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

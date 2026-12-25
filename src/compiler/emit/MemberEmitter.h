// `x.name` and `x.name(...)` on built-in members, and the dispatch to the class that handles them.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ArrayEmitter;
class CallEmitter;
class CallbackEmitter;
class ConversionEmitter;
class CountingEmitter;
class ErrorEmitter;
class ExpressionEmitter;
class FlowEmitter;
class FunctionDeclarations;
class HandleEmitter;
class LockGuardEmitter;
class ObjectEmitter;
class ResultEmitter;
class SwitchEmitter;
class TextEmitter;
class TypeEmitter;

class MemberEmitter {
  public:
    MemberEmitter(EmitterContext &context, ArrayEmitter &arrays, CallEmitter &calls,
                  CallbackEmitter &callbacks, ConversionEmitter &conversions,
                  CountingEmitter &counting, ErrorEmitter &errors, ExpressionEmitter &expressions,
                  FlowEmitter &flow, FunctionDeclarations &functions, HandleEmitter &handles,
                  LockGuardEmitter &lockGuard, ObjectEmitter &objects, ResultEmitter &results,
                  SwitchEmitter &switches, TextEmitter &texts, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), arrays_(arrays), calls_(calls), callbacks_(callbacks),
          conversions_(conversions), counting_(counting), errors_(errors),
          expressions_(expressions), flow_(flow), functions_(functions), handles_(handles),
          lockGuard_(lockGuard), objects_(objects), results_(results), switches_(switches),
          texts_(texts), types_(types) {}
    Val emitMember(const frontend::SyntaxNode &node);
    Val emitMethodCall(const frontend::SyntaxNode &node);

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    ArrayEmitter &arrays_;
    CallEmitter &calls_;
    CallbackEmitter &callbacks_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ErrorEmitter &errors_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    FunctionDeclarations &functions_;
    HandleEmitter &handles_;
    LockGuardEmitter &lockGuard_;
    ObjectEmitter &objects_;
    ResultEmitter &results_;
    SwitchEmitter &switches_;
    TextEmitter &texts_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

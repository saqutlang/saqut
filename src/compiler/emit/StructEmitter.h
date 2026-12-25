// Structs (DECISIONS.md L-7.1-7.4). A struct is an RC `obj`; a literal is `obj_new` (+1, every
// field value moves in: a borrowed one is retained first, rule 6). A field read is borrowed from
// its struct (`field_get`): rules 1 and 2 retain it around calls, rule 10 before an owned temporary
// struct dies. A field write releases the old value after the new one is stored (rule 4).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ConstructorEmitter;
class ConversionEmitter;
class CountingEmitter;
class ErrorEmitter;
class ExpressionEmitter;
class LockGuardEmitter;
class OperatorEmitter;
class OptionalEmitter;
class TypeEmitter;

class StructEmitter {
  public:
    StructEmitter(EmitterContext &context, ConstructorEmitter &constructors,
                  ConversionEmitter &conversions, CountingEmitter &counting, ErrorEmitter &errors,
                  ExpressionEmitter &expressions, LockGuardEmitter &lockGuard,
                  OperatorEmitter &operators, OptionalEmitter &optionals, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), constructors_(constructors), conversions_(conversions),
          counting_(counting), errors_(errors), expressions_(expressions), lockGuard_(lockGuard),
          operators_(operators), optionals_(optionals), types_(types) {}
    Val emitStructLiteral(const frontend::SyntaxNode &node);
    Val emitFieldRead(const frontend::SyntaxNode &node);
    void emitFieldAssignment(const frontend::SyntaxNode &node);

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    ConstructorEmitter &constructors_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ErrorEmitter &errors_;
    ExpressionEmitter &expressions_;
    LockGuardEmitter &lockGuard_;
    OperatorEmitter &operators_;
    OptionalEmitter &optionals_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

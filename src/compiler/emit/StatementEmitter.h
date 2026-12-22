// Statements. Scopes, loops and early exits carry the RC rules 7, 8 and 12.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ArrayEmitter;
class CellEmitter;
class ChoiceEmitter;
class ConstructorEmitter;
class ConversionEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FlowEmitter;
class ForEachEmitter;
class GlobalEmitter;
class LambdaEmitter;
class LocalEmitter;
class LockEmitter;
class LoopEmitter;
class OperatorEmitter;
class ScopeEmitter;
class SpawnEmitter;
class StructEmitter;
class SwitchEmitter;
class TypeEmitter;

class StatementEmitter {
  public:
    StatementEmitter(EmitterContext &context, ArrayEmitter &arrays, CellEmitter &cells,
                     ChoiceEmitter &choices, ConstructorEmitter &constructors,
                     ConversionEmitter &conversions, CountingEmitter &counting,
                     ExpressionEmitter &expressions, FlowEmitter &flow, ForEachEmitter &forEach,
                     GlobalEmitter &globals, LambdaEmitter &lambdas, LocalEmitter &locals,
                     LockEmitter &locks, LoopEmitter &loops, OperatorEmitter &operators,
                     ScopeEmitter &scopes, SpawnEmitter &spawns, StructEmitter &structs,
                     SwitchEmitter &switches, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), arrays_(arrays), cells_(cells), choices_(choices),
          constructors_(constructors), conversions_(conversions), counting_(counting),
          expressions_(expressions), flow_(flow), forEach_(forEach), globals_(globals),
          lambdas_(lambdas), locals_(locals), locks_(locks), loops_(loops), operators_(operators),
          scopes_(scopes), spawns_(spawns), structs_(structs), switches_(switches), types_(types) {}
    void emitStatement(const frontend::SyntaxNode &node);
    void emitBlock(const frontend::SyntaxNode &node, bool newScope);

  private:
    void emitDeclaration(const frontend::SyntaxNode &node);
    void emitAssignment(const frontend::SyntaxNode &node);
    void emitReturn(const frontend::SyntaxNode &node);
    void emitJump(bool isBreak);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    ArrayEmitter &arrays_;
    CellEmitter &cells_;
    ChoiceEmitter &choices_;
    ConstructorEmitter &constructors_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    ForEachEmitter &forEach_;
    GlobalEmitter &globals_;
    LambdaEmitter &lambdas_;
    LocalEmitter &locals_;
    LockEmitter &locks_;
    LoopEmitter &loops_;
    OperatorEmitter &operators_;
    ScopeEmitter &scopes_;
    SpawnEmitter &spawns_;
    StructEmitter &structs_;
    SwitchEmitter &switches_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

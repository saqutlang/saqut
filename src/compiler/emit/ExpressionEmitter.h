// The expression dispatcher and operand order. Every temporary is block-local: before control
// flow splits (`&&`, `||`) the operands emitted so far are spilled into hidden variables.
#pragma once

#include "compiler/emit/EmitterContext.h"

#include <functional>

namespace saqut::compiler::emit {

class ArrayEmitter;
class CallEmitter;
class CastEmitter;
class ChoiceEmitter;
class CountingEmitter;
class GlobalEmitter;
class LambdaEmitter;
class LockGuardEmitter;
class MemberEmitter;
class ObjectEmitter;
class OperatorEmitter;
class ResultEmitter;
class ScopeEmitter;
class StructEmitter;
class SwitchEmitter;
class TransferEmitter;
class TypeEmitter;

class ExpressionEmitter {
  public:
    ExpressionEmitter(EmitterContext &context, ArrayEmitter &arrays, CallEmitter &calls,
                      CastEmitter &casts, ChoiceEmitter &choices, CountingEmitter &counting,
                      GlobalEmitter &globals, LambdaEmitter &lambdas, LockGuardEmitter &lockGuard,
                      MemberEmitter &members, ObjectEmitter &objects, OperatorEmitter &operators,
                      ResultEmitter &results, ScopeEmitter &scopes, StructEmitter &structs,
                      SwitchEmitter &switches, TransferEmitter &transfers, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), arrays_(arrays), calls_(calls), casts_(casts), choices_(choices),
          counting_(counting), globals_(globals), lambdas_(lambdas), lockGuard_(lockGuard),
          members_(members), objects_(objects), operators_(operators), results_(results),
          scopes_(scopes), structs_(structs), switches_(switches), transfers_(transfers),
          types_(types) {}
    Val emitExpression(const frontend::SyntaxNode &node);
    bool mayBranch(const frontend::SyntaxNode &node) const;
    bool mayAssign(const frontend::SyntaxNode &node) const;
    // `readTarget` runs before the last operand, on the values so far; what it gives waits like an
    // operand and is returned before the last one.
    std::vector<Val>
    emitOperands(const std::vector<const frontend::SyntaxNode *> &nodes,
                 const std::function<Val(const std::vector<Val> &)> &readTarget = {});
    // Does a block of `value` assign what `target` names? Then `target op= value` reads the old
    // target first, like `target = target op value`.
    bool assignsTarget(const frontend::SyntaxNode &value, const frontend::SyntaxNode &target) const;
    // The old target and then the value, for a `target` of which assignsTarget holds.
    std::pair<Val, Val> emitAfterTarget(const std::function<Val()> &readTarget,
                                        const frontend::SyntaxNode &value);

  private:
    Val emitExpressionKind(const frontend::SyntaxNode &node);
    Val emitUnary(const frontend::SyntaxNode &node);

    Val emitLiteral(const frontend::SyntaxNode &node, Ty type);
    Val emitDecimalLiteral(const frontend::SyntaxNode &literal, bool negated);
    Val emitName(const frontend::SyntaxNode &node);
    Val emitBinaryForm(const frontend::SyntaxNode &node);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    ArrayEmitter &arrays_;
    CallEmitter &calls_;
    CastEmitter &casts_;
    ChoiceEmitter &choices_;
    CountingEmitter &counting_;
    GlobalEmitter &globals_;
    LambdaEmitter &lambdas_;
    LockGuardEmitter &lockGuard_;
    MemberEmitter &members_;
    ObjectEmitter &objects_;
    OperatorEmitter &operators_;
    ResultEmitter &results_;
    ScopeEmitter &scopes_;
    StructEmitter &structs_;
    SwitchEmitter &switches_;
    TransferEmitter &transfers_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit

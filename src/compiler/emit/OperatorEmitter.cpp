// OperatorEmitter: see OperatorEmitter.h.
#include "compiler/emit/OperatorEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;
using hir::Op;

// Short-circuit `&&` / `||`: the result lives in a hidden bool variable that both paths write.
Val OperatorEmitter::emitLogical(const SyntaxNode &node) {
    bool isAnd = node.text == "&&";
    hir::Type *boolT = types_.hirType(Ty::Bool);
    Val left = expressions_.emitExpression(*node.children[0]);
    hir::Var *result =
        builder_.declareVariable(boolT, context_.uniqueName("logic"), builder_.constZero(boolT));
    builder_.markVariableArtificial(result);
    builder_.assignTo(builder_.copy(boolT, left.value), result);
    hir::Block *rhs = builder_.declareBlock(context_.uniqueName("rhs"));
    hir::Block *end = builder_.declareBlock(context_.uniqueName("logic.end"));
    hir::Value *condition = result;
    if (compilerMutation() == 22) // mutation 22: no short circuit, the right side always runs
        condition = builder_.constBool(true);
    if (isAnd || compilerMutation() == 22)
        builder_.condBr(condition, rhs, end);
    else
        builder_.condBr(condition, end, rhs);
    flow_.startBlock(rhs);
    Val right = expressions_.emitExpression(*node.children[1]);
    builder_.assignTo(builder_.copy(boolT, right.value), result);
    builder_.br(end);
    flow_.startBlock(end);
    return {result, Own::Plain, Ty::Bool};
}

Val OperatorEmitter::applyBinary(const std::string &op, Ty operandType, const Val &left,
                                 const Val &right) {
    hir::Type *operandT = types_.hirType(operandType);
    if (operandType == Ty::String) {
        if (op == "+")
            return {builder_.stringConcat(left.value, right.value), Own::Owned, Ty::String};
        if (op != "==" && op != "!=") { // K-91: byte order, std `compareStrings` gives <0, 0, >0
            hir::Type *intT = types_.hirType(Ty::Int);
            hir::Value *order = builder_.call(functions_.standardFunction("compareStrings"),
                                              {left.value, right.value});
            static const std::unordered_map<std::string, Op> ordering = {
                {"<", Op::Lt}, {"<=", Op::Le}, {">", Op::Gt}, {">=", Op::Ge}};
            Op chosen = ordering.at(op);
            if (compilerMutation() == 143 &&
                chosen == Op::Lt) // mutation 143: `<` of strings is `<=`
                chosen = Op::Le;
            return {builder_.compare(chosen, intT, order, builder_.constSigned(intT, 0)),
                    Own::Plain, Ty::Bool};
        }
        hir::Instruction *equal = builder_.stringEq(left.value, right.value);
        if (op == "==")
            return {equal, Own::Plain, Ty::Bool};
        return {builder_.unary(Op::Not, types_.hirType(Ty::Bool), equal), Own::Plain, Ty::Bool};
    }
    static const std::unordered_map<std::string, Op> arithmetic = {
        {"+", Op::Add}, {"-", Op::Sub}, {"*", Op::Mul}, {"/", Op::Div},  {"%", Op::Rem},
        {"&", Op::And}, {"|", Op::Or},  {"^", Op::Xor}, {"<<", Op::Shl}, {">>", Op::Shr}};
    static const std::unordered_map<std::string, Op> comparison = {{"==", Op::Eq}, {"!=", Op::Ne},
                                                                   {"<", Op::Lt},  {"<=", Op::Le},
                                                                   {">", Op::Gt},  {">=", Op::Ge}};
    auto arithmeticOp = arithmetic.find(op);
    if (arithmeticOp != arithmetic.end())
        return {builder_.binary(arithmeticOp->second, operandT, left.value, right.value),
                Own::Plain, operandType};
    Op compareOp = comparison.at(op);
    if (compilerMutation() == 25 && compareOp == Op::Lt) // mutation 25: `<` becomes `<=`
        compareOp = Op::Le;
    return {builder_.compare(compareOp, operandT, left.value, right.value), Own::Plain, Ty::Bool};
}

Val OperatorEmitter::emitBinary(const SyntaxNode &node) {
    std::vector<Val> operands = expressions_.emitOperands({node.children[0], node.children[1]});
    context_.locate(node);
    Val result = applyBinary(std::string(node.text), context_.typeOf(*node.children[0]),
                             operands[0], operands[1]);
    if (compilerMutation() != 9) // mutation 9: owned operand temporaries leak
        for (const Val &operand : operands)
            counting_.releaseIfOwned(operand);
    return result;
}

} // namespace saqut::compiler::emit

// StructEmitter: see StructEmitter.h.
#include "compiler/emit/StructEmitter.h"
#include "compiler/emit/ConstructorEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ErrorEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/LockGuardEmitter.h"
#include "compiler/emit/OperatorEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

Val StructEmitter::emitStructLiteral(const SyntaxNode &node) {
    Ty type = context_.typeOf(node);
    const StructInfo &info = *type.structInfo();
    std::vector<const SyntaxNode *> valueNodes;
    for (const SyntaxNode *initializer : node.children)
        valueNodes.push_back(initializer->children[0]);
    std::vector<Val> values = expressions_.emitOperands(valueNodes); // in source order
    context_.locate(node);
    std::vector<hir::FieldValue> fields;
    std::vector<bool> given(info.fields.size(), false);
    for (size_t i = 0; i < values.size(); ++i) {
        int index = info.fieldIndex(std::string(node.children[i]->text));
        Val value = conversions_.convertTo(values[i], types_.fieldType(type, index));
        if (value.own == Own::Borrowed && compilerMutation() != 55) // mutation 55: rule 6
            counting_.retainValue(value);
        fields.push_back({index, value.value});
        given[index] = true;
    }
    for (size_t i = 0; i < info.fields.size(); ++i) {
        if (given[i])
            continue;
        Ty field = types_.fieldType(type, i);
        hir::Value *missing = nullptr;
        if (field.is(TyKind::Optional)) // an omitted opt field is null (DECISIONS.md L-7.2)
            missing = optionals_.optionalNone(field);
        else if (field == Ty::String) // the `code` of an Error literal
            missing = builder_.stringConst("");
        else if (field.is(TyKind::Struct)) // the `stack` of an Error literal
            missing = errors_.newTrail(node);
        else // the `type` of an Error literal: ErrorType.Other
            missing = builder_.constSigned(types_.hirType(field), 0);
        fields.push_back({static_cast<int>(i), missing});
    }
    return {builder_.objNew(types_.hirType(type), fields), Own::Owned, type};
}

Val StructEmitter::emitFieldRead(const SyntaxNode &node) {
    if (state_.constructing != nullptr && node.children[0]->kind == NodeKind::This)
        return constructors_.readConstructorField(node);
    int index = program_.fieldIndices.at(&node);
    Ty type = context_.typeOf(node);
    Val base = expressions_.emitExpression(*node.children[0]);
    context_.locate(node);
    hir::Value *value = builder_.fieldGet(types_.hirType(base.type), base.value, index);
    bool reference = isReferenceTy(type);
    Val result{value, reference ? Own::Borrowed : Own::Plain, type, reference, reference};
    if (base.own == Own::Owned) {
        if (reference && compilerMutation() != 54) { // mutation 54: rule 10 (field) is skipped
            counting_.retainValue(result);
            result.own = Own::Owned;
            result.fromContainer = false;
            result.fromField = false;
        }
        counting_.releaseValue(base);
    }
    return result;
}

// `p.x = v` and `p.x op= v`: rule 4 for fields (read old -> write -> release old).
void StructEmitter::emitFieldAssignment(const SyntaxNode &node) {
    const SyntaxNode &target = *node.children[0];
    if (state_.constructing != nullptr && target.children[0]->kind == NodeKind::This) {
        constructors_.assignConstructorField(node);
        return;
    }
    int index = program_.fieldIndices.at(&target);
    Ty type = context_.typeOf(target);
    std::function<Val(const std::vector<Val> &)> readTarget;
    if (node.text != "=" && expressions_.assignsTarget(*node.children[1], target))
        readTarget = [&](const std::vector<Val> &held) {
            hir::Value *field =
                builder_.fieldGet(types_.hirType(held[0].type), held[0].value, index);
            bool reference = isReferenceTy(type);
            return Val{field, reference ? Own::Borrowed : Own::Plain, type, reference, reference};
        };
    std::vector<Val> operands =
        expressions_.emitOperands({target.children[0], node.children[1]}, readTarget);
    context_.locate(node);
    const Val &base = operands[0];
    hir::Type *structT = types_.hirType(base.type);
    Val value = conversions_.convertTo(operands.back(), type);
    if (node.text != "=") {
        std::string op(node.text.substr(0, node.text.size() - 1));
        Val current = readTarget ? operands[1]
                                 : Val{builder_.fieldGet(structT, base.value, index),
                                       isReferenceTy(type) ? Own::Borrowed : Own::Plain, type};
        Val combined = operators_.applyBinary(op, type, current, value);
        counting_.releaseIfOwned(value);
        counting_.releaseIfOwned(current);
        value = combined;
    }
    if (!isReferenceTy(type)) {
        builder_.fieldSet(structT, base.value, index, value.value);
        counting_.releaseIfOwned(base);
        return;
    }
    if (value.own == Own::Borrowed)
        counting_.retainValue(value); // rule 6
    hir::Instruction *old = builder_.fieldGet(structT, base.value, index);
    if (state_.lockDepth > 0)
        value = lockGuard_.enterProtected(base, {value.value, Own::Owned, type});
    builder_.fieldSet(structT, base.value, index, value.value);
    if (compilerMutation() != 53) // mutation 53: rule 4 (field), the old value leaks
        counting_.releaseValue({old, Own::Owned, type});
    counting_.releaseIfOwned(base);
}

} // namespace saqut::compiler::emit

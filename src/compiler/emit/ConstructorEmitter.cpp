// ConstructorEmitter: see ConstructorEmitter.h.
#include "compiler/emit/ConstructorEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/OperatorEmitter.h"
#include "compiler/emit/ParameterEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// One local per field (placeholders until assigned), then the base part and the defaults unless
// the body starts with `super(...)` (they run right after it then).
void ConstructorEmitter::beginConstructorBody(Ty classType, bool explicitSuper) {
    const StructInfo &type = *classType.structInfo();
    state_.constructing = &type;
    state_.constructingType = classType;
    state_.fieldLocals.clear();
    state_.fieldWritten.assign(type.fields.size(), false);
    state_.topLevelAssignments.clear();
    if (state_.info != nullptr && state_.info->node != nullptr)
        for (const SyntaxNode *statement : state_.info->node->children[2]->children)
            if (statement->kind == NodeKind::Assignment)
                state_.topLevelAssignments.insert(statement);
    for (size_t i = 0; i < type.fields.size(); ++i) {
        Ty field = types_.fieldType(classType, i);
        hir::Var *local = locals_.declareLocal(field, "this." + type.fields[i].name);
        builder_.markVariableArtificial(local);
        locals_.keepReference(local, field);
        state_.fieldLocals.push_back(local);
    }
    const StructInfo *base = type.classInfo->base;
    if (explicitSuper)
        return;
    if (base != nullptr)
        storeBaseFields(
            builder_.call(functions_.classInit(Ty::structOf(const_cast<StructInfo *>(base))), {}),
            *base);
    emitFieldDefaults(type);
}

// The base init's result moves field by field into the locals (it is not released: emptied).
void ConstructorEmitter::storeBaseFields(hir::Value *fields, const StructInfo &base) {
    hir::Type *structT = types_.fieldsStruct(Ty::structOf(const_cast<StructInfo *>(&base)))->type;
    for (size_t i = 0; i < base.fields.size(); ++i) {
        Ty type = base.fields[i].type;
        Val value{builder_.fieldGet(structT, fields, static_cast<int>(i)),
                  isReferenceTy(type) ? Own::Owned : Own::Plain, type};
        locals_.storeIntoVariable(state_.fieldLocals[i], value, true);
        state_.fieldWritten[i] = true;
    }
}

void ConstructorEmitter::emitFieldDefaults(const StructInfo &type) {
    const ClassInfo &details = *type.classInfo;
    for (size_t i = 0; i < type.fields.size(); ++i) {
        const SyntaxNode *value = details.fieldDefaults[i];
        if (value == nullptr || details.fieldOwner[i] != &type)
            continue;
        Val result = conversions_.convertTo(expressions_.emitExpression(*value),
                                            types_.fieldType(state_.constructingType, i));
        locals_.storeIntoVariable(state_.fieldLocals[i], result, true);
        state_.fieldWritten[i] = true;
    }
}

// The end of a constructor (or `return;` in it): the locals become the result struct.
void ConstructorEmitter::emitConstructorReturn() {
    const StructInfo &type = *state_.constructing;
    std::vector<hir::FieldValue> fields;
    for (size_t i = 0; i < type.fields.size(); ++i) {
        Val value = scopes_.readBinding(
            {state_.fieldLocals[i], types_.fieldType(state_.constructingType, i)});
        if (compilerMutation() != 90) // mutation 90: the result borrows from the dying locals
            value = counting_.makeOwned(value);
        fields.push_back({static_cast<int>(i), value.value});
    }
    hir::Instruction *result =
        builder_.structNew(types_.fieldsStruct(state_.constructingType)->type, fields);
    parameters_.releaseUnmovedParameters();
    scopes_.releaseScopes(0);
    builder_.ret(result);
    state_.terminated = true;
}

bool ConstructorEmitter::startsWithSuper(const FunctionInfo &constructor) {
    const SyntaxNode &body = *constructor.node->children[2];
    if (body.children.empty() || body.children[0]->kind != NodeKind::ExpressionStatement)
        return false;
    const SyntaxNode &expression = *body.children[0]->children[0];
    return expression.kind == NodeKind::Call && expression.children[0]->kind == NodeKind::Super;
}

// Inside a constructor `this.f` is the field's local (the object does not exist yet).
Val ConstructorEmitter::readConstructorField(const SyntaxNode &node) {
    int index = program_.fieldIndices.at(&node);
    return scopes_.readBinding(
        {state_.fieldLocals[index], types_.fieldType(state_.constructingType, index)});
}

void ConstructorEmitter::assignConstructorField(const SyntaxNode &node) {
    const SyntaxNode &target = *node.children[0];
    int index = program_.fieldIndices.at(&target);
    Ty type = types_.fieldType(state_.constructingType, index);
    hir::Var *local = state_.fieldLocals[index];
    Val current{};
    Val value;
    if (node.text != "=" && expressions_.assignsTarget(*node.children[1], target))
        std::tie(current, value) = expressions_.emitAfterTarget(
            [&] { return scopes_.readBinding({local, type}); }, *node.children[1]);
    else
        value = expressions_.emitExpression(*node.children[1]);
    value = conversions_.convertTo(value, type);
    context_.locate(node);
    if (node.text != "=") {
        std::string op(node.text.substr(0, node.text.size() - 1));
        if (current.value == nullptr)
            current = scopes_.readBinding({local, type});
        Val combined = operators_.applyBinary(op, type, current, value);
        counting_.releaseIfOwned(value);
        counting_.releaseIfOwned(current);
        value = combined;
    }
    // K-111: the first store of a field nothing has written yet, at the body's top level, finds
    // only the placeholder: it is a declaration (no old value to release).
    bool first = node.text == "=" && !state_.fieldWritten[index] &&
                 state_.topLevelAssignments.count(&node) != 0;
    state_.fieldWritten[index] = true;
    locals_.storeIntoVariable(local, value, first);
}

} // namespace saqut::compiler::emit

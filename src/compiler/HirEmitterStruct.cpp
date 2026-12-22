// HIR generation: structs (#315, DECISIONS.md L-7.1-7.4). A struct is an RC `obj`; a literal is
// `obj_new` (+1, every field value moves in: a borrowed one is retained first, rule 6). A field
// read is borrowed from its struct (`field_get`): rules 1 and 2 retain it around calls, rule 10
// before an owned temporary struct dies. A field write releases the old value after the new one
// is stored (rule 4).
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

HirEmitter::Val HirEmitter::emitStructLiteral(const SyntaxNode &node) {
    Ty type = typeOf(node);
    const StructInfo &info = *type.structInfo();
    std::vector<const SyntaxNode *> valueNodes;
    for (const SyntaxNode *initializer : node.children)
        valueNodes.push_back(initializer->children[0]);
    std::vector<Val> values = emitOperands(valueNodes); // in source order
    locate(node);
    std::vector<hir::FieldValue> fields;
    std::vector<bool> given(info.fields.size(), false);
    for (size_t i = 0; i < values.size(); ++i) {
        int index = info.fieldIndex(std::string(node.children[i]->text));
        Val value = convertTo(values[i], fieldType(type, index));
        if (value.own == Own::Borrowed && compilerMutation() != 55) // mutation 55: rule 6
            retainValue(value);
        fields.push_back({index, value.value});
        given[index] = true;
    }
    for (size_t i = 0; i < info.fields.size(); ++i)
        if (!given[i]) // an omitted opt field is null (DECISIONS.md L-7.2)
            fields.push_back({static_cast<int>(i), optionalNone(fieldType(type, i))});
    return {builder_.objNew(hirType(type), fields), Own::Owned, type};
}

HirEmitter::Val HirEmitter::emitFieldRead(const SyntaxNode &node) {
    if (state_.constructing != nullptr && node.children[0]->kind == NodeKind::This)
        return readConstructorField(node);
    int index = program_.fieldIndices.at(&node);
    Ty type = typeOf(node);
    Val base = emitExpression(*node.children[0]);
    locate(node);
    hir::Value *value = builder_.fieldGet(hirType(base.type), base.value, index);
    bool reference = isReferenceTy(type);
    Val result{value, reference ? Own::Borrowed : Own::Plain, type, reference, reference};
    if (base.own == Own::Owned) {
        if (reference && compilerMutation() != 54) { // mutation 54: rule 10 (field) is skipped
            retainValue(result);
            result.own = Own::Owned;
            result.fromContainer = false;
            result.fromField = false;
        }
        releaseValue(base);
    }
    return result;
}

// `p.x = v` and `p.x op= v`: rule 4 for fields (read old -> write -> release old).
void HirEmitter::emitFieldAssignment(const SyntaxNode &node) {
    const SyntaxNode &target = *node.children[0];
    if (state_.constructing != nullptr && target.children[0]->kind == NodeKind::This) {
        assignConstructorField(node);
        return;
    }
    int index = program_.fieldIndices.at(&target);
    Ty type = typeOf(target);
    std::vector<Val> operands = emitOperands({target.children[0], node.children[1]});
    locate(node);
    const Val &base = operands[0];
    hir::Type *structT = hirType(base.type);
    Val value = convertTo(operands[1], type);
    if (node.text != "=") {
        std::string op(node.text.substr(0, node.text.size() - 1));
        Val current{builder_.fieldGet(structT, base.value, index),
                    isReferenceTy(type) ? Own::Borrowed : Own::Plain, type};
        Val combined = applyBinary(op, type, current, value);
        releaseIfOwned(value);
        value = combined;
    }
    if (!isReferenceTy(type)) {
        builder_.fieldSet(structT, base.value, index, value.value);
        releaseIfOwned(base);
        return;
    }
    if (value.own == Own::Borrowed)
        retainValue(value); // rule 6
    hir::Instruction *old = builder_.fieldGet(structT, base.value, index);
    if (state_.lockDepth > 0)
        value = enterProtected(base, {value.value, Own::Owned, type});
    builder_.fieldSet(structT, base.value, index, value.value);
    if (compilerMutation() != 53) // mutation 53: rule 4 (field), the old value leaks
        releaseValue({old, Own::Owned, type});
    releaseIfOwned(base);
}

} // namespace saqut::compiler

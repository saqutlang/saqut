// HIR generation: using classes (DECISIONS.md L-7.5-7.9). A method call is direct when the
// method is not virtual; a virtual one goes through the receiver's own function table
// (call_table), an interface call through anyobj<I>. A subclass where its base is expected is the
// same reference seen as the base (obj_view); a class where an interface is expected becomes
// anyobj<I> (anyobj_from). Neither changes a count: the value keeps its ownership.
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

HirEmitter::Val HirEmitter::emitThis(const SyntaxNode &node) {
    return {thisValue(concrete(typeOf(node))), Own::Borrowed, typeOf(node)};
}

// A class value seen as a base class or an interface it implements.
HirEmitter::Val HirEmitter::upcast(Val value, Ty target) {
    if (isInterface(target)) {
        hir::FnTable *table = methodTable(*target.structInfo());
        value.value = builder_.anyObjectFrom(table, value.value);
    } else {
        value.value = builder_.objView(hirType(target), value.value);
    }
    value.type = target;
    return value;
}

// `x.m(...)` on a class or an interface.
HirEmitter::Val HirEmitter::emitClassMethodCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    const MethodInfo &method = *program_.methodCalls.at(&callee);
    FunctionInfo &function = *method.function;
    std::vector<const SyntaxNode *> nodes{callee.children[0]};
    nodes.insert(nodes.end(), node.children.begin() + 1, node.children.end());
    std::vector<Val> operands = emitOperands(nodes);
    // a generic class's method sees the receiver's type arguments (generic classes have no base)
    Ty ownerType = operands[0].type.structInfo() == method.owner ? operands[0].type
                                                                 : Ty::structOf(method.owner);
    TypeBindings bindings = bindingsOf(ownerType);
    bool send = program_.sendCalls.count(&node) != 0;
    if (send) { // before anything else takes a reference: the sender must hold the only one
        locate(node);
        holdOperand(*nodes[0], operands[0]);
        holdOperand(*nodes[1], operands[1]);
        releaseDeadLocals(node, {nodes[1]});
        locate(node);
        if (isShareTransfer(*nodes[1]))
            emitTransferCheck(*nodes[1], operands[1]);
    }
    const Val moved = send ? operands[1] : Val{};
    for (size_t i = 0; i < operands.size(); ++i) {
        // rule 1: a receiver or argument read out of a container lives through the call
        operands[i] = retainIfFromContainer(operands[i], 40, 58);
        if (i > 0)
            operands[i] = convertTo(operands[i], substitute(function.parameters[i - 1], bindings));
    }
    locate(node);
    if (send && isReferenceSlot(concrete(operands[0].type).parameters()[0]) &&
        compilerMutation() != 227) // mutation 227: the sender lets go after the value is visible
        return emitSend(*nodes[1], operands[0], moved, operands[1]);
    if (send && !isShareTransfer(*nodes[1]))
        emitTransferCheck(*nodes[1], moved);
    Val receiver = operands[0];
    std::vector<hir::Value *> arguments;
    for (size_t i = 1; i < operands.size(); ++i)
        arguments.push_back(operands[i].value);
    Ty returnType = typeOf(node);
    hir::Type *returnT = hirType(returnType);
    hir::Instruction *call = nullptr;
    bool dispatch = method.isVirtual && compilerMutation() != 91; // mutation 91: always direct
    if (isInterface(receiver.type) || (dispatch && !isInterface(Ty::structOf(method.owner)))) {
        hir::FnTable *table = methodTable(*method.slotOwner);
        call = builder_.callTable(returnT, table, method.slot, receiver.value, arguments);
    } else {
        Val self = receiver;
        if (receiver.type != ownerType)
            self = upcast(receiver, ownerType);
        std::vector<hir::Value *> values{self.value};
        values.insert(values.end(), arguments.begin(), arguments.end());
        call = builder_.call(methodFunction(function, ownerType), values);
    }
    if (compilerMutation() != 8)
        for (const Val &operand : operands)
            releaseIfOwned(operand);
    if (send)
        emptyMovedLocal(*nodes[1]);
    return {call, isReferenceTy(returnType) ? Own::Owned : Own::Plain, returnType};
}

// Inside a constructor `this.f` is the field's local (the object does not exist yet).
HirEmitter::Val HirEmitter::readConstructorField(const SyntaxNode &node) {
    int index = program_.fieldIndices.at(&node);
    return readBinding({state_.fieldLocals[index], fieldType(state_.constructingType, index)});
}

void HirEmitter::assignConstructorField(const SyntaxNode &node) {
    const SyntaxNode &target = *node.children[0];
    int index = program_.fieldIndices.at(&target);
    Ty type = fieldType(state_.constructingType, index);
    hir::Var *local = state_.fieldLocals[index];
    Val value = convertTo(emitExpression(*node.children[1]), type);
    locate(node);
    if (node.text != "=") {
        std::string op(node.text.substr(0, node.text.size() - 1));
        Val current = readBinding({local, type});
        Val combined = applyBinary(op, type, current, value);
        releaseIfOwned(value);
        value = combined;
    }
    // K-111: the first store of a field nothing has written yet, at the body's top level, finds
    // only the placeholder: it is a declaration (no old value to release).
    bool first =
        node.text == "=" && !state_.fieldWritten[index] && state_.topLevelAssignments.count(&node) != 0;
    state_.fieldWritten[index] = true;
    storeIntoVariable(local, value, first);
}

} // namespace saqut::compiler

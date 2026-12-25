// ObjectEmitter: see ObjectEmitter.h.
#include "compiler/emit/ObjectEmitter.h"
#include "compiler/check/TypeResolver.h"
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/ConstructorEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/HandleEmitter.h"
#include "compiler/emit/LockEmitter.h"
#include "compiler/emit/ParameterEmitter.h"
#include "compiler/emit/TransferEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

Val ObjectEmitter::emitSuperCall(const SyntaxNode &node) {
    StructInfo &base = *program_.constructorCalls.at(&node);
    std::vector<Val> arguments = initArguments(node, Ty::structOf(&base));
    context_.locate(node);
    hir::Function *init = functions_.classInit(Ty::structOf(&base));
    hir::Instruction *fields = builder_.call(init, valuesOf(arguments));
    parameters_.releaseArgumentsAfterInit(init, arguments);
    constructors_.storeBaseFields(fields, base);
    constructors_.emitFieldDefaults(*state_.constructing);
    return {nullptr, Own::Plain, Ty::Void};
}

// The arguments of `new C(...)` / `super(...)`, converted to the constructor's parameters.
std::vector<Val> ObjectEmitter::initArguments(const SyntaxNode &node, Ty classType) {
    std::vector<const SyntaxNode *> nodes(node.children.begin() + 1, node.children.end());
    std::vector<Val> arguments = expressions_.emitOperands(nodes);
    const FunctionInfo *constructor = classType.structInfo()->classInfo->constructor;
    const hir::Function *init = functions_.classInit(classType);
    for (size_t i = 0; i < arguments.size(); ++i) {
        bool owned = init->params[i]->owned;
        if (!owned)
            arguments[i] = counting_.retainIfFromContainer(arguments[i], 40, 58); // rule 1
        arguments[i] = conversions_.convertTo(
            arguments[i], substitute(constructor->parameters[i], bindingsOf(classType)));
        // K-111: an owned parameter takes a +1. A fresh +1 temporary goes in as it is; anything
        // else (local, field, borrowed element) is retained right before the call.
        if (owned && arguments[i].own == Own::Borrowed && isReferenceTy(arguments[i].type) &&
            compilerMutation() !=
                168) { // mutation 168: a borrowed argument is handed over without its +1
            counting_.retainValue(arguments[i]);
            arguments[i].own = Own::Owned;
            arguments[i].fromContainer = false;
            arguments[i].fromField = false;
        }
    }
    return arguments;
}

std::vector<hir::Value *> ObjectEmitter::valuesOf(const std::vector<Val> &values) {
    std::vector<hir::Value *> result;
    for (const Val &value : values)
        result.push_back(value.value);
    return result;
}

// `new C(...)`: the init function's struct, moved field by field into one obj_new (+1).
Val ObjectEmitter::emitNew(const SyntaxNode &node) {
    Ty classType = context_.typeOf(node);
    const StructInfo &type = *classType.structInfo();
    // the value of `mutex<T>(v)` is not a constructor argument: it is stored once the object exists
    std::vector<Val> arguments =
        node.text == "mutex" ? std::vector<Val>{} : initArguments(node, classType);
    context_.locate(node);
    if (isChannelTy(classType))
        arguments[0] = transfers_.checkedCapacity(node, arguments[0]);
    if (isHandleTy(classType)) { // a runtime object, not an obj of the program's heap
        Val handle = handles_.emitNewHandle(classType, arguments);
        for (const Val &argument : arguments)
            counting_.releaseIfOwned(argument);
        if (node.text == "mutex")
            locks_.storeInNewMutex(node, handle);
        return handle;
    }
    hir::Function *init = functions_.classInit(classType);
    hir::Instruction *fields = builder_.call(init, valuesOf(arguments));
    if (compilerMutation() != 8)
        parameters_.releaseArgumentsAfterInit(init, arguments);
    hir::Type *structT = types_.fieldsStruct(classType)->type;
    std::vector<hir::FieldValue> values;
    for (size_t i = 0; i < type.fields.size(); ++i)
        values.push_back(
            {static_cast<int>(i), builder_.fieldGet(structT, fields, static_cast<int>(i))});
    Val object{builder_.objNew(types_.hirType(classType), values), Own::Owned, classType};
    return object;
}

Val ObjectEmitter::emitThis(const SyntaxNode &node) {
    return {cells_.thisValue(context_.concrete(context_.typeOf(node))), Own::Borrowed,
            context_.typeOf(node)};
}

// `x.m(...)` on a class or an interface.
Val ObjectEmitter::emitClassMethodCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    const MethodInfo &method = *program_.methodCalls.at(&callee);
    FunctionInfo &function = *method.function;
    std::vector<const SyntaxNode *> nodes{callee.children[0]};
    nodes.insert(nodes.end(), node.children.begin() + 1, node.children.end());
    std::vector<Val> operands = expressions_.emitOperands(nodes);
    // a generic class's method sees the receiver's type arguments (generic classes have no base)
    Ty ownerType = operands[0].type.structInfo() == method.owner ? operands[0].type
                                                                 : Ty::structOf(method.owner);
    TypeBindings bindings = bindingsOf(ownerType);
    bool send = program_.sendCalls.count(&node) != 0;
    if (send) { // before anything else takes a reference: the sender must hold the only one
        context_.locate(node);
        transfers_.holdOperand(*nodes[0], operands[0]);
        transfers_.holdOperand(*nodes[1], operands[1]);
        transfers_.releaseDeadLocals(node, {nodes[1]});
        context_.locate(node);
        if (transfers_.isShareTransfer(*nodes[1]))
            transfers_.emitTransferCheck(*nodes[1], operands[1]);
    }
    const Val moved = send ? operands[1] : Val{};
    for (size_t i = 0; i < operands.size(); ++i) {
        // rule 1: a receiver or argument read out of a container lives through the call
        operands[i] = counting_.retainIfFromContainer(operands[i], 40, 58);
        if (i > 0)
            operands[i] = conversions_.convertTo(operands[i],
                                                 substitute(function.parameters[i - 1], bindings));
    }
    context_.locate(node);
    if (send && handles_.isReferenceSlot(context_.concrete(operands[0].type).parameters()[0]) &&
        compilerMutation() != 227) // mutation 227: the sender lets go after the value is visible
        return transfers_.emitSend(*nodes[1], operands[0], moved, operands[1]);
    if (send && !transfers_.isShareTransfer(*nodes[1]))
        transfers_.emitTransferCheck(*nodes[1], moved);
    Val receiver = operands[0];
    std::vector<hir::Value *> arguments;
    for (size_t i = 1; i < operands.size(); ++i)
        arguments.push_back(operands[i].value);
    if (callSites_.needsSite(function)) // the std method reports its panics at this call
        for (hir::Value *site : callSites_.siteArguments(node))
            arguments.push_back(site);
    Ty returnType = context_.typeOf(node);
    hir::Type *returnT = types_.hirType(returnType);
    hir::Instruction *call = dispatchCall(method, returnT, receiver, ownerType, arguments);
    if (compilerMutation() != 8)
        for (const Val &operand : operands)
            counting_.releaseIfOwned(operand);
    if (send)
        transfers_.emptyMovedLocal(*nodes[1]);
    return {call, isReferenceTy(returnType) ? Own::Owned : Own::Plain, returnType};
}

Val ObjectEmitter::emitWalkerCall(const MethodInfo &method, const Val &receiver) {
    Ty receiverType = context_.concrete(receiver.type);
    Ty ownerType =
        receiverType.structInfo() == method.owner ? receiverType : Ty::structOf(method.owner);
    Ty returnType =
        context_.concrete(substitute(method.function->returnType, bindingsOf(ownerType)));
    Val self{receiver.value, receiver.own, receiverType};
    hir::Instruction *call = dispatchCall(method, types_.hirType(returnType), self, ownerType, {});
    counting_.releaseIfOwned(self);
    return {call, isReferenceTy(returnType) ? Own::Owned : Own::Plain, returnType};
}

Val ObjectEmitter::emitToString(Ty type, const Val &receiver) {
    const MethodInfo &method = *TypeResolver::findMethod(type.structInfo(), "toString");
    Ty ownerType = type.structInfo() == method.owner ? type : Ty::structOf(method.owner);
    hir::Instruction *call =
        dispatchCall(method, types_.hirType(Ty::String), receiver, ownerType, {});
    return {call, Own::Owned, Ty::String};
}

// Through the table for a virtual or interface method, directly otherwise.
hir::Instruction *ObjectEmitter::dispatchCall(const MethodInfo &method, hir::Type *returnT,
                                              const Val &receiver, Ty ownerType,
                                              const std::vector<hir::Value *> &arguments) {
    FunctionInfo &function = *method.function;
    hir::Instruction *call = nullptr;
    bool dispatch = method.isVirtual && compilerMutation() != 91; // mutation 91: always direct
    if (isInterface(receiver.type) || (dispatch && !isInterface(Ty::structOf(method.owner)))) {
        hir::FnTable *table = types_.methodTable(*method.slotOwner);
        call = builder_.callTable(returnT, table, method.slot, receiver.value, arguments);
    } else {
        Val self = receiver;
        if (receiver.type != ownerType)
            self = conversions_.upcast(receiver, ownerType);
        std::vector<hir::Value *> values{self.value};
        values.insert(values.end(), arguments.begin(), arguments.end());
        call = builder_.call(functions_.methodFunction(function, ownerType), values);
    }
    return call;
}

} // namespace saqut::compiler::emit

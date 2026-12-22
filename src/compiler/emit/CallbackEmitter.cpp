// CallbackEmitter: see CallbackEmitter.h.
#include "compiler/emit/CallbackEmitter.h"
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

void CallbackEmitter::emitCallback(const SyntaxNode &node) {
    const TypedProgram::Callback &callback = program_.callbacks.at(&node);
    FunctionInfo &lambda = *callback.lambda;
    Ty channelType = context_.concrete(context_.typeOf(*node.children[0]->children[0]));
    Val channel = expressions_.emitExpression(*node.children[0]->children[0]);
    context_.locate(node);
    std::vector<std::pair<std::string, Ty>> fields{{"channel", channelType}};
    std::vector<Val> values{channel};
    for (const auto &capture : lambda.captures) {
        const Binding &binding = *scopes_.findBinding(capture.name);
        Ty cell = types_.syntheticStruct({{"value", slotTypeOf(binding.type)}});
        fields.push_back({capture.name, cell});
        // the box owns a reference of its own, taken below
        values.push_back({cells_.cellObject(binding), Own::Borrowed, cell});
    }
    if (lambda.thisType != Ty::Error) {
        Ty self = context_.concrete(lambda.thisType);
        fields.push_back({"this", self});
        values.push_back({cells_.thisValue(self), Own::Borrowed, self});
    }

    CallbackLoop loop;
    loop.box = types_.syntheticStruct(fields);
    loop.channel = channelType;
    loop.bindings = state_.bindings;
    std::vector<hir::FieldValue> stored;
    for (size_t i = 0; i < values.size(); ++i) {
        if (values[i].own != Own::Owned) // the box owns a reference of its own
            counting_.retainValue(values[i]);
        stored.push_back({static_cast<int>(i), values[i].value});
    }
    hir::Type *boxT = types_.hirType(loop.box);
    hir::Value *box = builder_.objNew(boxT, stored);

    std::string number = std::to_string(++counter_);
    hir::Type *longT = types_.hirType(Ty::Long);
    loop.body =
        builder_.declareFunction("sqt.callback." + number, builder_.voidType(),
                                 {boxT, types_.hirType(context_.concrete(lambda.parameters[0]))},
                                 {"box", lambda.parameterNames[0]});
    builder_.setFunctionDebugName(loop.body, "onMessage");
    loop.function = builder_.declareFunction("sqt.callback.loop." + number, builder_.voidType(),
                                             {longT}, {"argument"});
    builder_.setFunctionDebugName(loop.function, "onMessage loop");
    loop.receive = functions_.methodFunction(*callback.receive, channelType);
    PendingBody body{&lambda, loop.body, state_.bindings};
    body.callbackBox = loop.box;
    functions_.enqueue(body);
    builder_.callRuntime(longT, "rt_callback_with",
                         {builder_.functionReference(loop.function), builder_.refBits(boxT, box)});
    callbackLoops_.push_back(loop);
}

void CallbackEmitter::bindCallbackCaptures(const FunctionInfo &info, Ty box,
                                           hir::Value *environment) {
    for (size_t i = 0; i < info.captures.size(); ++i) {
        const std::string &name = info.captures[i].name;
        Ty cell = types_.fieldType(box, i + 1);
        Ty type = context_.concrete(info.captures[i].type);
        hir::Value *object =
            builder_.fieldGet(types_.hirType(box), environment, static_cast<int>(i + 1));
        hir::Var *variable = locals_.declareLocal(cell, name);
        locals_.storeIntoVariable(variable, {object, Own::Borrowed, cell}, true);
        locals_.keepReference(variable, cell);
        state_.scopes.back().names[name] = {variable, type, -1, true};
    }
    if (info.thisType == Ty::Error)
        return;
    Ty self = context_.concrete(info.thisType);
    hir::Value *object = builder_.fieldGet(types_.hirType(box), environment,
                                           static_cast<int>(info.captures.size() + 1));
    hir::Var *variable = locals_.declareLocal(self, "self");
    locals_.storeIntoVariable(variable, {object, Own::Borrowed, self}, true);
    locals_.keepReference(variable, self);
    state_.selfSlot = variable;
}

// `loop(box)`: receive until the channel is closed and drained, one call of the body per value.
void CallbackEmitter::emitCallbackLoops() {
    for (const CallbackLoop &loop : callbackLoops_) {
        state_ = {};
        state_.bindings = loop.bindings;
        Ty element = loop.channel.parameters()[0];
        Ty optional = Ty::optionalOf(element);
        builder_.beginFunction(loop.function);
        builder_.clearCurrentLocation();
        scopes_.pushScope();
        hir::Type *boxT = types_.hirType(loop.box);
        hir::Value *box = builder_.bitsRef(boxT, loop.function->params[0].get());
        hir::Var *held = locals_.declareLocal(loop.box, "callback.box");
        locals_.storeIntoVariable(held, {box, Own::Owned, loop.box}, true);
        locals_.keepReference(held, loop.box);
        hir::Var *next = locals_.declareLocal(optional, "callback.next");
        locals_.keepReference(next, optional);
        hir::Block *condition = builder_.declareBlock(context_.uniqueName("callback.cond"));
        hir::Block *body = builder_.declareBlock(context_.uniqueName("callback.body"));
        hir::Block *end = builder_.declareBlock(context_.uniqueName("callback.end"));
        builder_.br(condition);
        flow_.startBlock(condition);
        Val object = scopes_.readBinding({held, loop.box});
        hir::Value *channel = builder_.fieldGet(boxT, object.value, 0);
        hir::Value *received = builder_.call(loop.receive, {channel});
        locals_.storeIntoVariable(
            next, {received, isReferenceTy(optional) ? Own::Owned : Own::Plain, optional}, false);
        builder_.condBr(optionals_.optionalHas(optional, next), body, end);
        flow_.startBlock(body);
        object = scopes_.readBinding({held, loop.box});
        hir::Value *item = nullptr;
        if (isReferenceTy(element)) { // the body takes over the loop's reference (K-125/4)
            hir::Var *taken = counting_.aliasOf(optional, next, "received");
            builder_.assignTo(
                builder_.copy(types_.hirType(optional), optionals_.optionalNone(optional)), next);
            item = optionals_.optionalGet(optional, taken);
        } else {
            item = optionals_.optionalGet(optional, next);
        }
        builder_.call(loop.body, {object.value, item});
        flow_.emitSafepoint();
        builder_.br(condition);
        flow_.startBlock(end);
        scopes_.popScope();
        builder_.retVoid();
        roots_.instrument(loop.function);
        builder_.endFunction();
    }
}

} // namespace saqut::compiler::emit

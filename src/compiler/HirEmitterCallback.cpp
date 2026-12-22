// `ch.onMessage(void(v : T) { ... })` (DECISIONS.md K-120/2, 11, K-121/7). The captured locals of
// the registering function live in heap cells (objects with one field). The lambda body is a
// function `(box, value)`; a loop on a callback thread receives from the channel and calls it. The
// runtime runs that thread only while the registering thread is idle (runtime/callback.cpp).
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using frontend::SyntaxNode;

// A struct the program does not name: a cell, or the box handed to the callback thread.
Ty HirEmitter::syntheticStruct(const std::vector<std::pair<std::string, Ty>> &fields) {
    std::vector<const void *> key;
    for (const auto &field : fields)
        key.push_back(field.second.data());
    auto found = cellTypes_.find(key);
    if (found != cellTypes_.end())
        return found->second;
    auto info = std::make_unique<StructInfo>();
    info->name = "cell." + std::to_string(cellTypes_.size() + 1);
    for (const auto &field : fields)
        info->fields.push_back({field.first, field.second});
    Ty type = Ty::structOf(info.get());
    syntheticStructs_.push_back(std::move(info));
    cellTypes_.emplace(std::move(key), type);
    return type;
}

// The cell takes a reference of its own; the variable that holds the cell is released by the scope.
HirEmitter::Binding HirEmitter::makeCell(Ty type, const Val &value, const std::string &name) {
    Ty cell = syntheticStruct({{"value", type}});
    if (isReferenceTy(type) && value.own != Own::Owned)
        retainValue(value);
    hir::Type *cellT = hirType(cell);
    hir::Value *object = builder_.objNew(cellT, {{0, value.value}});
    hir::Var *variable = declareLocal(cell, name);
    storeIntoVariable(variable, {object, Own::Owned, cell}, true);
    keepReference(variable, cell);
    return {variable, type, -1, true};
}

// The value is retained: a callback may replace it while an expression still uses it (the thread is
// idle inside a `receive` in the middle of that expression).
HirEmitter::Val HirEmitter::readCell(const Binding &binding) {
    Ty cell = syntheticStruct({{"value", binding.type}});
    Val object = readBinding({binding.value, cell});
    hir::Value *value = builder_.fieldGet(hirType(cell), object.value, 0);
    if (!isReferenceTy(binding.type))
        return {value, Own::Plain, binding.type};
    retainValue({value, Own::Borrowed, binding.type});
    return {value, Own::Owned, binding.type};
}

void HirEmitter::storeIntoCell(const Binding &binding, Val value) {
    Ty cell = syntheticStruct({{"value", binding.type}});
    if (isReferenceTy(binding.type) && value.own != Own::Owned)
        retainValue(value);
    Val object = readBinding({binding.value, cell});
    hir::Type *cellT = hirType(cell);
    if (!isReferenceTy(binding.type)) {
        builder_.fieldSet(cellT, object.value, 0, value.value);
        return;
    }
    hir::Instruction *old = builder_.fieldGet(cellT, object.value, 0);
    builder_.fieldSet(cellT, object.value, 0, value.value);
    releaseValue({old, Own::Owned, binding.type});
}

void HirEmitter::emitCallback(const SyntaxNode &node) {
    const TypedProgram::Callback &callback = program_.callbacks.at(&node);
    FunctionInfo &lambda = *callback.lambda;
    Ty channelType = concrete(typeOf(*node.children[0]->children[0]));
    Val channel = emitExpression(*node.children[0]->children[0]);
    locate(node);
    std::vector<std::pair<std::string, Ty>> fields{{"channel", channelType}};
    std::vector<Val> values{channel};
    for (const auto &capture : lambda.captures) {
        const Binding &binding = *findBinding(capture.name);
        Ty cell = syntheticStruct({{"value", binding.type}});
        fields.push_back({capture.name, cell});
        values.push_back(readBinding({binding.value, cell}));
    }
    CallbackLoop loop;
    loop.box = syntheticStruct(fields);
    loop.channel = channelType;
    loop.bindings = bindings_;
    std::vector<hir::FieldValue> stored;
    for (size_t i = 0; i < values.size(); ++i) {
        if (values[i].own != Own::Owned) // the box owns a reference of its own
            retainValue(values[i]);
        stored.push_back({static_cast<int>(i), values[i].value});
    }
    hir::Type *boxT = hirType(loop.box);
    hir::Value *box = builder_.objNew(boxT, stored);

    std::string number = std::to_string(++counter_);
    hir::Type *longT = hirType(Ty::Long);
    loop.body = builder_.declareFunction("sqt.callback." + number, builder_.voidType(),
                                         {boxT, hirType(concrete(lambda.parameters[0]))},
                                         {"box", lambda.parameterNames[0]});
    builder_.setFunctionDebugName(loop.body, "onMessage");
    loop.function = builder_.declareFunction("sqt.callback.loop." + number, builder_.voidType(),
                                             {longT}, {"argument"});
    builder_.setFunctionDebugName(loop.function, "onMessage loop");
    loop.receive = methodFunction(*callback.receive, channelType);
    PendingBody body{&lambda, loop.body, bindings_};
    body.callbackBox = loop.box;
    pending_.push_back(body);
    builder_.callRuntime(longT, "rt_callback_with",
                         {builder_.functionReference(loop.function), builder_.refBits(boxT, box)});
    callbackLoops_.push_back(loop);
}

void HirEmitter::bindCallbackCaptures(const FunctionInfo &info, Ty box, hir::Value *environment) {
    for (size_t i = 0; i < info.captures.size(); ++i) {
        const std::string &name = info.captures[i].name;
        Ty cell = fieldType(box, i + 1);
        Ty type = fieldType(cell, 0);
        hir::Value *object = builder_.fieldGet(hirType(box), environment, static_cast<int>(i + 1));
        hir::Var *variable = declareLocal(cell, name);
        storeIntoVariable(variable, {object, Own::Borrowed, cell}, true);
        keepReference(variable, cell);
        scopes_.back().names[name] = {variable, type, -1, true};
    }
}

// `loop(box)`: receive until the channel is closed and drained, one call of the body per value.
void HirEmitter::emitCallbackLoops() {
    for (const CallbackLoop &loop : callbackLoops_) {
        bindings_ = loop.bindings;
        Ty element = loop.channel.parameters()[0];
        Ty optional = Ty::optionalOf(element);
        scopes_.clear();
        loops_.clear();
        terminated_ = false;
        info_ = nullptr;
        builder_.beginFunction(loop.function);
        builder_.clearCurrentLocation();
        pushScope();
        hir::Type *boxT = hirType(loop.box);
        hir::Value *box = builder_.bitsRef(boxT, loop.function->params[0].get());
        hir::Var *held = declareLocal(loop.box, "callback.box");
        storeIntoVariable(held, {box, Own::Owned, loop.box}, true);
        keepReference(held, loop.box);
        hir::Var *next = declareLocal(optional, "callback.next");
        keepReference(next, optional);
        hir::Block *condition = builder_.declareBlock(uniqueName("callback.cond"));
        hir::Block *body = builder_.declareBlock(uniqueName("callback.body"));
        hir::Block *end = builder_.declareBlock(uniqueName("callback.end"));
        builder_.br(condition);
        startBlock(condition);
        Val object = readBinding({held, loop.box});
        hir::Value *channel = builder_.fieldGet(boxT, object.value, 0);
        hir::Value *received = builder_.call(loop.receive, {channel});
        storeIntoVariable(
            next, {received, isReferenceTy(optional) ? Own::Owned : Own::Plain, optional}, false);
        builder_.condBr(optionalHas(optional, next), body, end);
        startBlock(body);
        object = readBinding({held, loop.box});
        builder_.call(loop.body, {object.value, optionalGet(optional, next)});
        emitSafepoint();
        builder_.br(condition);
        startBlock(end);
        popScope();
        builder_.retVoid();
        builder_.endFunction();
    }
}

} // namespace saqut::compiler

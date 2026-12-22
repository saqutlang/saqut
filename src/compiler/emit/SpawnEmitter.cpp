// SpawnEmitter: see SpawnEmitter.h.
#include "compiler/emit/SpawnEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/TransferEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

void SpawnEmitter::emitSpawn(const SyntaxNode &node) {
    const SyntaxNode &call = *node.children[0];
    FunctionInfo &target = *program_.spawns.at(&call);
    TypeBindings callBindings = functions_.callBindings(call, target);
    std::vector<const SyntaxNode *> nodes(call.children.begin() + 1, call.children.end());
    std::vector<Val> arguments = expressions_.emitOperands(nodes);
    context_.locate(node);
    std::vector<Ty> types = crossBoundary(node, target, callBindings, nodes, arguments);
    SpawnThunk thunk = declareThunk(target, callBindings);
    std::string number = std::to_string(++counter_);
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Value *bits = packArguments(thunk, number, types, arguments);
    thunk.function =
        builder_.declareFunction("sqt.spawn." + number, builder_.voidType(), {longT}, {"argument"});
    builder_.setFunctionDebugName(thunk.function, "spawn " + target.name);
    std::string site = birthSite(node);
    builder_.callRuntime(
        longT, "rt_spawn_with",
        {builder_.functionReference(thunk.function), bits, builder_.stringConst(site)});
    thunks_.push_back(thunk);
}

// Every argument passes the thread boundary: held, checked, converted to the parameter and given a
// reference of its own. Returns the parameter types.
std::vector<Ty> SpawnEmitter::crossBoundary(const SyntaxNode &node, const FunctionInfo &target,
                                            const TypeBindings &callBindings,
                                            const std::vector<const SyntaxNode *> &nodes,
                                            std::vector<Val> &arguments) {
    const SyntaxNode &call = *node.children[0];
    for (size_t i = 0; i < nodes.size(); ++i)
        transfers_.holdOperand(*nodes[i], arguments[i]);
    transfers_.releaseDeadLocals(call, nodes);
    context_.locate(node);
    for (size_t i = 0; i < nodes.size(); ++i)
        if (transfers_.isShareTransfer(*nodes[i]))
            transfers_.emitTransferCheck(*nodes[i], arguments[i]);
    const std::vector<Val> moved = arguments;
    std::vector<Ty> types;
    for (size_t i = 0; i < arguments.size(); ++i) {
        types.push_back(substitute(target.parameters[i], callBindings));
        arguments[i] = conversions_.convertTo(arguments[i], types[i]);
        if (arguments[i].own != Own::Owned) // the new thread owns a reference of its own
            counting_.retainValue(arguments[i]);
    }
    for (size_t i = 0; i < nodes.size(); ++i)
        transfers_.emptyMovedLocal(*nodes[i]);
    for (size_t i = 0; i < nodes.size(); ++i)
        if (!transfers_.isShareTransfer(*nodes[i]))
            transfers_.emitTransferCheck(*nodes[i], moved[i]);
    return types;
}

SpawnEmitter::SpawnThunk SpawnEmitter::declareThunk(FunctionInfo &target,
                                                    const TypeBindings &callBindings) {
    SpawnThunk thunk;
    if (!callBindings.empty()) {
        std::vector<Ty> bound;
        for (const auto &binding : callBindings)
            bound.push_back(binding.second);
        thunk.callee = functions_.functionInstance(target, bound);
    } else {
        thunk.callee = functions_.functionOf(&target);
    }
    return thunk;
}

// The arguments as one obj, passed to the new thread as an i64 (0 without arguments).
hir::Value *SpawnEmitter::packArguments(SpawnThunk &thunk, const std::string &number,
                                        const std::vector<Ty> &types,
                                        const std::vector<Val> &arguments) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Value *bits = builder_.constSigned(longT, 0);
    if (!arguments.empty()) {
        thunk.arguments = builder_.declareObject("sqt.spawn.arguments." + number);
        std::vector<hir::FieldValue> fields;
        for (size_t i = 0; i < arguments.size(); ++i) {
            builder_.addField(thunk.arguments, "a" + std::to_string(i), types_.hirType(types[i]));
            fields.push_back({static_cast<int>(i), arguments[i].value});
        }
        hir::Value *box = builder_.objNew(thunk.arguments->type, fields);
        bits = builder_.refBits(thunk.arguments->type, box);
    }
    return bits;
}

// where the thread is born, for its panic line (K-128): a constant, one pointer per spawn
std::string SpawnEmitter::birthSite(const SyntaxNode &node) {
    const SyntaxNode *born = &node;
    if (compilerMutation() == 230 && firstSpawn_ != nullptr)
        born = firstSpawn_; // mutation 230: every thread is born at the first `spawn`
    else
        firstSpawn_ = &node;
    const frontend::SourceFile &file = context_.fileOf(*born);
    frontend::LineColumn position = file.lineColumn(born->span.begin);
    std::string site = std::string(file.name()) + ":" + std::to_string(position.line) + ":" +
                       std::to_string(position.column);
    return site;
}

void SpawnEmitter::emitSpawnThunks() {
    for (const SpawnThunk &thunk : thunks_) {
        builder_.beginFunction(thunk.function);
        builder_.clearCurrentLocation();
        hir::Value *box = nullptr;
        std::vector<hir::Value *> values;
        if (thunk.arguments != nullptr) {
            box = builder_.bitsRef(thunk.arguments->type, thunk.function->params[0].get());
            for (size_t i = 0; i < thunk.arguments->fields.size(); ++i)
                values.push_back(
                    builder_.fieldGet(thunk.arguments->type, box, static_cast<int>(i)));
        }
        builder_.call(thunk.callee, values);
        if (box != nullptr && compilerMutation() != 202) // mutation 202: the argument box leaks
            builder_.release(thunk.arguments->type, box);
        builder_.retVoid();
        roots_.instrument(thunk.function);
        builder_.endFunction();
    }
}

} // namespace saqut::compiler::emit
